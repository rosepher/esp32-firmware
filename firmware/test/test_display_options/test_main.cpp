#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_display_options_defaults_restore_and_navigation() {
  music_core::DisplayOptions d;
  d.configure();
  TEST_ASSERT_EQUAL_UINT8(5, music_core::DisplayOptions::ROW_COUNT);
  TEST_ASSERT_FALSE(d.flipped);
  TEST_ASSERT_EQUAL_INT(30, d.dimBrightness);
  TEST_ASSERT_EQUAL_UINT32(0, d.returnMs);
  TEST_ASSERT_TRUE(d.showBattery);
  TEST_ASSERT_EQUAL_UINT8(0, d.diskIndex);
  TEST_ASSERT_EQUAL_UINT8(0, d.row);

  TEST_ASSERT_TRUE(music_core::validDimBrightness(10));
  TEST_ASSERT_TRUE(music_core::validDimBrightness(30));
  TEST_ASSERT_TRUE(music_core::validDimBrightness(60));
  TEST_ASSERT_TRUE(music_core::validDimBrightness(100));
  TEST_ASSERT_FALSE(music_core::validDimBrightness(0));
  TEST_ASSERT_FALSE(music_core::validDimBrightness(31));
  TEST_ASSERT_FALSE(music_core::validDimBrightness(255));
  TEST_ASSERT_TRUE(music_core::validReturnMs(0));
  TEST_ASSERT_TRUE(music_core::validReturnMs(15000));
  TEST_ASSERT_TRUE(music_core::validReturnMs(30000));
  TEST_ASSERT_TRUE(music_core::validReturnMs(60000));
  TEST_ASSERT_FALSE(music_core::validReturnMs(1000));

  d.restore(1, 60, 30000, 0, 3);
  TEST_ASSERT_TRUE(d.flipped);
  TEST_ASSERT_EQUAL_INT(60, d.dimBrightness);
  TEST_ASSERT_EQUAL_UINT32(30000, d.returnMs);
  TEST_ASSERT_FALSE(d.showBattery);
  TEST_ASSERT_EQUAL_UINT8(3, d.diskIndex);

  // Invalid persisted values leave the current valid values intact.
  d.restore(2, 55, 7000, -1, -1);
  TEST_ASSERT_TRUE(d.flipped);
  TEST_ASSERT_EQUAL_INT(60, d.dimBrightness);
  TEST_ASSERT_EQUAL_UINT32(30000, d.returnMs);
  TEST_ASSERT_FALSE(d.showBattery);
  TEST_ASSERT_EQUAL_UINT8(3, d.diskIndex);

  for (int i = 0; i < 5; i++) d.nextRow();
  TEST_ASSERT_EQUAL_UINT8(0, d.row);

  d.configure();
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_TRUE(d.flipped);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_FALSE(d.flipped);

  d.nextRow();
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_INT(60, d.dimBrightness);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_INT(100, d.dimBrightness);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_INT(10, d.dimBrightness);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_INT(30, d.dimBrightness);

  d.nextRow();
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(15000, d.returnMs);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(30000, d.returnMs);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(60000, d.returnMs);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(0, d.returnMs);

  d.nextRow();
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_FALSE(d.showBattery);
  TEST_ASSERT_TRUE(d.changeSelected());
  TEST_ASSERT_TRUE(d.showBattery);

  d.nextRow();
  TEST_ASSERT_TRUE(d.changeSelected(3));
  TEST_ASSERT_EQUAL_UINT8(1, d.diskIndex);
  TEST_ASSERT_TRUE(d.changeSelected(3));
  TEST_ASSERT_EQUAL_UINT8(2, d.diskIndex);
  TEST_ASSERT_TRUE(d.changeSelected(3));
  TEST_ASSERT_EQUAL_UINT8(0, d.diskIndex);
  TEST_ASSERT_FALSE(d.changeSelected(1));
  TEST_ASSERT_EQUAL_UINT8(0, d.diskIndex);
  TEST_ASSERT_FALSE(d.changeSelected(0));
  TEST_ASSERT_FALSE(d.changeSelected(1));

  d.restore(0, 30, 0, 1, 7);
  TEST_ASSERT_FALSE(d.clampDisk(0));
  TEST_ASSERT_EQUAL_UINT8(7, d.diskIndex);
  TEST_ASSERT_TRUE(d.clampDisk(3));
  TEST_ASSERT_EQUAL_UINT8(2, d.diskIndex);
  TEST_ASSERT_FALSE(d.clampDisk(3));
  TEST_ASSERT_EQUAL_UINT8(2, d.diskIndex);
}

void test_auto_return() {
  music_core::AutoReturn ar;
  ar.configure(30000, 1000);
  TEST_ASSERT_FALSE(ar.due(30999, true));
  TEST_ASSERT_FALSE(ar.due(31000, false));
  TEST_ASSERT_TRUE(ar.due(31000, true));
  TEST_ASSERT_FALSE(ar.due(40000, true));

  ar.activity(50000);
  TEST_ASSERT_FALSE(ar.due(79999, true));
  TEST_ASSERT_TRUE(ar.due(80000, true));

  ar.configure(0, 90000);
  TEST_ASSERT_FALSE(ar.due(10000000, true));

  // Delay changes apply from the moment they are configured.
  ar.configure(5000, 100000);
  TEST_ASSERT_FALSE(ar.due(104999, true));
  TEST_ASSERT_TRUE(ar.due(105000, true));

  // uint32_t wraparound is handled by unsigned differences.
  const uint32_t start = 0xFFFFF000u;
  ar.configure(30000, start);
  TEST_ASSERT_FALSE(ar.due(start + 29999u, true));
  TEST_ASSERT_TRUE(ar.due(start + 30000u, true));
}

