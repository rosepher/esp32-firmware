#include <Arduino.h>
#include <ArduinoJson.h>
#include <M5Unified.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#include "config.h"
#include "model.h"
#include "music_core.h"
#include "ui.h"

namespace {

constexpr int ART_SIZE = 96;
constexpr size_t ART_BYTES = static_cast<size_t>(ART_SIZE) * ART_SIZE * 2;
constexpr uint32_t BTN_HOLD_MS = 550;
constexpr uint32_t WIFI_RETRY_MS = 20000;
constexpr uint32_t ART_HTTP_TIMEOUT_MS = 6000;
constexpr uint32_t DIM_AFTER_MS = 30000;

WebSocketsClient ws;
PlayerState state;

alignas(4) uint8_t artBuf[ART_BYTES];
music_core::ArtFetcher artFetcher(artBuf, ART_BYTES, ART_HTTP_TIMEOUT_MS);

enum class ArtNet : uint8_t { Idle, Connecting, Sending, Reading };
int artFd = -1;
ArtNet artNet = ArtNet::Idle;
char artReq[320] = "";
size_t artReqLen = 0;
size_t artReqSent = 0;

bool stateDirty = false;
bool transportDirty = false;
bool forceRender = false;
bool waitingFresh = false;
bool wifiWasUp = false;
bool pcWaitTimedOut = false;
uint32_t wifiStartedMs = 0;
uint32_t pcWaitStartMs = 0;

music_core::HoldButton aButton;
music_core::ScreenTimer screenTimer(DIM_AFTER_MS);
bool wakeIgnoreA = false;
bool wakeIgnoreB = false;

char serverLabel[48];
char wsPath[192] = "/ws";

void closeArtSocket() {
  if (artFd >= 0) {
    close(artFd);
    artFd = -1;
  }
  artNet = ArtNet::Idle;
  artReqSent = 0;
}

// Opens a non-blocking TCP connection to musicd for the current art hash.
bool startArtSocket() {
  closeArtSocket();
  IPAddress ip;
  if (!ip.fromString(MUSICD_HOST) && !WiFi.hostByName(MUSICD_HOST, ip)) {
    Serial.printf("art %s: failed to resolve host\n", artFetcher.hash());
    return false;
  }
  char basePath[48];
  int baseLen = snprintf(basePath, sizeof(basePath), "/art/%s", artFetcher.hash());
  char path[192];
  if (baseLen <= 0 || static_cast<size_t>(baseLen) >= sizeof(basePath) ||
      !music_core::build_url_path(path, sizeof(path), basePath, MUSICD_TOKEN)) {
    Serial.printf("art %s: request path too long\n", artFetcher.hash());
    return false;
  }
  int len = snprintf(artReq, sizeof(artReq),
                     "GET %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n\r\n", path,
                     MUSICD_HOST, MUSICD_PORT);
  if (len <= 0 || static_cast<size_t>(len) >= sizeof(artReq)) {
    Serial.printf("art %s: request too long\n", artFetcher.hash());
    return false;
  }
  artReqLen = static_cast<size_t>(len);
  artReqSent = 0;

  int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd < 0) {
    Serial.printf("art %s: socket failed\n", artFetcher.hash());
    return false;
  }
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) flags = 0;
  fcntl(fd, F_SETFL, flags | O_NONBLOCK);

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(MUSICD_PORT);
  addr.sin_addr.s_addr = static_cast<uint32_t>(ip);
  int rc = connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
  if (rc < 0 && errno != EINPROGRESS) {
    Serial.printf("art %s: connect failed (%d)\n", artFetcher.hash(), errno);
    close(fd);
    return false;
  }
  artFd = fd;
  artNet = (rc == 0) ? ArtNet::Sending : ArtNet::Connecting;
  return true;
}

