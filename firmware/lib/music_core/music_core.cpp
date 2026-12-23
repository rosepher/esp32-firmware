#include "music_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace music_core {

namespace {

size_t utf8_char_len(unsigned char c) {
  if (c < 0x80) return 1;
  if ((c & 0xE0) == 0xC0) return 2;
  if ((c & 0xF0) == 0xE0) return 3;
  if ((c & 0xF8) == 0xF0) return 4;
  return 1;
}

}  // namespace

void copy_str(char *dst, size_t cap, const char *src) {
  if (cap == 0) return;
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= cap) n = cap - 1;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

void copy_utf8(char *dst, size_t cap, const char *src) {
  if (cap == 0) return;
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && ((static_cast<unsigned char>(src[n]) & 0xC0) == 0x80)) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

void sanitize(char *dst, size_t cap, const char *src) {
  if (cap == 0) return;
  if (!src) src = "";
  size_t o = 0;
  bool pendingSpace = false;
  for (size_t i = 0; src[i] && o + 4 < cap;) {
    unsigned char c = static_cast<unsigned char>(src[i]);
    if (c < 0x20 || c == 0x7F) {
      pendingSpace = (o > 0);
      i++;
      continue;
    }
    if (c == ' ') {
      if (o > 0) pendingSpace = true;
      i++;
      continue;
    }
    // U+00A0 NO-BREAK SPACE -> space, U+200B ZERO WIDTH SPACE -> drop
    if (c == 0xC2 && static_cast<unsigned char>(src[i + 1]) == 0xA0) {
      if (o > 0) pendingSpace = true;
      i += 2;
      continue;
    }
    if (c == 0xE2 && static_cast<unsigned char>(src[i + 1]) == 0x80 &&
        static_cast<unsigned char>(src[i + 2]) == 0x8B) {
      i += 3;
      continue;
    }

    size_t cl = 1;
    if (c >= 0xF0) {
      cl = 4;
    } else if (c >= 0xE0) {
      cl = 3;
    } else if (c >= 0xC0) {
      cl = 2;
    } else if (c >= 0x80) {
      i++;  // stray continuation byte
      continue;
    }
    bool valid = true;
    for (size_t k = 1; k < cl; k++) {
      if ((static_cast<unsigned char>(src[i + k]) & 0xC0) != 0x80) {
        valid = false;
        break;
      }
    }
    if (!valid) {
      i++;
      continue;
    }
    if (pendingSpace) {
      if (o + 1 + cl >= cap) break;
      dst[o++] = ' ';
      pendingSpace = false;
    }
    if (o + cl >= cap) break;
    memcpy(dst + o, src + i, cl);
    o += cl;
    i += cl;
  }
  while (o > 0 && dst[o - 1] == ' ') o--;
  dst[o] = '\0';
}

void format_time(char *out, size_t cap, int seconds) {
  if (seconds < 0) seconds = 0;
  int h = seconds / 3600;
  int m = (seconds % 3600) / 60;
  int s = seconds % 60;
  if (h > 0) {
    snprintf(out, cap, "%d:%02d:%02d", h, m, s);
  } else {
    snprintf(out, cap, "%d:%02d", m, s);
  }
}

float current_position(float pos_base, bool playing, uint32_t base_ms, uint32_t now,
                       float duration) {
  float pos = pos_base;
  if (playing) pos += (now - base_ms) / 1000.0f;
  if (pos < 0.0f) pos = 0.0f;
  if (duration > 0.0f && pos > duration) pos = duration;
  return pos;
}

int progress_width(float pos, float duration, int width) {
  if (duration <= 0.0f) return 0;
  int fill = (int)(width * pos / duration + 0.5f);
  if (fill < 0) fill = 0;
  if (fill > 0 && fill < 4) fill = 4;
  if (fill > width) fill = width;
  return fill;
}

uint32_t clock_local_seconds(int64_t epoch, int32_t offset, uint32_t elapsed_ms) {
  int64_t total = epoch + static_cast<int64_t>(offset) +
                  static_cast<int64_t>(elapsed_ms / 1000u);
  int64_t day = total % 86400;
  if (day < 0) day += 86400;
  return static_cast<uint32_t>(day);
}

CivilDate clock_local_date(int64_t epoch, int32_t offset, uint32_t elapsed_ms) {
  const int64_t total = epoch + static_cast<int64_t>(offset) +
                        static_cast<int64_t>(elapsed_ms / 1000u);
  int64_t days = total / 86400;
  if (total % 86400 < 0) days--;  // floor division for pre-1970 timestamps

  CivilDate out;
  int64_t weekday = (days + 3) % 7;  // 1970-01-01 was Thursday (3 with Monday=0)
  if (weekday < 0) weekday += 7;
  out.weekday = static_cast<uint8_t>(weekday);

  // Howard Hinnant's civil_from_days, valid across the full int64 day range.
  const int64_t z = days + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const uint64_t doe = static_cast<uint64_t>(z - era * 146097);
  const uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t year = static_cast<int64_t>(yoe) + era * 400;
  const uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const uint64_t mp = (5 * doy + 2) / 153;
  const uint64_t day = doy - (153 * mp + 2) / 5 + 1;
  const uint64_t month = mp + (mp < 10 ? 3 : -9);
  year += (month <= 2);
  if (year > 2147483647LL) year = 2147483647LL;
  if (year < -2147483648LL) year = -2147483648LL;
  out.year = static_cast<int32_t>(year);
  out.month = static_cast<uint8_t>(month);
  out.day = static_cast<uint8_t>(day);
  return out;
}

