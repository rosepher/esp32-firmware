#pragma once

// Wi-Fi (the ESP32 only supports 2.4 GHz networks).
#define WIFI_SSID "MyWiFi"
#define WIFI_PASS "secret"

// PC running pc/musicd.py.
#define MUSICD_HOST "192.168.1.50"
#define MUSICD_PORT 8765

// Токен доступа к musicd (--token / MUSICD_TOKEN); пусто — без авторизации.
#define MUSICD_TOKEN ""

// 1 and 3 are landscape; use 3 if the picture is upside down on your unit.
#define SCREEN_ROTATION 1
#define SCREEN_BRIGHTNESS 200

// Fallback background (no cover / status screens). The track screen derives a
// dark gradient from the cover; cover corners are pre-blended on the PC with
// musicd's --art-bg option.
#define COLOR_BG 0x05070A
