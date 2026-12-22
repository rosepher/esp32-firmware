#include <Arduino.h>
#include <ArduinoJson.h>
#include <M5Unified.h>
#include <Preferences.h>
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
uint8_t activeScreen = 0;  // index in ui::screens(), Multimedia on boot
music_core::Menu screenMenu;
music_core::Settings settings;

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
bool systemDirty = false;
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
      stateDirty = true;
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

bool haveCurrentArt() {
  return state.hasTrack && state.art[0] != '\0' && artFetcher.has_buffer(state.art);
}

void syncArtRequest() {
  const bool wantArt = state.hasTrack && state.art[0] != '\0';
  const bool haveArt = wantArt && artFetcher.has_buffer(state.art);

  if (!haveArt && (!wantArt || strcmp(state.art, artFetcher.hash()) != 0)) {
    closeArtSocket();
  }
  artFetcher.request(wantArt ? state.art : "", millis());
  if (!artFetcher.active()) closeArtSocket();
}

const ui::Screen &screenAt(uint8_t index) {
  const uint8_t count = ui::screenCount();
  return ui::screens()[index < count ? index : 0];
}

bool onMultimediaScreen() {
  return screenAt(activeScreen).id == ui::ScreenId::Multimedia;
}

bool onSettingsScreen() {
  return screenAt(activeScreen).id == ui::ScreenId::Settings;
}

ui::ScreenContext screenContext() {
  return {&state, haveCurrentArt() ? artBuf : nullptr, &settings};
}

void loadSettings() {
  settings.configure(SCREEN_BRIGHTNESS, DIM_AFTER_MS);
  Preferences prefs;
  if (!prefs.begin("settings", true)) return;
  const int storedBrightness = prefs.getInt("brightness", settings.brightness);
  const uint32_t storedDim =
      prefs.isKey("dim_ms") ? prefs.getUInt("dim_ms", settings.dimMs) : settings.dimMs;
  const uint32_t storedOff =
      prefs.isKey("off_ms") ? prefs.getUInt("off_ms", settings.offMs) : settings.offMs;
  const int storedBg = prefs.isKey("bg") ? prefs.getInt("bg", static_cast<int>(settings.background))
                                         : static_cast<int>(settings.background);
  const int storedLang =
      prefs.isKey("lang") ? prefs.getInt("lang", static_cast<int>(settings.language))
                          : static_cast<int>(settings.language);
  prefs.end();
  settings.restore(storedBrightness, storedDim, storedOff, storedBg, storedLang);
}

void saveSettings() {
  Preferences prefs;
  if (!prefs.begin("settings", false)) {
    Serial.println("settings: nvs write failed");
    return;
  }
  prefs.putInt("brightness", settings.brightness);
  prefs.putUInt("dim_ms", settings.dimMs);
  prefs.putUInt("off_ms", settings.offMs);
  prefs.putInt("bg", static_cast<int>(settings.background));
  prefs.putInt("lang", static_cast<int>(settings.language));
  prefs.end();
}

void applyChangedSettings(uint32_t now) {
  ui::setBaseBrightness(settings.brightness);
  screenTimer.setTimers(settings.dimMs, settings.offMs, now);
  ui::setScreenLevel(screenTimer.update(now));
  saveSettings();
}

void renderActiveScreen() {
  syncArtRequest();
  const ui::Screen &screen = screenAt(activeScreen);
  ui::ScreenContext ctx = screenContext();
  screen.render(ctx);
  stateDirty = false;
  transportDirty = false;
  systemDirty = false;
}

void refreshActiveScreen() {
  const ui::Screen &screen = screenAt(activeScreen);
  if (!screen.refresh) return;
  ui::ScreenContext ctx = screenContext();
  screen.refresh(ctx);
}

void tickActiveScreen() {
  const ui::Screen &screen = screenAt(activeScreen);
  if (!screen.tick) return;
  ui::ScreenContext ctx = screenContext();
  screen.tick(ctx);
}

bool read_float(JsonVariantConst value, float &out) {
  if (value.is<float>()) {
    out = value.as<float>();
    return true;
  }
  if (value.is<long>()) {
    out = static_cast<float>(value.as<long>());
    return true;
  }
  return false;
}