void test_extra_text_and_formatting() {
  using music_core::ExtraTextKey;
  using music_core::Language;
  using music_core::extra_text;

  struct Entry {
    ExtraTextKey key;
    const char *ru;
    const char *en;
  };
  static const Entry ENTRIES[] = {
      {ExtraTextKey::ScreenDisplay, "Экран", "Display"},
      {ExtraTextKey::DisplayRotation, "Поворот", "Rotation"},
      {ExtraTextKey::DisplayDimBrightness, "Яркость затемнения", "Dim brightness"},
      {ExtraTextKey::DisplayAutoReturn, "Автовозврат", "Auto-return"},
      {ExtraTextKey::DisplayBattery, "Батарея", "Battery"},
      {ExtraTextKey::DisplayDisk, "Диск", "Disk"},
      {ExtraTextKey::RotationNormal, "Обычный", "Normal"},
      {ExtraTextKey::RotationFlipped, "Перевёрнутый", "Flipped"},
      {ExtraTextKey::ValueOn, "Вкл", "On"},
      {ExtraTextKey::ValueOff, "Выкл", "Off"},
      {ExtraTextKey::SystemGpu, "GPU", "GPU"},
      {ExtraTextKey::SystemGpuTemp, "Темп. GPU", "GPU temp"},
      {ExtraTextKey::SystemVram, "Видеопамять", "VRAM"},
      {ExtraTextKey::SystemNetDown, "Приём сети", "Download"},
      {ExtraTextKey::SystemNetUp, "Отдача сети", "Upload"},
      {ExtraTextKey::NoProcesses, "Нет процессов", "No processes"},
  };
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(ExtraTextKey::Count),
                           sizeof(ENTRIES) / sizeof(ENTRIES[0]));
  for (const Entry &e : ENTRIES) {
    TEST_ASSERT_EQUAL_STRING(e.ru, extra_text(e.key, Language::Russian));
    TEST_ASSERT_EQUAL_STRING(e.en, extra_text(e.key, Language::English));
  }

  TEST_ASSERT_EQUAL_STRING("Обычный", music_core::rotation_name(false));
  TEST_ASSERT_EQUAL_STRING("Перевёрнутый", music_core::rotation_name(true));
  TEST_ASSERT_EQUAL_STRING("Normal", music_core::rotation_name(false, Language::English));
  TEST_ASSERT_EQUAL_STRING("Flipped", music_core::rotation_name(true, Language::English));
  TEST_ASSERT_EQUAL_STRING("Вкл", music_core::on_off_name(true));
  TEST_ASSERT_EQUAL_STRING("Выкл", music_core::on_off_name(false));
  TEST_ASSERT_EQUAL_STRING("On", music_core::on_off_name(true, Language::English));
  TEST_ASSERT_EQUAL_STRING("Off", music_core::on_off_name(false, Language::English));

  char buf[32];
  music_core::format_rate(buf, sizeof(buf), false, 0.0f);
  TEST_ASSERT_EQUAL_STRING("--", buf);
  music_core::format_rate(buf, sizeof(buf), true, 0.0f);
  TEST_ASSERT_EQUAL_STRING("0 Б/с", buf);
  music_core::format_rate(buf, sizeof(buf), true, 512.0f);
  TEST_ASSERT_EQUAL_STRING("512 Б/с", buf);
  music_core::format_rate(buf, sizeof(buf), true, 1536.0f);
  TEST_ASSERT_EQUAL_STRING("1.5 КБ/с", buf);
  music_core::format_rate(buf, sizeof(buf), true, 2.5f * 1024 * 1024);
  TEST_ASSERT_EQUAL_STRING("2.5 МБ/с", buf);
  music_core::format_rate(buf, sizeof(buf), true, 2048.0f, Language::English);
  TEST_ASSERT_EQUAL_STRING("2.0 KB/s", buf);

  music_core::format_process(buf, sizeof(buf), false, 0.0f, 0);
  TEST_ASSERT_EQUAL_STRING("--", buf);
  music_core::format_process(buf, sizeof(buf), true, 12.4f, 512);
  TEST_ASSERT_EQUAL_STRING("12% · 512 МБ", buf);
  music_core::format_process(buf, sizeof(buf), true, 150.0f, 2048);
  TEST_ASSERT_EQUAL_STRING("100% · 2.0 ГБ", buf);
  music_core::format_process(buf, sizeof(buf), true, -5.0f, 128, Language::English);
  TEST_ASSERT_EQUAL_STRING("0% · 128 MB", buf);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_display_options_defaults_restore_and_navigation);
  RUN_TEST(test_auto_return);
  RUN_TEST(test_extra_text_and_formatting);
  return UNITY_END();
}
