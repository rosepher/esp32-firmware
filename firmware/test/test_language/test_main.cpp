#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_language_setting() {
  music_core::Settings s;
  s.configure(200, 30000);
  TEST_ASSERT_EQUAL_UINT8(6, music_core::Settings::ROW_COUNT);
  TEST_ASSERT_TRUE(s.language == music_core::Language::Russian);
  TEST_ASSERT_TRUE(music_core::validLanguage(0));
  TEST_ASSERT_TRUE(music_core::validLanguage(1));
  TEST_ASSERT_FALSE(music_core::validLanguage(-1));
  TEST_ASSERT_FALSE(music_core::validLanguage(2));

  s.configure(200, 30000, 0, 0, 1);
  TEST_ASSERT_TRUE(s.language == music_core::Language::English);
  s.configure(200, 30000, 0, 0, 9);
  TEST_ASSERT_TRUE(s.language == music_core::Language::Russian);

  s.restore(200, 30000, 0, 0, 1);
  TEST_ASSERT_TRUE(s.language == music_core::Language::English);
  s.restore(200, 30000, 0, 0, 7);
  TEST_ASSERT_TRUE(s.language == music_core::Language::English);

  for (int i = 0; i < 4; i++) s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(4, s.row);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.language == music_core::Language::Russian);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.language == music_core::Language::English);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(5, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(0, s.row);
}

void test_localized_text() {
  using music_core::Language;
  using music_core::TextKey;
  using music_core::text;

  TEST_ASSERT_EQUAL_STRING("Русский", music_core::language_name(Language::Russian));
  TEST_ASSERT_EQUAL_STRING("English", music_core::language_name(Language::English));

  struct Entry {
    TextKey key;
    const char *ru;
    const char *en;
  };
  static const Entry ENTRIES[] = {
      {TextKey::ScreenMultimedia, "Мультимедиа", "Multimedia"},
      {TextKey::ScreenSystem, "Система", "System"},
      {TextKey::ScreenSettings, "Настройки", "Settings"},
      {TextKey::NothingPlaying, "Ничего не играет", "Nothing playing"},
      {TextKey::Untitled, "Без названия", "Untitled"},
      {TextKey::SystemNoData, "Нет данных ПК", "No PC data"},
      {TextKey::SystemCpu, "CPU", "CPU"},
      {TextKey::SystemTemperature, "Температура", "Temperature"},
      {TextKey::SystemMemory, "Память", "Memory"},
      {TextKey::SystemDisk, "Диск", "Disk"},
      {TextKey::SystemUptime, "Аптайм", "Uptime"},
      {TextKey::SettingsBrightness, "Яркость", "Brightness"},
      {TextKey::SettingsAutoDim, "Автозатемнение", "Auto-dim"},
      {TextKey::SettingsAutoOff, "Автовыключение", "Auto-off"},
      {TextKey::SettingsBackground, "Фон", "Background"},
      {TextKey::SettingsLanguage, "Язык", "Language"},
      {TextKey::SettingsAccent, "Акцент", "Accent"},
      {TextKey::SettingsHint, "B — строка, A — изменить", "B — next row, A — change"},
      {TextKey::ConnectingWifi, "Подключение к Wi-Fi", "Connecting to Wi-Fi"},
      {TextKey::ConnectingPc, "Подключение к ПК", "Connecting to PC"},
      {TextKey::NoPcConnection, "Нет связи с ПК", "No connection to PC"},
  };
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(TextKey::Count),
                           sizeof(ENTRIES) / sizeof(ENTRIES[0]));
  for (const Entry &e : ENTRIES) {
    TEST_ASSERT_EQUAL_STRING(e.ru, text(e.key, Language::Russian));
    TEST_ASSERT_EQUAL_STRING(e.en, text(e.key, Language::English));
  }
}

void test_localized_formatting() {
  char buf[32];

  music_core::format_dim(buf, sizeof(buf), 0, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("Off", buf);
  music_core::format_dim(buf, sizeof(buf), 15000, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("15 s", buf);
  music_core::format_dim(buf, sizeof(buf), 60000, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("1 min", buf);
  music_core::format_dim(buf, sizeof(buf), 900000, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("15 min", buf);

  music_core::format_storage(buf, sizeof(buf), true, 512, 1024,
                             music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("512 / 1024 MB", buf);
  music_core::format_storage(buf, sizeof(buf), true, 8192, 32768,
                             music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("8.0 / 32.0 GB", buf);

  music_core::format_uptime(buf, sizeof(buf), true, 59, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("59 s", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 60, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("1 min", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 3600, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("1 h 0 min", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 90061, music_core::Language::English);
  TEST_ASSERT_EQUAL_STRING("1 d 1 h", buf);

  TEST_ASSERT_EQUAL_STRING("Сплошной",
                           music_core::background_name(music_core::BackgroundStyle::Solid));
  TEST_ASSERT_EQUAL_STRING("Градиент",
                           music_core::background_name(music_core::BackgroundStyle::Gradient));
  TEST_ASSERT_EQUAL_STRING(
      "Solid",
      music_core::background_name(music_core::BackgroundStyle::Solid,
                                  music_core::Language::English));
  TEST_ASSERT_EQUAL_STRING(
      "Gradient",
      music_core::background_name(music_core::BackgroundStyle::Gradient,
                                  music_core::Language::English));

  // Existing Russian defaults are unchanged for callers without a language.
  music_core::format_dim(buf, sizeof(buf), 0);
  TEST_ASSERT_EQUAL_STRING("Выкл", buf);
  music_core::format_dim(buf, sizeof(buf), 60000);
  TEST_ASSERT_EQUAL_STRING("1 мин", buf);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_language_setting);
  RUN_TEST(test_localized_text);
  RUN_TEST(test_localized_formatting);
  return UNITY_END();
}