bool read_u32(JsonVariantConst value, uint32_t &out) {
  if (value.is<long>()) {
    long n = value.as<long>();
    out = n > 0 ? static_cast<uint32_t>(n) : 0;
    return true;
  }
  if (value.is<float>()) {
    float f = value.as<float>();
    if (f < 0.0f) f = 0.0f;
    out = static_cast<uint32_t>(f);
    return true;
  }
  return false;
}

bool same_system(const SystemState &a, const SystemState &b) {
  if (a.valid != b.valid) return false;
  if (!a.valid) return true;
  if (a.hasCpu != b.hasCpu || (a.hasCpu && fabsf(a.cpu - b.cpu) >= 0.05f)) return false;
  if (a.hasTemp != b.hasTemp || (a.hasTemp && fabsf(a.temp - b.temp) >= 0.05f)) return false;
  if (a.hasRam != b.hasRam ||
      (a.hasRam && (a.ramUsedMiB != b.ramUsedMiB || a.ramTotalMiB != b.ramTotalMiB)))
    return false;
  if (a.hasDisk != b.hasDisk ||
      (a.hasDisk && (a.diskUsedMiB != b.diskUsedMiB || a.diskTotalMiB != b.diskTotalMiB)))
    return false;
  if (a.hasUptime != b.hasUptime || (a.hasUptime && a.uptime != b.uptime)) return false;
  return true;
}