void format_clock(char *out, size_t cap, bool available, uint32_t second_of_day) {
  if (!out || cap == 0) return;
  if (!available || second_of_day >= 86400u) {
    snprintf(out, cap, "--:--");
    return;
  }
  snprintf(out, cap, "%02u:%02u", static_cast<unsigned>(second_of_day / 3600u),
           static_cast<unsigned>((second_of_day % 3600u) / 60u));
}

bool build_url_path(char *out, size_t cap, const char *path, const char *token) {
  if (!out || cap == 0) return false;
  out[0] = '\0';
  if (!path) path = "";
  if (!token) token = "";

  size_t o = 0;
  auto fail = [&]() {
    out[0] = '\0';
    return false;
  };
  auto put = [&](char c) {
    if (o + 1 >= cap) return false;
    out[o++] = c;
    return true;
  };
  for (size_t i = 0; path[i]; i++) {
    if (!put(path[i])) return fail();
  }
  if (token[0] == '\0') {
    out[o] = '\0';
    return true;
  }
  if (!put('?')) return fail();
  const char *prefix = "token=";
  for (size_t i = 0; prefix[i]; i++) {
    if (!put(prefix[i])) return fail();
  }
  static const char HEX[] = "0123456789ABCDEF";
  for (size_t i = 0; token[i]; i++) {
    unsigned char c = static_cast<unsigned char>(token[i]);
    bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
    if (unreserved) {
      if (!put(static_cast<char>(c))) return fail();
    } else {
      if (!put('%') || !put(HEX[c >> 4]) || !put(HEX[c & 0x0F])) return fail();
    }
  }
  out[o] = '\0';
  return true;
}

bool layout_title(const char *title, int col_w, TextWidthFn measure, void *ctx, char *line1,
                  char *line2) {
  line1[0] = '\0';
  line2[0] = '\0';

  if (measure(title, ctx) <= col_w) {
    copy_utf8(line1, TITLE_CAP, title);
    return false;
  }

  int width = 0;
  int i = 0;
  int lastSpace = -1;
  char ch[8];
  while (title[i]) {
    size_t cl = utf8_char_len(static_cast<unsigned char>(title[i]));
    if (cl > 1) {
      // validate the continuation bytes; bail out on broken UTF-8
      bool ok = true;
      for (size_t k = 1; k < cl; k++) {
        if ((static_cast<unsigned char>(title[i + k]) & 0xC0) != 0x80) ok = false;
      }
      if (!ok) {
        i++;
        continue;
      }
    }
    if (cl >= sizeof(ch)) cl = 1;
    memcpy(ch, title + i, cl);
    ch[cl] = '\0';
    int cw = measure(ch, ctx);
    if (width + cw > col_w) break;
    width += cw;
    bool isSpace = (cl == 1 && ch[0] == ' ');
    i += cl;
    if (isSpace) lastSpace = i;
  }
  if (title[i] == ' ' && i > 0) lastSpace = i;

  if (lastSpace > 0) {
    int l1len = lastSpace;
    while (l1len > 0 && title[l1len - 1] == ' ') l1len--;
    const char *rest = title + lastSpace;
    while (*rest == ' ') rest++;
    if (l1len > 0 && *rest) {
      char l1[TITLE_CAP];
      copy_utf8(l1, sizeof(l1), title);
      l1[l1len] = '\0';
      if (measure(rest, ctx) <= col_w && l1len + strlen(rest) + 1 <= TITLE_CAP) {
        copy_utf8(line1, TITLE_CAP, l1);
        copy_utf8(line2, TITLE_CAP, rest);
        return false;
      }
    }
  }
  return true;
}

bool step_marquee(Marquee &m, int text_width, int col_w, uint32_t dt, float speed,
                  uint32_t pause_ms) {
  if (m.phase == 0) {
    m.phaseMs += dt;
    if (m.phaseMs >= pause_ms) {
      m.phase = 1;
      m.phaseMs = 0;
    }
    return false;
  }
  if (m.phase == 1) {
    int before = (int)(m.offset + 0.5f);
    float maxOffset = (float)(text_width - col_w);
    m.offset += speed * dt / 1000.0f;
    if (m.offset >= maxOffset) {
      m.offset = maxOffset;
      m.phase = 2;
      m.phaseMs = 0;
      return true;
    }
    return (int)(m.offset + 0.5f) != before;
  }
  m.phaseMs += dt;
  if (m.phaseMs >= pause_ms) {
    m.offset = 0.0f;
    m.phase = 0;
    m.phaseMs = 0;
    return true;
  }
  return false;
}

