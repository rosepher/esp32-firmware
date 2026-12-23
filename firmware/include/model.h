#pragma once

#include <stdint.h>

constexpr uint8_t MAX_TELEMETRY_PROCESSES = 5;
constexpr uint8_t MAX_TELEMETRY_DISKS = 6;

// Optional PC telemetry sent by musicd in the legacy "system" field.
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

struct GpuState {
  bool valid = false;
  bool hasLoad = false;
  bool hasTemp = false;
  bool hasVram = false;
  float load = 0.0f;  // percent
  float temp = 0.0f;  // degrees Celsius
  uint32_t vramUsedMiB = 0;
  uint32_t vramTotalMiB = 0;
};

struct NetworkState {
  bool valid = false;
  bool hasRx = false;
  bool hasTx = false;
  char iface[16] = "";
  float rxBps = 0.0f;
  float txBps = 0.0f;
};

struct ProcessState {
  char name[24] = "";
  uint16_t pid = 0;
  float cpu = 0.0f;
  uint32_t memMiB = 0;
};

struct DiskState {
  char path[32] = "";
  uint32_t usedMiB = 0;
  uint32_t totalMiB = 0;
};

// PC local clock from the extended telemetry; synced once per telemetry frame.
struct ClockState {
  bool valid = false;
  int64_t epoch = 0;    // UTC seconds at the last sync
  int32_t offset = 0;   // local UTC offset in seconds (east positive)
  uint32_t syncedMs = 0;  // millis() when epoch was received
};

// Extended PC telemetry served separately over /telemetry and /telemetry/ws so
// the original state payload stays compatible with existing clients/tests.
struct TelemetryState {
  bool valid = false;
  GpuState gpu;
  NetworkState network;
  ProcessState processes[MAX_TELEMETRY_PROCESSES];
  uint8_t processCount = 0;
  DiskState disks[MAX_TELEMETRY_DISKS];
  uint8_t diskCount = 0;
  char disk[32] = "";  // PC's primary disk path
  ClockState clock;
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
  SystemState system;      // optional legacy PC telemetry
  TelemetryState telemetry;  // optional extended PC telemetry
};
