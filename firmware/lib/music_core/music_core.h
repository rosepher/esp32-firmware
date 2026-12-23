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

// Local PC clock synced from telemetry: epoch is UTC seconds at sync, offset is
// the PC's local UTC offset in seconds, elapsed_ms comes from millis().
uint32_t clock_local_seconds(int64_t epoch, int32_t offset, uint32_t elapsed_ms);
// Civil date in the PC's local timezone. weekday uses ISO numbering: 0 = Monday
// ... 6 = Sunday. Dates before 1970 and across midnight/timezones are handled.
struct CivilDate {
  int32_t year = 1970;
  uint8_t month = 1;
  uint8_t day = 1;
  uint8_t weekday = 3;  // 1970-01-01 was a Thursday
};
CivilDate clock_local_date(int64_t epoch, int32_t offset, uint32_t elapsed_ms);
// Formats local time as "HH:MM" (24-hour), or "--:--" when unavailable.
void format_clock(char *out, size_t cap, bool available, uint32_t second_of_day);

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

// Returns the ordered-dithered 0xRRGGBB color for pixel (x, y) of a vertical
// gradient over `height` rows (y is clamped to the range). Dithering is done at
// RGB565 quantization precision so subtle dark gradients do not band. A flat
// gradient returns `top` unchanged.
uint32_t gradient_pixel(uint32_t top, uint32_t bottom, int x, int y, int height);

enum class BatteryLevel : uint8_t { Unknown, Empty, Low, Medium, High, Full };

// Classifies a battery percentage; negative values mean "unknown".
BatteryLevel battery_level(int percent);
void format_battery(char *out, size_t cap, int percent);

enum class Language : uint8_t { Russian = 0, English = 1 };

bool validLanguage(int language);
// Endonym shown in the language row: "Русский" or "English".
const char *language_name(Language language);

enum class TextKey : uint8_t {
  ScreenMultimedia,
  ScreenSystem,
  ScreenSettings,
  NothingPlaying,
  Untitled,
  SystemNoData,
  SystemCpu,
  SystemTemperature,
  SystemMemory,
  SystemDisk,
  SystemUptime,
  SettingsBrightness,
  SettingsAutoDim,
  SettingsAutoOff,
  SettingsBackground,
  SettingsLanguage,
  SettingsAccent,
  SettingsHint,
  ConnectingWifi,
  ConnectingPc,
  NoPcConnection,
  Count,
};

// Localized UI string table shared by the firmware and the preview renderer.
const char *text(TextKey key, Language language);

// Additional localized strings for the Display screen and extended telemetry.
// Kept separate from TextKey so the existing table and tests stay unchanged.
enum class ExtraTextKey : uint8_t {
  ScreenDisplay,
  DisplayRotation,
  DisplayDimBrightness,
  DisplayAutoReturn,
  DisplayBattery,
  DisplayDisk,
  RotationNormal,
  RotationFlipped,
  ValueOn,
  ValueOff,
  SystemGpu,
  SystemGpuTemp,
  SystemVram,
  SystemNetDown,
  SystemNetUp,
  NoProcesses,
  Count,
};

const char *extra_text(ExtraTextKey key, Language language);

// Short localized strings for the Home screen. Kept separate from TextKey and
// ExtraTextKey so the existing tables stay unchanged.
enum class HomeTextKey : uint8_t { Title, Ram, NetDown, NetUp, Count };

const char *home_text(HomeTextKey key, Language language);

// Formats the Home screen date: "23 дек, вт" (RU) / "Tue, 23 Dec" (EN), or
// "--" when unavailable.
void format_date(char *out, size_t cap, bool available, const CivilDate &date,
                 Language language = Language::Russian);

// PC telemetry values from musicd's optional "system" object. Unavailable
// sensors are passed as available=false and render as "--".
void format_percent(char *out, size_t cap, bool available, float percent);
void format_temp(char *out, size_t cap, bool available, float celsius);
void format_storage(char *out, size_t cap, bool available, uint32_t used_mib,
                    uint32_t total_mib, Language language = Language::Russian);
void format_uptime(char *out, size_t cap, bool available, uint32_t seconds,
                   Language language = Language::Russian);
void format_rate(char *out, size_t cap, bool available, float bytes_per_sec,
                 Language language = Language::Russian);
void format_process(char *out, size_t cap, bool available, float cpu_percent,
                    uint32_t mem_mib, Language language = Language::Russian);

constexpr int SETTINGS_BRIGHTNESS_MIN = 40;
constexpr int SETTINGS_BRIGHTNESS_MAX = 255;
constexpr uint32_t SETTINGS_DIM_DEFAULT_MS = 30000;
constexpr uint32_t SETTINGS_OFF_DEFAULT_MS = 0;

enum class BackgroundStyle : uint8_t { Solid = 0, Gradient = 1 };

bool validBrightness(int brightness);
bool validDimMs(uint32_t dim_ms);
bool validOffMs(uint32_t off_ms);
bool validBackground(int background);
// Renders 0 as "Выкл"/"Off", whole minutes as "N мин"/"N min", otherwise
// seconds "N с"/"N s".
void format_dim(char *out, size_t cap, uint32_t dim_ms,
                Language language = Language::Russian);
const char *background_name(BackgroundStyle style,
                            Language language = Language::Russian);

