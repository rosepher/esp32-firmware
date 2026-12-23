#pragma once

#include <stdint.h>

#include "model.h"
#include "music_core.h"

namespace ui {

enum class ScreenId : uint8_t {
  Home = 0,
  Multimedia = 1,
  System = 2,
  Settings = 3,
  Display = 4
};

constexpr uint8_t SYSTEM_PAGE_COUNT = 3;

struct ScreenContext {
  const PlayerState *state;
  const uint8_t *art;  // 96x96 RGB565 cover ready in RAM, or nullptr
  const music_core::Settings *settings;
  const music_core::DisplayOptions *display;
  uint8_t systemPage;
};

// One entry of the extensible screen registry. Adding a screen means adding a
// render/refresh/tick implementation and one entry to the table in ui.cpp.
struct Screen {
  ScreenId id;
  const char *(*title)(music_core::Language);
  void (*render)(const ScreenContext &);
  void (*refresh)(const ScreenContext &);
  void (*tick)(const ScreenContext &);
};

const Screen *screens();
uint8_t screenCount();

// Allocates the text sprites and loads the embedded fonts.
void begin();

// Full-screen localized status screen ("Подключение к Wi-Fi"/"Connecting to Wi-Fi", ...).
void showMessage(const char *title, const char *subtitle = nullptr);

// Draws the screen-list menu overlay on top of the current screen.
void drawMenu(uint8_t highlighted, music_core::Language language);

// Applies the base backlight brightness immediately (used when not dimmed).
void setBaseBrightness(int brightness);

// Applies the brightness used while the screen is auto-dimmed.
void setDimBrightness(int brightness);

// Applies the 0xRRGGBB accent color used for selections, progress and values.
void setAccentColor(uint32_t color);

// Shows or hides the battery indicator (takes effect after a full render).
void setShowBattery(bool show);

// Applies SCREEN_ROTATION, optionally flipped 180 degrees (1 <-> 3).
void applyRotation(bool flipped);

// Applies the screen brightness for the given auto-dim level.
void setScreenLevel(music_core::ScreenLevel level);

}  // namespace ui
