#pragma once

#include <stdint.h>

#include "model.h"
#include "music_core.h"

namespace ui {

// Allocates the text sprites and loads the embedded fonts.
void begin();

// Full-screen status screen ("Подключение к Wi-Fi", "Нет связи с ПК", ...).
void showMessage(const char *title, const char *subtitle = nullptr);

// Redraws the player screen for the given state. When rgb565 is non-null the
// 96x96 little-endian cover is pushed and the background gradient is derived
// from it; otherwise the placeholder and fallback background are drawn.
void renderTrack(const PlayerState &state, const uint8_t *rgb565);

// Applies the screen brightness for the given auto-dim level.
void setScreenLevel(music_core::ScreenLevel level);

// Lightweight refresh after transport-only changes (play/pause, duration):
// redraws progress and footer without repainting the background and cover.
void refreshTrack(const PlayerState &state);

// Call from loop(): scrolls long titles, updates the progress bar and clock.
void tick(const PlayerState &state);

}  // namespace ui
