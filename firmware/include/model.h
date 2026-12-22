#pragma once

#include <stdint.h>

// Playback state shared between the network layer and the UI.
struct PlayerState {
  bool connected = false;  // WebSocket is up and state is fresh
  bool hasTrack = false;   // there is a current track to show
  bool playing = false;    // Playing vs Paused
  float duration = 0.0f;   // seconds, 0 if unknown
  float posBase = 0.0f;    // position in seconds at posBaseMs
  uint32_t posBaseMs = 0;  // millis() when posBase was received
  char title[192] = "";
  char artist[128] = "";
  char art[20] = "";       // cover hash from musicd, empty if none
};