SystemState parseSystem(JsonDocument &doc) {
  SystemState next;
  JsonObjectConst obj = doc["system"].as<JsonObjectConst>();
  if (obj.isNull()) return next;
  next.valid = true;
  next.hasCpu = read_float(obj["cpu"], next.cpu);
  next.hasTemp = read_float(obj["temp"], next.temp);
  uint32_t used = 0;
  uint32_t total = 0;
  if (read_u32(obj["ram_used"], used) && read_u32(obj["ram_total"], total)) {
    next.hasRam = true;
    next.ramUsedMiB = used;
    next.ramTotalMiB = total;
  }
  if (read_u32(obj["disk_used"], used) && read_u32(obj["disk_total"], total)) {
    next.hasDisk = true;
    next.diskUsedMiB = used;
    next.diskTotalMiB = total;
  }
  if (read_u32(obj["uptime"], used)) {
    next.hasUptime = true;
    next.uptime = used;
  }
  return next;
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

  const SystemState nextSystem = parseSystem(doc);
  const bool systemChanged = !same_system(state.system, nextSystem);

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
  state.system = nextSystem;

  if (trackChanged || forceRender) {
    stateDirty = true;
  } else if (changed) {
    transportDirty = true;
  }
  if (systemChanged) systemDirty = true;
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
        screenMenu.close();
        stateDirty = false;
        transportDirty = false;
        systemDirty = false;
        ui::showMessage(
            music_core::text(music_core::TextKey::NoPcConnection, settings.language),
            serverLabel);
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

void handleButtons(uint32_t now, bool powerClicked) {
  if (powerClicked) {
    if (screenMenu.is_open()) {
      screenMenu.close();
      renderActiveScreen();
    } else if (state.connected && !waitingFresh) {
      screenMenu.open(activeScreen, ui::screenCount());
      ui::drawMenu(screenMenu.highlight(), settings.language);
    }
    aButton.release();
    wakeIgnoreA = false;
    wakeIgnoreB = false;
    return;
  }

  if (screenMenu.is_open()) {
    const bool aClick = M5.BtnA.wasClicked() && !wakeIgnoreA;
    const bool bClick = M5.BtnB.wasClicked() && !wakeIgnoreB;
    if (M5.BtnA.wasReleased()) wakeIgnoreA = false;
    if (M5.BtnB.wasReleased()) wakeIgnoreB = false;
    aButton.release();
    if (aClick) {
      activeScreen = screenMenu.select();
      renderActiveScreen();
    } else if (bClick) {
      screenMenu.next();
      ui::drawMenu(screenMenu.highlight(), settings.language);
    }
    return;
  }

  if (onSettingsScreen()) {
    const bool aClick = M5.BtnA.wasClicked() && !wakeIgnoreA;
    const bool bClick = M5.BtnB.wasClicked() && !wakeIgnoreB;
    if (M5.BtnA.wasReleased()) wakeIgnoreA = false;
    if (M5.BtnB.wasReleased()) wakeIgnoreB = false;
    aButton.release();
    if (aClick) {
      const auto prevBg = settings.background;
      const auto prevLang = settings.language;
      if (settings.changeSelected()) {
        applyChangedSettings(now);
        if (settings.background != prevBg || settings.language != prevLang) {
          renderActiveScreen();
        } else {
          refreshActiveScreen();
        }
      }
    } else if (bClick) {
      settings.nextRow();
      refreshActiveScreen();
    }
    return;
  }

  if (!onMultimediaScreen()) {
    if (M5.BtnA.wasReleased()) wakeIgnoreA = false;
    if (M5.BtnB.wasReleased()) wakeIgnoreB = false;
    aButton.release();
    return;
  }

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
      refreshActiveScreen();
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
  loadSettings();

  auto cfg = M5.config();
  cfg.internal_spk = false;
  cfg.internal_mic = false;
  M5.begin(cfg);
  M5.Display.setRotation(SCREEN_ROTATION);
  ui::setBaseBrightness(settings.brightness);
  screenTimer.setTimers(settings.dimMs, settings.offMs, millis());

  snprintf(serverLabel, sizeof(serverLabel), "%s:%d", MUSICD_HOST, MUSICD_PORT);
  if (!music_core::build_url_path(wsPath, sizeof(wsPath), "/ws", MUSICD_TOKEN)) {
    Serial.println("ws: token too long, using /ws");
    music_core::copy_str(wsPath, sizeof(wsPath), "/ws");
  }
  ui::begin();
  ui::showMessage(music_core::text(music_core::TextKey::ConnectingWifi, settings.language),
                  WIFI_SSID);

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
  const bool powerClicked = M5.BtnPWR.wasClicked();
  if (aPressed || bPressed) {
    const bool wakeOnly = screenTimer.press(now);
    if (wakeOnly) {
      if (aPressed) wakeIgnoreA = true;
      if (bPressed) wakeIgnoreB = true;
    }
  }
  if (powerClicked) screenTimer.activity(now);
  handleButtons(now, powerClicked);
  ui::setScreenLevel(screenTimer.update(now));

  bool wifiUp = (WiFi.status() == WL_CONNECTED);
  if (wifiUp != wifiWasUp) {
    wifiWasUp = wifiUp;
    if (wifiUp) {
      Serial.print("wifi: connected, ip ");
      Serial.println(WiFi.localIP());
      ui::showMessage(music_core::text(music_core::TextKey::ConnectingPc, settings.language),
                      serverLabel);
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
      screenMenu.close();
      stateDirty = false;
      transportDirty = false;
      systemDirty = false;
      ui::showMessage(music_core::text(music_core::TextKey::ConnectingWifi, settings.language),
                      WIFI_SSID);
      wifiStartedMs = millis();
    }
  }

  if (wifiUp) {
    ws.loop();
    if (!state.connected && !pcWaitTimedOut && millis() - pcWaitStartMs >= 5000) {
      pcWaitTimedOut = true;
      ui::showMessage(music_core::text(music_core::TextKey::NoPcConnection, settings.language),
                      serverLabel);
    }
    if (state.connected && !waitingFresh) {
      if (!screenMenu.is_open()) {
        if (stateDirty) {
          renderActiveScreen();
        } else {
          const bool system_on_screen =
              systemDirty && screenAt(activeScreen).id == ui::ScreenId::System;
          if (transportDirty || system_on_screen) {
            transportDirty = false;
            systemDirty = false;
            refreshActiveScreen();
          } else {
            systemDirty = false;
          }
        }
        pumpArtFetch(millis());
        tickActiveScreen();
      } else {
        pumpArtFetch(millis());
      }
    }
  } else if (millis() - wifiStartedMs >= WIFI_RETRY_MS) {
    wifiStartedMs = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }

  delay(5);
}