void finishArtFetch() {
  if (artFetcher.active()) return;
  if (artFetcher.phase() == music_core::ArtPhase::Ready) {
    if (state.hasTrack && artFetcher.has_buffer(state.art)) {
      ui::renderTrack(state, artBuf);
    }
    Serial.printf("art %s: loaded\n", artFetcher.have_hash());
  } else if (artFetcher.phase() == music_core::ArtPhase::Failed) {
    Serial.printf("art %s: failed (%d)\n", artFetcher.hash(),
                  static_cast<int>(artFetcher.error()));
  }
  closeArtSocket();
}

void pumpArtFetch(uint32_t now) {
  if (!artFetcher.active()) {
    closeArtSocket();
    return;
  }
  artFetcher.tick(now);
  if (!artFetcher.active()) {
    finishArtFetch();
    return;
  }
  if (artFd < 0) {
    if (!startArtSocket()) {
      artFetcher.on_disconnect(now);
      finishArtFetch();
      return;
    }
  }

  if (artNet == ArtNet::Connecting) {
    fd_set wfds;
    fd_set efds;
    FD_ZERO(&wfds);
    FD_ZERO(&efds);
    FD_SET(artFd, &wfds);
    FD_SET(artFd, &efds);
    timeval tv{};
    int rc = select(artFd + 1, nullptr, &wfds, &efds, &tv);
    if (rc > 0 && (FD_ISSET(artFd, &wfds) || FD_ISSET(artFd, &efds))) {
      int err = 0;
      socklen_t errLen = sizeof(err);
      getsockopt(artFd, SOL_SOCKET, SO_ERROR, &err, &errLen);
      if (err != 0) {
        Serial.printf("art %s: connect failed (%d)\n", artFetcher.hash(), err);
        artFetcher.on_disconnect(now);
        finishArtFetch();
        return;
      }
      artNet = ArtNet::Sending;
    }
  }
  if (artNet == ArtNet::Sending) {
    ssize_t sent = send(artFd, artReq + artReqSent, artReqLen - artReqSent, 0);
    if (sent > 0) {
      artReqSent += static_cast<size_t>(sent);
      if (artReqSent >= artReqLen) artNet = ArtNet::Reading;
    } else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
      Serial.printf("art %s: send failed (%d)\n", artFetcher.hash(), errno);
      artFetcher.on_disconnect(now);
      finishArtFetch();
      return;
    }
  }
  if (artNet == ArtNet::Reading) {
    uint8_t chunk[512];
    size_t budget = 4096;
    while (budget > 0 && artFetcher.active()) {
      ssize_t got = recv(artFd, chunk, sizeof(chunk), 0);
      if (got > 0) {
        artFetcher.feed(chunk, static_cast<size_t>(got), now);
        budget = static_cast<size_t>(got) >= budget ? 0 : budget - got;
      } else if (got == 0) {
        if (artFetcher.active()) artFetcher.on_disconnect(now);
        break;
      } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      } else {
        artFetcher.on_disconnect(now);
        break;
      }
    }
  }
  finishArtFetch();
}

void sendCmd(const char *cmd) {
  if (!state.connected || waitingFresh) return;
  char msg[40];
  snprintf(msg, sizeof(msg), "{\"cmd\":\"%s\"}", cmd);
  ws.sendTXT(msg);
}

void showTrack() {
  const bool wantArt = state.hasTrack && state.art[0] != '\0';
  const bool haveArt = wantArt && artFetcher.has_buffer(state.art);

  if (!haveArt && (!wantArt || strcmp(state.art, artFetcher.hash()) != 0)) {
    closeArtSocket();
  }
  artFetcher.request(wantArt ? state.art : "", millis());
  if (!artFetcher.active()) closeArtSocket();
  ui::renderTrack(state, haveArt ? artBuf : nullptr);
}