BgGradient cover_gradient(const uint8_t *rgb565, size_t pixels, uint32_t fallback) {
  if (!rgb565 || pixels == 0) return {fallback, fallback};

  auto decode = [rgb565](size_t i) {
    const uint16_t p = static_cast<uint16_t>(rgb565[i * 2] | (rgb565[i * 2 + 1] << 8));
    const uint32_t r5 = (p >> 11) & 0x1F;
    const uint32_t g6 = (p >> 5) & 0x3F;
    const uint32_t b5 = p & 0x1F;
    return (((r5 << 3) | (r5 >> 2)) << 16) | (((g6 << 2) | (g6 >> 4)) << 8) |
           ((b5 << 3) | (b5 >> 2));
  };

  // Quantize to 3 bits per channel (512 bins) and average the exact colors of
  // the winning bin; avoids a second large accumulator table.
  uint16_t counts[512] = {};
  for (size_t i = 0; i < pixels; i++) {
    const uint32_t c = decode(i);
    counts[((c >> 21) << 6) | (((c >> 13) & 7) << 3) | ((c >> 5) & 7)]++;
  }
  int best = 0;
  for (int i = 1; i < 512; i++) {
    if (counts[i] > counts[best]) best = i;
  }

  uint32_t sum_r = 0, sum_g = 0, sum_b = 0, n = 0;
  for (size_t i = 0; i < pixels; i++) {
    const uint32_t c = decode(i);
    if ((((c >> 21) << 6) | (((c >> 13) & 7) << 3) | ((c >> 5) & 7)) != best) continue;
    sum_r += (c >> 16) & 0xFF;
    sum_g += (c >> 8) & 0xFF;
    sum_b += c & 0xFF;
    n++;
  }
  if (n == 0) return {fallback, fallback};

  auto channel = [](uint32_t sum, uint32_t count, uint32_t percent, uint32_t cap) {
    uint32_t value = (sum / count) * percent / 100;
    return value > cap ? cap : value;
  };
  const uint32_t top = (channel(sum_r, n, 32, 64) << 16) |
                       (channel(sum_g, n, 32, 64) << 8) |
                       channel(sum_b, n, 32, 64);
  const uint32_t bottom = (channel(sum_r, n, 11, 22) << 16) |
                          (channel(sum_g, n, 11, 22) << 8) |
                          channel(sum_b, n, 11, 22);
  return {top, bottom};
}

uint32_t gradient_pixel(uint32_t top, uint32_t bottom, int x, int y, int height) {
  if (top == bottom) return top;
  if (height < 2) return top;
  if (y < 0) y = 0;
  if (y >= height) y = height - 1;

  static const uint8_t BAYER[4][4] = {
      {0, 8, 2, 10},
      {12, 4, 14, 6},
      {3, 11, 1, 9},
      {15, 7, 13, 5},
  };
  const uint32_t bx = static_cast<uint32_t>(((x % 4) + 4) % 4);
  const uint32_t bayer = BAYER[static_cast<uint32_t>(y) & 3u][bx];
  const uint32_t den = static_cast<uint32_t>(height - 1);
  const uint32_t row = static_cast<uint32_t>(y);
  const uint32_t D = den * 255u;

  // Ordered-dither each channel straight to the panel's RGB565 precision
  // (5 bits red/blue, 6 bits green), then expand back to 8 bits per channel.
  auto channel = [&](uint32_t top_c, uint32_t bottom_c, uint32_t levels) -> uint32_t {
    const uint32_t num = top_c * (den - row) + bottom_c * row;
    const uint32_t scaled = num * (levels - 1u) * 16u;
    const uint32_t threshold = bayer * D;
    uint32_t level = (2u * (scaled + threshold) + D) / (32u * D);
    if (level >= levels) level = levels - 1u;
    return levels == 32u ? ((level << 3) | (level >> 2)) : ((level << 2) | (level >> 4));
  };

  const uint32_t r = channel((top >> 16) & 0xFF, (bottom >> 16) & 0xFF, 32u);
  const uint32_t g = channel((top >> 8) & 0xFF, (bottom >> 8) & 0xFF, 64u);
  const uint32_t b = channel(top & 0xFF, bottom & 0xFF, 32u);
  return (r << 16) | (g << 8) | b;
}

BatteryLevel battery_level(int percent) {
  if (percent < 0) return BatteryLevel::Unknown;
  if (percent <= 10) return BatteryLevel::Empty;
  if (percent <= 25) return BatteryLevel::Low;
  if (percent <= 50) return BatteryLevel::Medium;
  if (percent < 90) return BatteryLevel::High;
  return BatteryLevel::Full;
}

void format_battery(char *out, size_t cap, int percent) {
  if (!out || cap == 0) return;
  if (percent < 0) {
    snprintf(out, cap, "--");
    return;
  }
  if (percent > 100) percent = 100;
  snprintf(out, cap, "%d%%", percent);
}

void format_percent(char *out, size_t cap, bool available, float percent) {
  if (!out || cap == 0) return;
  if (!available) {
    snprintf(out, cap, "--");
    return;
  }
  if (percent < 0.0f) percent = 0.0f;
  if (percent > 100.0f) percent = 100.0f;
  snprintf(out, cap, "%.0f%%", percent);
}

void format_temp(char *out, size_t cap, bool available, float celsius) {
  if (!out || cap == 0) return;
  if (!available) {
    snprintf(out, cap, "--");
    return;
  }
  snprintf(out, cap, "%.1f °C", celsius);
}

void format_storage(char *out, size_t cap, bool available, uint32_t used_mib,
                    uint32_t total_mib, Language language) {
  if (!out || cap == 0) return;
  if (!available || total_mib == 0) {
    snprintf(out, cap, "--");
    return;
  }
  if (used_mib > total_mib) used_mib = total_mib;
  const bool en = language == Language::English;
  if (total_mib > 1024) {
    snprintf(out, cap, en ? "%.1f / %.1f GB" : "%.1f / %.1f ГБ", used_mib / 1024.0f,
             total_mib / 1024.0f);
  } else {
    snprintf(out, cap, en ? "%u / %u MB" : "%u / %u МБ", static_cast<unsigned>(used_mib),
             static_cast<unsigned>(total_mib));
  }
}

