#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_settings_defaults_and_restore() {
  music_core::Settings s;
  s.configure(200, 30000);
  TEST_ASSERT_EQUAL_INT(200, s.brightness);
  TEST_ASSERT_EQUAL_UINT32(30000, s.dimMs);
  TEST_ASSERT_EQUAL_UINT8(0, s.row);

  // Invalid persisted values are ignored, leaving the defaults intact.
  s.restore(10, 12345);
  TEST_ASSERT_EQUAL_INT(200, s.brightness);
  TEST_ASSERT_EQUAL_UINT32(30000, s.dimMs);
  s.restore(300, 777);
  TEST_ASSERT_EQUAL_INT(200, s.brightness);
  TEST_ASSERT_EQUAL_UINT32(30000, s.dimMs);

  // Valid stored values (including "auto-dim off") are applied.
  s.restore(120, 0);
  TEST_ASSERT_EQUAL_INT(120, s.brightness);
  TEST_ASSERT_EQUAL_UINT32(0, s.dimMs);

  // Invalid constructor defaults fall back to canonical values.
  s.configure(5, 777);
  TEST_ASSERT_EQUAL_INT(200, s.brightness);
  TEST_ASSERT_EQUAL_UINT32(30000, s.dimMs);
  TEST_ASSERT_FALSE(music_core::validBrightness(39));
  TEST_ASSERT_TRUE(music_core::validBrightness(40));
  TEST_ASSERT_TRUE(music_core::validBrightness(255));
  TEST_ASSERT_FALSE(music_core::validBrightness(256));
  TEST_ASSERT_TRUE(music_core::validDimMs(0));
  TEST_ASSERT_TRUE(music_core::validDimMs(120000));
  TEST_ASSERT_FALSE(music_core::validDimMs(45000));
}

void test_settings_navigation_and_changes() {
  music_core::Settings s;
  s.configure(200, 30000);

  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(1, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(2, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(3, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(4, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(5, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(0, s.row);

  // Brightness cycles through presets and wraps around.
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_INT(255, s.brightness);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_INT(40, s.brightness);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_INT(80, s.brightness);

  // A custom base brightness advances to the next preset above it.
  s.configure(123, 30000);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_INT(160, s.brightness);

  // Auto-dim cycles from 30 s to 60 s, 120 s, then off and back to 15 s.
  s.configure(200, 30000);
  s.nextRow();
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(60000, s.dimMs);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(120000, s.dimMs);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(0, s.dimMs);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(15000, s.dimMs);
}

void test_format_dim() {
  char buf[16];
  music_core::format_dim(buf, sizeof(buf), 0);
  TEST_ASSERT_EQUAL_STRING("Выкл", buf);
  music_core::format_dim(buf, sizeof(buf), 15000);
  TEST_ASSERT_EQUAL_STRING("15 с", buf);
  music_core::format_dim(buf, sizeof(buf), 30000);
  TEST_ASSERT_EQUAL_STRING("30 с", buf);
  music_core::format_dim(buf, sizeof(buf), 60000);
  TEST_ASSERT_EQUAL_STRING("1 мин", buf);
  music_core::format_dim(buf, sizeof(buf), 120000);
  TEST_ASSERT_EQUAL_STRING("2 мин", buf);
  music_core::format_dim(buf, sizeof(buf), 90000);
  TEST_ASSERT_EQUAL_STRING("90 с", buf);
}

void test_screen_timer_runtime_timeout() {
  music_core::ScreenTimer t(30000);
  t.activity(1000);

  // Disabling auto-dim keeps the screen awake indefinitely.
  t.setDimMs(0, 2000);
  TEST_ASSERT_TRUE(t.update(2000) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(10000000) == music_core::ScreenLevel::Awake);

  // A new timeout applies from the moment it is set.
  t.setDimMs(5000, 3000);
  TEST_ASSERT_TRUE(t.update(7999) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(8000) == music_core::ScreenLevel::Dimmed);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_settings_defaults_and_restore);
  RUN_TEST(test_settings_navigation_and_changes);
  RUN_TEST(test_format_dim);
  RUN_TEST(test_screen_timer_runtime_timeout);
  return UNITY_END();
}