void parseState(const uint8_t *payload, size_t length) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, length) != DeserializationError::Ok) {
    Serial.println("ws: bad json");
    return;
  }

  const char *status = "Stopped";
  if (doc["status"].is<const char *>()) status = doc["status"].as<const char *>();
  const bool playing = strcmp(status, "Playing") == 0;
  const bool paused = strcmp(status, "Paused") == 0;

  char title[music_core::TITLE_CAP];
  char artist[music_core::ARTIST_CAP];
  char art[20];
  music_core::sanitize(
      title, sizeof(title),
      doc["title"].is<const char *>() ? doc["title"].as<const char *>() : "");
  music_core::sanitize(
      artist, sizeof(artist),
      doc["artist"].is<const char *>() ? doc["artist"].as<const char *>() : "");
  music_core::copy_str(
      art, sizeof(art), doc["art"].is<const char *>() ? doc["art"].as<const char *>() : "");

  const bool hasTrack = (playing || paused) && (title[0] != '\0' || artist[0] != '\0' || playing);
  if (hasTrack && title[0] == '\0') {
    strcpy(title, "Без названия");
  }
  if (!hasTrack) {
    title[0] = '\0';
    artist[0] = '\0';
    art[0] = '\0';
  }

  const float rawDuration = doc["duration"] | 0.0f;
  const float duration = rawDuration > 0.0f ? rawDuration : 0.0f;
  float position = doc["position"] | 0.0f;
  if (position < 0.0f) position = 0.0f;
  if (duration > 0.0f && position > duration) position = duration;

  const bool changed = (state.hasTrack != hasTrack) || (state.playing != playing) ||
                       (strcmp(state.title, title) != 0) || (strcmp(state.artist, artist) != 0) ||
                       (strcmp(state.art, art) != 0) || fabsf(state.duration - duration) > 0.01f;
  const bool trackChanged = (state.hasTrack != hasTrack) ||
                            (strcmp(state.title, title) != 0) ||
                            (strcmp(state.artist, artist) != 0) ||
                            (strcmp(state.art, art) != 0);
  if (trackChanged) {
    screenTimer.activity(millis());
  }

  state.hasTrack = hasTrack;
  state.playing = playing;
  state.duration = duration;
  state.title[0] = '\0';
  state.artist[0] = '\0';
  state.art[0] = '\0';
  music_core::copy_str(state.title, sizeof(state.title), title);
  music_core::copy_str(state.artist, sizeof(state.artist), artist);
  music_core::copy_str(state.art, sizeof(state.art), art);
  // Always re-anchor the clock: musicd also resyncs every second while playing.
  state.posBase = position;
  state.posBaseMs = millis();

  if (trackChanged || forceRender) {
    stateDirty = true;
  } else if (changed) {
    transportDirty = true;
  }
  forceRender = false;
}

void onWsEvent(WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      Serial.println("ws: connected");
      state.connected = true;
      waitingFresh = true;
      stateDirty = false;
      transportDirty = false;
      artFetcher.reset_retries();
      break;
    case WStype_DISCONNECTED:
      Serial.println("ws: disconnected");
      artFetcher.abort();
      closeArtSocket();
      if (state.connected) {
        state.connected = false;
        waitingFresh = false;
        ui::showMessage("Нет связи с ПК", serverLabel);
      }
      break;
    case WStype_TEXT:
      state.connected = true;
      if (waitingFresh) {
        waitingFresh = false;
        forceRender = true;
      }
      parseState(payload, length);
      break;
    default:
      break;
  }
}