void format_uptime(char *out, size_t cap, bool available, uint32_t seconds, Language language) {
  if (!out || cap == 0) return;
  if (!available) {
    snprintf(out, cap, "--");
    return;
  }
  const bool en = language == Language::English;
  if (seconds < 60) {
    snprintf(out, cap, en ? "%u s" : "%u с", static_cast<unsigned>(seconds));
  } else if (seconds < 3600) {
    snprintf(out, cap, en ? "%u min" : "%u мин", static_cast<unsigned>(seconds / 60));
  } else if (seconds < 86400) {
    snprintf(out, cap, en ? "%u h %u min" : "%u ч %u мин",
             static_cast<unsigned>(seconds / 3600),
             static_cast<unsigned>((seconds % 3600) / 60));
  } else {
    snprintf(out, cap, en ? "%u d %u h" : "%u д %u ч", static_cast<unsigned>(seconds / 86400),
             static_cast<unsigned>((seconds % 86400) / 3600));
  }
}

void format_rate(char *out, size_t cap, bool available, float bytes_per_sec,
                 Language language) {
  if (!out || cap == 0) return;
  if (!available) {
    snprintf(out, cap, "--");
    return;
  }
  if (bytes_per_sec < 0.0f) bytes_per_sec = 0.0f;
  const bool en = language == Language::English;
  if (bytes_per_sec < 1024.0f) {
    snprintf(out, cap, en ? "%.0f B/s" : "%.0f Б/с", bytes_per_sec);
  } else if (bytes_per_sec < 1024.0f * 1024.0f) {
    snprintf(out, cap, en ? "%.1f KB/s" : "%.1f КБ/с", bytes_per_sec / 1024.0f);
  } else {
    snprintf(out, cap, en ? "%.1f MB/s" : "%.1f МБ/с", bytes_per_sec / (1024.0f * 1024.0f));
  }
}

void format_process(char *out, size_t cap, bool available, float cpu_percent,
                    uint32_t mem_mib, Language language) {
  if (!out || cap == 0) return;
  if (!available) {
    snprintf(out, cap, "--");
    return;
  }
  if (cpu_percent < 0.0f) cpu_percent = 0.0f;
  if (cpu_percent > 100.0f) cpu_percent = 100.0f;
  const bool en = language == Language::English;
  if (mem_mib >= 1024) {
    snprintf(out, cap, en ? "%.0f%% · %.1f GB" : "%.0f%% · %.1f ГБ", cpu_percent,
             mem_mib / 1024.0f);
  } else {
    snprintf(out, cap, en ? "%.0f%% · %u MB" : "%.0f%% · %u МБ", cpu_percent,
             static_cast<unsigned>(mem_mib));
  }
}

namespace {

constexpr int BRIGHTNESS_OPTIONS[] = {40, 80, 120, 160, 200, 255};
constexpr uint32_t DIM_OPTIONS[] = {0, 15000, 30000, 60000, 120000};
constexpr uint32_t OFF_OPTIONS[] = {0, 60000, 300000, 900000};

const char *const TEXT_RU[] = {
    "Мультимедиа",
    "Система",
    "Настройки",
    "Ничего не играет",
    "Без названия",
    "Нет данных ПК",
    "CPU",
    "Температура",
    "Память",
    "Диск",
    "Аптайм",
    "Яркость",
    "Автозатемнение",
    "Автовыключение",
    "Фон",
    "Язык",
    "Акцент",
    "B — строка, A — изменить",
    "Подключение к Wi-Fi",
    "Подключение к ПК",
    "Нет связи с ПК",
};

const char *const TEXT_EN[] = {
    "Multimedia",
    "System",
    "Settings",
    "Nothing playing",
    "Untitled",
    "No PC data",
    "CPU",
    "Temperature",
    "Memory",
    "Disk",
    "Uptime",
    "Brightness",
    "Auto-dim",
    "Auto-off",
    "Background",
    "Language",
    "Accent",
    "B — next row, A — change",
    "Connecting to Wi-Fi",
    "Connecting to PC",
    "No connection to PC",
};

static_assert(sizeof(TEXT_RU) / sizeof(TEXT_RU[0]) == static_cast<size_t>(TextKey::Count),
              "TEXT_RU must match TextKey");
static_assert(sizeof(TEXT_EN) / sizeof(TEXT_EN[0]) == static_cast<size_t>(TextKey::Count),
              "TEXT_EN must match TextKey");

const char *const EXTRA_TEXT_RU[] = {
    "Экран",
    "Поворот",
    "Яркость затемнения",
    "Автовозврат",
    "Батарея",
    "Диск",
    "Обычный",
    "Перевёрнутый",
    "Вкл",
    "Выкл",
    "GPU",
    "Темп. GPU",
    "Видеопамять",
    "Приём сети",
    "Отдача сети",
    "Нет процессов",
};

const char *const EXTRA_TEXT_EN[] = {
    "Display",
    "Rotation",
    "Dim brightness",
    "Auto-return",
    "Battery",
    "Disk",
    "Normal",
    "Flipped",
    "On",
    "Off",
    "GPU",
    "GPU temp",
    "VRAM",
    "Download",
    "Upload",
    "No processes",
};

static_assert(sizeof(EXTRA_TEXT_RU) / sizeof(EXTRA_TEXT_RU[0]) ==
                  static_cast<size_t>(ExtraTextKey::Count),
              "EXTRA_TEXT_RU must match ExtraTextKey");
static_assert(sizeof(EXTRA_TEXT_EN) / sizeof(EXTRA_TEXT_EN[0]) ==
                  static_cast<size_t>(ExtraTextKey::Count),
              "EXTRA_TEXT_EN must match ExtraTextKey");

const char *const HOME_TEXT_RU[] = {
    "Главная",
    "ОЗУ",
    "Приём",
    "Отдача",
};

const char *const HOME_TEXT_EN[] = {
    "Home",
    "RAM",
    "Down",
    "Up",
};

static_assert(sizeof(HOME_TEXT_RU) / sizeof(HOME_TEXT_RU[0]) ==
                  static_cast<size_t>(HomeTextKey::Count),
              "HOME_TEXT_RU must match HomeTextKey");
static_assert(sizeof(HOME_TEXT_EN) / sizeof(HOME_TEXT_EN[0]) ==
                  static_cast<size_t>(HomeTextKey::Count),
              "HOME_TEXT_EN must match HomeTextKey");

uint32_t next_option(const uint32_t *options, size_t count, uint32_t current) {
  for (size_t i = 0; i < count; i++) {
    if (options[i] == current) return options[(i + 1) % count];
  }
  return options[0];
}

}  // namespace

