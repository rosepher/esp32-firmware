#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_format_percent() {
  char buf[16];
  music_core::format_percent(buf, sizeof(buf), false, 0.0f);
  TEST_ASSERT_EQUAL_STRING("--", buf);

  music_core::format_percent(buf, sizeof(buf), true, 33.3f);
  TEST_ASSERT_EQUAL_STRING("33%", buf);
  music_core::format_percent(buf, sizeof(buf), true, 100.0f);
  TEST_ASSERT_EQUAL_STRING("100%", buf);
  music_core::format_percent(buf, sizeof(buf), true, 150.0f);
  TEST_ASSERT_EQUAL_STRING("100%", buf);
  music_core::format_percent(buf, sizeof(buf), true, -5.0f);
  TEST_ASSERT_EQUAL_STRING("0%", buf);
}

void test_format_temp() {
  char buf[16];
  music_core::format_temp(buf, sizeof(buf), false, 0.0f);
  TEST_ASSERT_EQUAL_STRING("--", buf);

  music_core::format_temp(buf, sizeof(buf), true, 48.54f);
  TEST_ASSERT_EQUAL_STRING("48.5 °C", buf);
  music_core::format_temp(buf, sizeof(buf), true, 0.0f);
  TEST_ASSERT_EQUAL_STRING("0.0 °C", buf);
}

void test_format_storage() {
  char buf[32];
  music_core::format_storage(buf, sizeof(buf), false, 0, 0);
  TEST_ASSERT_EQUAL_STRING("--", buf);
  music_core::format_storage(buf, sizeof(buf), true, 0, 0);
  TEST_ASSERT_EQUAL_STRING("--", buf);

  music_core::format_storage(buf, sizeof(buf), true, 512, 1024);
  TEST_ASSERT_EQUAL_STRING("512 / 1024 МБ", buf);
  music_core::format_storage(buf, sizeof(buf), true, 8192, 32768);
  TEST_ASSERT_EQUAL_STRING("8.0 / 32.0 ГБ", buf);
  // Used is clamped to total so the line never looks nonsensical.
  music_core::format_storage(buf, sizeof(buf), true, 9000, 8192);
  TEST_ASSERT_EQUAL_STRING("8.0 / 8.0 ГБ", buf);
}

void test_format_uptime() {
  char buf[24];
  music_core::format_uptime(buf, sizeof(buf), false, 0);
  TEST_ASSERT_EQUAL_STRING("--", buf);

  music_core::format_uptime(buf, sizeof(buf), true, 0);
  TEST_ASSERT_EQUAL_STRING("0 с", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 59);
  TEST_ASSERT_EQUAL_STRING("59 с", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 60);
  TEST_ASSERT_EQUAL_STRING("1 мин", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 3600);
  TEST_ASSERT_EQUAL_STRING("1 ч 0 мин", buf);
  music_core::format_uptime(buf, sizeof(buf), true, 90061);
  TEST_ASSERT_EQUAL_STRING("1 д 1 ч", buf);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_format_percent);
  RUN_TEST(test_format_temp);
  RUN_TEST(test_format_storage);
  RUN_TEST(test_format_uptime);
  return UNITY_END();
}
