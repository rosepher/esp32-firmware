#pragma once

#include <stdint.h>

// Optional PC telemetry sent by musicd in the "system" field.
struct SystemState {
  bool valid = false;
  bool hasCpu = false;
  bool hasTemp = false;
  bool hasRam = false;
  bool hasDisk = false;
  bool hasUptime = false;
  float cpu = 0.0f;     // percent
  float temp = 0.0f;    // degrees Celsius
  uint32_t ramUsedMiB = 0;
  uint32_t ramTotalMiB = 0;
  uint32_t diskUsedMiB = 0;
  uint32_t diskTotalMiB = 0;
  uint32_t uptime = 0;  // seconds
};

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
  SystemState system;      // optional PC telemetry
};