bool validLanguage(int language) {
  return language == static_cast<int>(Language::Russian) ||
         language == static_cast<int>(Language::English);
}

const char *language_name(Language language) {
  return language == Language::English ? "English" : "Русский";
}

const char *text(TextKey key, Language language) {
  const size_t index = static_cast<size_t>(key);
  if (index >= static_cast<size_t>(TextKey::Count)) return "";
  return (language == Language::English ? TEXT_EN : TEXT_RU)[index];
}

const char *extra_text(ExtraTextKey key, Language language) {
  const size_t index = static_cast<size_t>(key);
  if (index >= static_cast<size_t>(ExtraTextKey::Count)) return "";
  return (language == Language::English ? EXTRA_TEXT_EN : EXTRA_TEXT_RU)[index];
}

const char *home_text(HomeTextKey key, Language language) {
  const size_t index = static_cast<size_t>(key);
  if (index >= static_cast<size_t>(HomeTextKey::Count)) return "";
  return (language == Language::English ? HOME_TEXT_EN : HOME_TEXT_RU)[index];
}

void format_date(char *out, size_t cap, bool available, const CivilDate &date,
                 Language language) {
  if (!out || cap == 0) return;
  if (!available || date.month < 1 || date.month > 12 || date.day < 1 || date.day > 31 ||
      date.weekday > 6) {
    snprintf(out, cap, "--");
    return;
  }
  static const char *const MONTHS_RU[] = {"янв", "фев", "мар", "апр", "мая", "июн",
                                          "июл", "авг", "сен", "окт", "ноя", "дек"};
  static const char *const MONTHS_EN[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  static const char *const WEEKDAYS_RU[] = {"пн", "вт", "ср", "чт", "пт", "сб", "вс"};
  static const char *const WEEKDAYS_EN[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  const size_t month = static_cast<size_t>(date.month - 1);
  const size_t weekday = static_cast<size_t>(date.weekday);
  if (language == Language::English) {
    snprintf(out, cap, "%s, %u %s", WEEKDAYS_EN[weekday], static_cast<unsigned>(date.day),
             MONTHS_EN[month]);
  } else {
    snprintf(out, cap, "%u %s, %s", static_cast<unsigned>(date.day), MONTHS_RU[month],
             WEEKDAYS_RU[weekday]);
  }
}

bool validBrightness(int brightness) {
  return brightness >= SETTINGS_BRIGHTNESS_MIN && brightness <= SETTINGS_BRIGHTNESS_MAX;
}

bool validDimMs(uint32_t dim_ms) {
  for (uint32_t option : DIM_OPTIONS) {
    if (dim_ms == option) return true;
  }
  return false;
}

bool validOffMs(uint32_t off_ms) {
  for (uint32_t option : OFF_OPTIONS) {
    if (off_ms == option) return true;
  }
  return false;
}

bool validBackground(int background) {
  return background == static_cast<int>(BackgroundStyle::Solid) ||
         background == static_cast<int>(BackgroundStyle::Gradient);
}

void format_dim(char *out, size_t cap, uint32_t dim_ms, Language language) {
  if (!out || cap == 0) return;
  const bool en = language == Language::English;
  if (dim_ms == 0) {
    snprintf(out, cap, en ? "Off" : "Выкл");
  } else if (dim_ms >= 60000 && dim_ms % 60000 == 0) {
    snprintf(out, cap, en ? "%u min" : "%u мин", static_cast<unsigned>(dim_ms / 60000));
  } else {
    snprintf(out, cap, en ? "%u s" : "%u с", static_cast<unsigned>(dim_ms / 1000));
  }
}

const char *background_name(BackgroundStyle style, Language language) {
  if (style == BackgroundStyle::Gradient) {
    return language == Language::English ? "Gradient" : "Градиент";
  }
  return language == Language::English ? "Solid" : "Сплошной";
}

bool validAccentTheme(int theme) {
  return theme >= static_cast<int>(AccentTheme::Teal) &&
         theme <= static_cast<int>(AccentTheme::Rose);
}

const char *accent_name(AccentTheme theme, Language language) {
  static const char *const NAMES_RU[] = {"Бирюзовый", "Синий", "Фиолетовый", "Янтарный",
                                         "Розовый"};
  static const char *const NAMES_EN[] = {"Teal", "Blue", "Violet", "Amber", "Rose"};
  const size_t index = static_cast<size_t>(theme);
  if (index >= sizeof(NAMES_RU) / sizeof(NAMES_RU[0])) return NAMES_RU[0];
  return (language == Language::English ? NAMES_EN : NAMES_RU)[index];
}

uint32_t accent_color(AccentTheme theme) {
  switch (theme) {
    case AccentTheme::Blue:
      return 0x60A5FA;
    case AccentTheme::Violet:
      return 0xA78BFA;
    case AccentTheme::Amber:
      return 0xFBBF24;
    case AccentTheme::Rose:
      return 0xFB7185;
    case AccentTheme::Teal:
    default:
      return 0x5EEAD4;
  }
}

void Settings::configure(int default_brightness, uint32_t default_dim_ms,
                         uint32_t default_off_ms, int default_background,
                         int default_language, int default_accent) {
  brightness = validBrightness(default_brightness) ? default_brightness : 200;
  dimMs = validDimMs(default_dim_ms) ? default_dim_ms : SETTINGS_DIM_DEFAULT_MS;
  offMs = validOffMs(default_off_ms) ? default_off_ms : SETTINGS_OFF_DEFAULT_MS;
  background = validBackground(default_background)
                   ? static_cast<BackgroundStyle>(default_background)
                   : BackgroundStyle::Solid;
  language = validLanguage(default_language) ? static_cast<Language>(default_language)
                                             : Language::Russian;
  accent = validAccentTheme(default_accent) ? static_cast<AccentTheme>(default_accent)
                                            : AccentTheme::Teal;
  row = 0;
}

void Settings::restore(int stored_brightness, uint32_t stored_dim_ms, uint32_t stored_off_ms,
                       int stored_background, int stored_language, int stored_accent) {
  if (validBrightness(stored_brightness)) brightness = stored_brightness;
  if (validDimMs(stored_dim_ms)) dimMs = stored_dim_ms;
  if (validOffMs(stored_off_ms)) offMs = stored_off_ms;
  if (validBackground(stored_background)) {
    background = static_cast<BackgroundStyle>(stored_background);
  }
  if (validLanguage(stored_language)) {
    language = static_cast<Language>(stored_language);
  }
  if (validAccentTheme(stored_accent)) {
    accent = static_cast<AccentTheme>(stored_accent);
  }
}

void Settings::nextRow() {
  row = static_cast<uint8_t>((row + 1) % ROW_COUNT);
}

bool Settings::changeSelected() {
  if (row == 0) {
    int next = BRIGHTNESS_OPTIONS[0];
    for (int option : BRIGHTNESS_OPTIONS) {
      if (option > brightness) {
        next = option;
        break;
      }
    }
    if (next == brightness) return false;
    brightness = next;
    return true;
  }
  if (row == 1) {
    uint32_t next = next_option(DIM_OPTIONS, sizeof(DIM_OPTIONS) / sizeof(DIM_OPTIONS[0]), dimMs);
    if (next == dimMs) return false;
    dimMs = next;
    return true;
  }
  if (row == 2) {
    uint32_t next = next_option(OFF_OPTIONS, sizeof(OFF_OPTIONS) / sizeof(OFF_OPTIONS[0]), offMs);
    if (next == offMs) return false;
    offMs = next;
    return true;
  }
  if (row == 3) {
    background = background == BackgroundStyle::Solid ? BackgroundStyle::Gradient
                                                      : BackgroundStyle::Solid;
    return true;
  }
  if (row == 4) {
    language = language == Language::Russian ? Language::English : Language::Russian;
    return true;
  }
  const uint8_t next = (static_cast<uint8_t>(accent) + 1) % 5;
  if (next == static_cast<uint8_t>(accent)) return false;
  accent = static_cast<AccentTheme>(next);
  return true;
}

namespace {

constexpr int DIM_BRIGHTNESS_OPTIONS[] = {10, 30, 60, 100};
constexpr uint32_t RETURN_OPTIONS[] = {0, 15000, 30000, 60000};

bool validFlag(int value) { return value == 0 || value == 1; }

}  // namespace

bool validDimBrightness(int brightness) {
  for (int option : DIM_BRIGHTNESS_OPTIONS) {
    if (brightness == option) return true;
  }
  return false;
}

bool validReturnMs(uint32_t return_ms) {
  for (uint32_t option : RETURN_OPTIONS) {
    if (return_ms == option) return true;
  }
  return false;
}

const char *rotation_name(bool flipped, Language language) {
  const ExtraTextKey key =
      flipped ? ExtraTextKey::RotationFlipped : ExtraTextKey::RotationNormal;
  return extra_text(key, language);
}

const char *on_off_name(bool on, Language language) {
  return extra_text(on ? ExtraTextKey::ValueOn : ExtraTextKey::ValueOff, language);
}

void DisplayOptions::configure() {
  flipped = false;
  dimBrightness = DISPLAY_DIM_DEFAULT;
  returnMs = DISPLAY_RETURN_DEFAULT_MS;
  showBattery = true;
  diskIndex = 0;
  row = 0;
}

void DisplayOptions::restore(int stored_flipped, int stored_dim_brightness,
                             uint32_t stored_return_ms, int stored_show_battery,
                             int stored_disk_index) {
  if (validFlag(stored_flipped)) flipped = stored_flipped != 0;
  if (validDimBrightness(stored_dim_brightness)) dimBrightness = stored_dim_brightness;
  if (validReturnMs(stored_return_ms)) returnMs = stored_return_ms;
  if (validFlag(stored_show_battery)) showBattery = stored_show_battery != 0;
  if (stored_disk_index >= 0 && stored_disk_index <= 255) {
    diskIndex = static_cast<uint8_t>(stored_disk_index);
  }
}

void DisplayOptions::nextRow() {
  row = static_cast<uint8_t>((row + 1) % ROW_COUNT);
}

bool DisplayOptions::changeSelected(uint8_t diskCount) {
  if (row == 0) {
    flipped = !flipped;
    return true;
  }
  if (row == 1) {
    int next = DIM_BRIGHTNESS_OPTIONS[0];
    for (int option : DIM_BRIGHTNESS_OPTIONS) {
      if (option > dimBrightness) {
        next = option;
        break;
      }
    }
    if (next == dimBrightness) return false;
    dimBrightness = next;
    return true;
  }
  if (row == 2) {
    uint32_t next =
        next_option(RETURN_OPTIONS, sizeof(RETURN_OPTIONS) / sizeof(RETURN_OPTIONS[0]),
                    returnMs);
    if (next == returnMs) return false;
    returnMs = next;
    return true;
  }
  if (row == 3) {
    showBattery = !showBattery;
    return true;
  }
  if (diskCount <= 1) return false;
  diskIndex = static_cast<uint8_t>((diskIndex + 1) % diskCount);
  return true;
}

bool DisplayOptions::clampDisk(uint8_t diskCount) {
  if (diskCount == 0 || diskIndex < diskCount) return false;
  diskIndex = static_cast<uint8_t>(diskCount - 1);
  return true;
}

void AutoReturn::configure(uint32_t timeout_ms, uint32_t now) {
  timeout_ms_ = timeout_ms;
  activity(now);
}

void AutoReturn::activity(uint32_t now) {
  last_activity_ms_ = now;
  fired_ = false;
}

bool AutoReturn::due(uint32_t now, bool eligible) {
  if (timeout_ms_ == 0 || !eligible || fired_) return false;
  if (now - last_activity_ms_ < timeout_ms_) return false;
  fired_ = true;
  return true;
}

bool auto_return_to_home(AutoReturn &ar, uint32_t now, bool eligible, bool on_home) {
  if (on_home) return false;
  return ar.due(now, eligible);
}

ScreenTimer::ScreenTimer(uint32_t dim_ms, uint32_t off_ms)
    : dim_ms_(dim_ms), off_ms_(off_ms) {}

ScreenLevel ScreenTimer::level_at(uint32_t now) const {
  uint32_t idle = now - last_activity_ms_;
  if (off_ms_ != 0 && idle >= off_ms_) return ScreenLevel::Off;
  if (dim_ms_ != 0 && idle >= dim_ms_) return ScreenLevel::Dimmed;
  return ScreenLevel::Awake;
}

void ScreenTimer::activity(uint32_t now) {
  last_activity_ms_ = now;
  level_ = ScreenLevel::Awake;
}

void ScreenTimer::setDimMs(uint32_t dim_ms, uint32_t now) {
  setTimers(dim_ms, off_ms_, now);
}

void ScreenTimer::setTimers(uint32_t dim_ms, uint32_t off_ms, uint32_t now) {
  dim_ms_ = dim_ms;
  off_ms_ = off_ms;
  activity(now);
}

ScreenLevel ScreenTimer::update(uint32_t now) {
  level_ = level_at(now);
  return level_;
}

bool ScreenTimer::press(uint32_t now) {
  ScreenLevel before = level_at(now);
  last_activity_ms_ = now;
  level_ = ScreenLevel::Awake;
  return before != ScreenLevel::Awake;
}

void HoldButton::press(uint32_t now) {
  pressMs_ = now;
  holdSent_ = false;
}

ButtonAction HoldButton::update(bool pressed, uint32_t now, uint32_t hold_ms) {
  if (pressed && !holdSent_ && pressMs_ != 0 && now - pressMs_ >= hold_ms) {
    holdSent_ = true;
    return ButtonAction::Prev;
  }
  return ButtonAction::None;
}

ButtonAction HoldButton::release() {
  ButtonAction action =
      (!holdSent_ && pressMs_ != 0) ? ButtonAction::PlayPause : ButtonAction::None;
  pressMs_ = 0;
  holdSent_ = false;
  return action;
}

void Menu::open(uint8_t current, uint8_t count) {
  if (count == 0) {
    close();
    return;
  }
  open_ = true;
  count_ = count;
  highlight_ = current < count ? current : 0;
}

void Menu::close() {
  open_ = false;
}

void Menu::next() {
  if (!open_ || count_ == 0) return;
  highlight_ = static_cast<uint8_t>((highlight_ + 1) % count_);
}

uint8_t Menu::select() {
  const uint8_t item = highlight_;
  close();
  return item;
}

namespace {

bool starts_with_ci(const char *text, const char *prefix) {
  for (; *prefix; text++, prefix++) {
    char a = *text;
    char b = *prefix;
    if (a >= 'A' && a <= 'Z') a = a - 'A' + 'a';
    if (b >= 'A' && b <= 'Z') b = b - 'A' + 'a';
    if (a != b) return false;
  }
  return true;
}

}  // namespace

ArtFetcher::ArtFetcher(uint8_t *buf, size_t cap, uint32_t timeout_ms)
    : buf_(buf), cap_(cap), timeout_ms_(timeout_ms) {
  header_[0] = '\0';
}

void ArtFetcher::start_parser() {
  header_len_ = 0;
  header_[0] = '\0';
  headers_done_ = false;
  received_ = 0;
  phase_ = ArtPhase::Fetching;
  error_ = ArtError::None;
}

void ArtFetcher::fail(ArtError err) {
  phase_ = ArtPhase::Failed;
  error_ = err;
  have_[0] = '\0';
}

void ArtFetcher::abort() {
  if (phase_ == ArtPhase::Fetching) {
    phase_ = ArtPhase::Idle;
    error_ = ArtError::None;
    tried_[0] = '\0';
  }
}

void ArtFetcher::reset_retries() {
  tried_[0] = '\0';
  if (phase_ == ArtPhase::Failed) {
    phase_ = ArtPhase::Idle;
    error_ = ArtError::None;
  }
}

bool ArtFetcher::has_buffer(const char *hash) const {
  return hash != nullptr && hash[0] != '\0' && strcmp(have_, hash) == 0;
}

bool ArtFetcher::request(const char *hash, uint32_t now) {
  if (!hash) hash = "";
  const bool hash_changed = strcmp(hash, current_) != 0;
  if (hash_changed) {
    if (phase_ == ArtPhase::Fetching) {
      phase_ = ArtPhase::Idle;
      error_ = ArtError::None;
      tried_[0] = '\0';
    }
    copy_str(current_, sizeof(current_), hash);
  }
  if (current_[0] == '\0') return false;
  if (phase_ == ArtPhase::Fetching) return false;
  if (phase_ == ArtPhase::Ready && strcmp(have_, current_) == 0) return false;
  if (strcmp(tried_, current_) == 0) return false;

  if (strcmp(have_, current_) != 0) have_[0] = '\0';
  copy_str(tried_, sizeof(tried_), current_);
  start_parser();
  start_ms_ = now;
  return true;
}

void ArtFetcher::tick(uint32_t now) {
  if (phase_ == ArtPhase::Fetching && now - start_ms_ >= timeout_ms_) {
    fail(ArtError::Timeout);
  }
}

void ArtFetcher::on_disconnect(uint32_t now) {
  (void)now;
  if (phase_ == ArtPhase::Fetching) fail(ArtError::Disconnected);
}

ArtError ArtFetcher::parse_headers() {
  char *line_end = strstr(header_, "\r\n");
  if (!line_end || strncmp(header_, "HTTP/", 5) != 0) return ArtError::BadResponse;
  char *space = strchr(header_, ' ');
  if (!space) return ArtError::BadResponse;
  if (atoi(space + 1) != 200) return ArtError::Http;

  long content_length = -1;
  const char *p = line_end + 2;
  const char *end = header_ + header_len_;
  while (p < end) {
    const char *eol = strstr(p, "\r\n");
    if (!eol || eol == p) break;
    if (starts_with_ci(p, "Content-Length:")) {
      const char *value = p + 15;
      while (value < eol && (*value == ' ' || *value == '\t')) value++;
      char *value_end = nullptr;
      content_length = strtol(value, &value_end, 10);
      if (value_end == value) content_length = -1;
    }
    p = eol + 2;
  }
  if (content_length != static_cast<long>(cap_)) return ArtError::BadResponse;
  return ArtError::None;
}

void ArtFetcher::feed(const uint8_t *data, size_t len, uint32_t now) {
  (void)now;
  if (phase_ != ArtPhase::Fetching || !data) return;
  size_t off = 0;
  while (off < len && phase_ == ArtPhase::Fetching) {
    if (!headers_done_) {
      while (off < len && !headers_done_) {
        if (header_len_ >= sizeof(header_) - 1) {
          fail(ArtError::BadResponse);
          return;
        }
        header_[header_len_++] = static_cast<char>(data[off++]);
        header_[header_len_] = '\0';
        if (header_len_ >= 4 &&
            memcmp(header_ + header_len_ - 4, "\r\n\r\n", 4) == 0) {
          headers_done_ = true;
          ArtError err = parse_headers();
          if (err != ArtError::None) {
            fail(err);
            return;
          }
        }
      }
      continue;
    }
    size_t avail = len - off;
    size_t need = cap_ - received_;
    size_t take = avail < need ? avail : need;
    if (take > 0) {
      memcpy(buf_ + received_, data + off, take);
      received_ += take;
      off += take;
    }
    if (received_ >= cap_) {
      copy_str(have_, sizeof(have_), current_);
      phase_ = ArtPhase::Ready;
      error_ = ArtError::None;
      return;
    }
  }
}

}  // namespace music_core