void handleButtons(uint32_t now) {
  if (M5.BtnA.wasPressed() && !wakeIgnoreA) {
    aButton.press(now);
  }
  if (M5.BtnA.wasReleased()) {
    const bool swallowed = wakeIgnoreA;
    wakeIgnoreA = false;
    music_core::ButtonAction action =
        swallowed ? music_core::ButtonAction::None : aButton.release();
    if (swallowed) aButton.release();
    if (action == music_core::ButtonAction::PlayPause && state.connected && !waitingFresh &&
        state.hasTrack) {
      // Optimistically flip the icon/progress; the server confirms in ~0.5 s.
      state.posBase = music_core::current_position(state.posBase, state.playing,
                                                   state.posBaseMs, now, state.duration);
      state.posBaseMs = now;
      state.playing = !state.playing;
      sendCmd("playpause");
      ui::refreshTrack(state);
    }
  }
  if (M5.BtnB.wasReleased()) wakeIgnoreB = false;

  if (!state.connected || waitingFresh) return;

  if (aButton.update(M5.BtnA.isPressed(), now, BTN_HOLD_MS) ==
          music_core::ButtonAction::Prev &&
      state.hasTrack) {
    sendCmd("prev");
  }
  if (M5.BtnB.wasPressed() && !wakeIgnoreB && state.hasTrack) {
    sendCmd("next");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);

  auto cfg = M5.config();
  cfg.internal_spk = false;
  cfg.internal_mic = false;
  M5.begin(cfg);
  M5.Display.setRotation(SCREEN_ROTATION);
  M5.Display.setBrightness(SCREEN_BRIGHTNESS);
  screenTimer.activity(millis());

  snprintf(serverLabel, sizeof(serverLabel), "%s:%d", MUSICD_HOST, MUSICD_PORT);
  if (!music_core::build_url_path(wsPath, sizeof(wsPath), "/ws", MUSICD_TOKEN)) {
    Serial.println("ws: token too long, using /ws");
    music_core::copy_str(wsPath, sizeof(wsPath), "/ws");
  }
  ui::begin();
  ui::showMessage("Подключение к Wi-Fi", WIFI_SSID);

  ws.onEvent(onWsEvent);

  WiFi.mode(WIFI_STA);
  WiFi.setHostname("m5stick-music");
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  wifiStartedMs = millis();
}

void loop() {
  M5.update();
  uint32_t now = millis();

  const bool aPressed = M5.BtnA.wasPressed();
  const bool bPressed = M5.BtnB.wasPressed();
  if (aPressed || bPressed) {
    const bool wakeOnly = screenTimer.press(now);
    if (wakeOnly) {
      if (aPressed) wakeIgnoreA = true;
      if (bPressed) wakeIgnoreB = true;
    }
  }
  handleButtons(now);
  ui::setScreenLevel(screenTimer.update(now));

  bool wifiUp = (WiFi.status() == WL_CONNECTED);
  if (wifiUp != wifiWasUp) {
    wifiWasUp = wifiUp;
    if (wifiUp) {
      Serial.print("wifi: connected, ip ");
      Serial.println(WiFi.localIP());
      ui::showMessage("Подключение к ПК", serverLabel);
      pcWaitStartMs = millis();
      pcWaitTimedOut = false;
      ws.begin(MUSICD_HOST, MUSICD_PORT, wsPath);
      ws.setReconnectInterval(1500);
      ws.enableHeartbeat(10000, 2000, 2);
    } else {
      Serial.println("wifi: disconnected");
      ws.disconnect();
      artFetcher.abort();
      closeArtSocket();
      state.connected = false;
      waitingFresh = false;
      ui::showMessage("Подключение к Wi-Fi", WIFI_SSID);
      wifiStartedMs = millis();
    }
  }

  if (wifiUp) {
    ws.loop();
    if (!state.connected && !pcWaitTimedOut && millis() - pcWaitStartMs >= 5000) {
      pcWaitTimedOut = true;
      ui::showMessage("Нет связи с ПК", serverLabel);
    }
    if (state.connected && !waitingFresh) {
      if (stateDirty) {
        stateDirty = false;
        transportDirty = false;
        showTrack();
      } else if (transportDirty) {
        transportDirty = false;
        ui::refreshTrack(state);
      }
      pumpArtFetch(millis());
      ui::tick(state);
    }
  } else if (millis() - wifiStartedMs >= WIFI_RETRY_MS) {
    wifiStartedMs = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }

  delay(5);
}