// Accent colors for selection, progress, menu and values. Default is Teal.
enum class AccentTheme : uint8_t { Teal = 0, Blue = 1, Violet = 2, Amber = 3, Rose = 4 };

bool validAccentTheme(int theme);
// Localized palette name shown in Settings: "Бирюзовый" / "Teal", etc.
const char *accent_name(AccentTheme theme, Language language = Language::Russian);
// 0xRRGGBB accent color for the theme.
uint32_t accent_color(AccentTheme theme);

// User settings edited on the device. Pure model: the firmware persists these
// fields in NVS and applies them to the display/screen timer.
struct Settings {
  static constexpr uint8_t ROW_COUNT = 6;

  int brightness = 200;  // 0..255 hardware backlight, kept above dim level
  uint32_t dimMs = SETTINGS_DIM_DEFAULT_MS;  // 0 disables auto-dim
  uint32_t offMs = SETTINGS_OFF_DEFAULT_MS;  // 0 disables auto-off
  BackgroundStyle background = BackgroundStyle::Solid;
  Language language = Language::Russian;
  AccentTheme accent = AccentTheme::Teal;
  uint8_t row = 0;  // 0 brightness, 1 dim, 2 auto-off, 3 background, 4 language, 5 accent

  // Sets fallback defaults (validated) and selects the first row.
  void configure(int default_brightness, uint32_t default_dim_ms,
                 uint32_t default_off_ms = SETTINGS_OFF_DEFAULT_MS,
                 int default_background = 0, int default_language = 0,
                 int default_accent = 0);
  // Applies valid persisted values, ignoring invalid ones.
  void restore(int stored_brightness, uint32_t stored_dim_ms,
               uint32_t stored_off_ms = SETTINGS_OFF_DEFAULT_MS, int stored_background = 0,
               int stored_language = 0, int stored_accent = 0);
  void nextRow();
  // Cycles the selected row to its next value; returns true if it changed.
  bool changeSelected();
};

constexpr int DISPLAY_DIM_DEFAULT = 30;
constexpr uint32_t DISPLAY_RETURN_DEFAULT_MS = 0;

bool validDimBrightness(int brightness);
bool validReturnMs(uint32_t return_ms);
const char *rotation_name(bool flipped, Language language = Language::Russian);
const char *on_off_name(bool on, Language language = Language::Russian);

// Extra display/behavior settings shown on the separate Display screen. Kept
// apart from Settings so the five original settings rows remain unchanged.
struct DisplayOptions {
  static constexpr uint8_t ROW_COUNT = 5;

  bool flipped = false;                  // 0/180 degrees relative to SCREEN_ROTATION
  int dimBrightness = DISPLAY_DIM_DEFAULT;  // hardware backlight when auto-dimmed
  uint32_t returnMs = DISPLAY_RETURN_DEFAULT_MS;  // 0 disables auto-return
  bool showBattery = true;
  uint8_t diskIndex = 0;  // index into the PC telemetry disk list
  uint8_t row = 0;        // 0 rotation, 1 dim brightness, 2 return, 3 battery, 4 disk

  void configure();
  void restore(int stored_flipped, int stored_dim_brightness, uint32_t stored_return_ms,
               int stored_show_battery, int stored_disk_index);
  void nextRow();
  // Cycles the selected row; diskCount is the number of disks reported by the PC.
  bool changeSelected(uint8_t diskCount = 1);
  // Clamps the selected disk after the PC's disk list shrinks; returns true if changed.
  bool clampDisk(uint8_t diskCount);
};

// Auto-return from auxiliary screens to Multimedia after inactivity.
class AutoReturn {
 public:
  void configure(uint32_t timeout_ms, uint32_t now);
  void activity(uint32_t now);
  // Returns true once when eligible and the timeout has elapsed.
  bool due(uint32_t now, bool eligible);

 private:
  uint32_t timeout_ms_ = 0;
  uint32_t last_activity_ms_ = 0;
  bool fired_ = false;
};

// True once when auto-return should switch the UI back to the Home screen.
// Home itself is the target, so it never triggers a return.
bool auto_return_to_home(AutoReturn &ar, uint32_t now, bool eligible, bool on_home);

enum class ScreenLevel : uint8_t { Awake, Dimmed, Off };

// Auto-dim/sleep timer driven by millis(); safe across uint32_t wraparound.
class ScreenTimer {
 public:
  // off_ms == 0 disables sleep (screen only dims and stays dimmed).
  explicit ScreenTimer(uint32_t dim_ms, uint32_t off_ms = 0);

  // Resets the timer and wakes the screen (e.g. a track change).
  void activity(uint32_t now);
  // Changes the auto-dim delay (0 disables it) and restarts idle timing.
  void setDimMs(uint32_t dim_ms, uint32_t now);
  // Changes both delays (0 disables the corresponding stage) and restarts idle timing.
  void setTimers(uint32_t dim_ms, uint32_t off_ms, uint32_t now);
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

// Small pure navigation model for an on-screen list (screens menu).
class Menu {
 public:
  // Opens the menu with `current` highlighted; count == 0 keeps it closed.
  void open(uint8_t current, uint8_t count);
  void close();
  bool is_open() const { return open_; }
  uint8_t highlight() const { return highlight_; }
  uint8_t count() const { return count_; }
  void next();
  // Returns the highlighted item and closes the menu.
  uint8_t select();

 private:
  bool open_ = false;
  uint8_t highlight_ = 0;
  uint8_t count_ = 0;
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
