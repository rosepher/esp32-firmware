#pragma once

#include <stddef.h>
#include <stdint.h>

// Hardware-independent helpers shared by the firmware UI and host tests.
namespace music_core {

constexpr size_t TITLE_CAP = 192;
constexpr size_t ARTIST_CAP = 128;

void copy_str(char *dst, size_t cap, const char *src);
void copy_utf8(char *dst, size_t cap, const char *src);

// Trim/normalize text coming from MPRIS: drop control characters, collapse
// spaces, and turn non-breaking/zero-width spaces into ordinary ones.
void sanitize(char *dst, size_t cap, const char *src);

void format_time(char *out, size_t cap, int seconds);
float current_position(float pos_base, bool playing, uint32_t base_ms, uint32_t now,
                       float duration);
int progress_width(float pos, float duration, int width);

// Appends "?token=..." to path with percent-encoding; an empty/null token
// leaves the path unchanged. Returns false (and clears out) on overflow.
bool build_url_path(char *out, size_t cap, const char *path, const char *token);

using TextWidthFn = int (*)(const char *text, void *ctx);

// Wraps a title into up to two lines; returns true when it must scroll instead.
// line1 and line2 must hold TITLE_CAP bytes each.
bool layout_title(const char *title, int col_w, TextWidthFn measure, void *ctx, char *line1,
                  char *line2);

struct Marquee {
  uint8_t phase = 0;  // 0 = pause at start, 1 = scrolling, 2 = pause at end
  uint32_t phaseMs = 0;
  float offset = 0.0f;
};

bool step_marquee(Marquee &m, int text_width, int col_w, uint32_t dt, float speed,
                  uint32_t pause_ms);

struct BgGradient {
  uint32_t top = 0;     // 0xRRGGBB
  uint32_t bottom = 0;  // 0xRRGGBB
};

// Picks the most common color of a 96x96 little-endian RGB565 cover and builds
// a dark vertical gradient from it (darker than the cover so content stands out).
// Empty input returns a flat gradient of fallback.
BgGradient cover_gradient(const uint8_t *rgb565, size_t pixels, uint32_t fallback);

enum class BatteryLevel : uint8_t { Unknown, Empty, Low, Medium, High, Full };

// Classifies a battery percentage; negative values mean "unknown".
BatteryLevel battery_level(int percent);
void format_battery(char *out, size_t cap, int percent);

enum class ScreenLevel : uint8_t { Awake, Dimmed, Off };

// Auto-dim/sleep timer driven by millis(); safe across uint32_t wraparound.
class ScreenTimer {
 public:
  // off_ms == 0 disables sleep (screen only dims and stays dimmed).
  explicit ScreenTimer(uint32_t dim_ms, uint32_t off_ms = 0);

  // Resets the timer and wakes the screen (e.g. a track change).
  void activity(uint32_t now);
  ScreenLevel update(uint32_t now);
  // Returns true when this press only woke the screen and must be consumed.
  bool press(uint32_t now);

 private:
  ScreenLevel level_at(uint32_t now) const;

  uint32_t dim_ms_;
  uint32_t off_ms_;
  uint32_t last_activity_ms_ = 0;
  ScreenLevel level_ = ScreenLevel::Awake;
};

enum class ButtonAction : uint8_t { None, PlayPause, Prev };

class HoldButton {
 public:
  void press(uint32_t now);
  ButtonAction update(bool pressed, uint32_t now, uint32_t hold_ms);
  ButtonAction release();

 private:
  uint32_t pressMs_ = 0;
  bool holdSent_ = false;
};

constexpr size_t ART_HASH_CAP = 20;

enum class ArtPhase : uint8_t { Idle, Fetching, Ready, Failed };
enum class ArtError : uint8_t { None, Timeout, Disconnected, Http, BadResponse };

// Non-blocking HTTP cover download state machine: the network layer feeds raw
// bytes as they arrive and calls tick() from loop(); no waiting inside.
class ArtFetcher {
 public:
  ArtFetcher(uint8_t *buf, size_t cap, uint32_t timeout_ms);

  // Returns true when a new download should be started for this hash.
  bool request(const char *hash, uint32_t now);
  void feed(const uint8_t *data, size_t len, uint32_t now);
  void on_disconnect(uint32_t now);
  void tick(uint32_t now);
  void abort();
  void reset_retries();

  ArtPhase phase() const { return phase_; }
  ArtError error() const { return error_; }
  bool active() const { return phase_ == ArtPhase::Fetching; }
  bool has_buffer(const char *hash) const;
  const char *hash() const { return current_; }
  const char *have_hash() const { return have_; }
  const char *tried_hash() const { return tried_; }
  size_t received() const { return received_; }

 private:
  static constexpr size_t HEADER_CAP = 512;

  void fail(ArtError err);
  void start_parser();
  ArtError parse_headers();

  uint8_t *buf_;
  size_t cap_;
  uint32_t timeout_ms_;
  ArtPhase phase_ = ArtPhase::Idle;
  ArtError error_ = ArtError::None;
  char current_[ART_HASH_CAP] = "";
  char tried_[ART_HASH_CAP] = "";
  char have_[ART_HASH_CAP] = "";
  uint32_t start_ms_ = 0;
  size_t received_ = 0;
  char header_[HEADER_CAP];
  size_t header_len_ = 0;
  bool headers_done_ = false;
};

}  // namespace music_core
