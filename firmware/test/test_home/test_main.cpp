#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_clock_formatting_and_rollover() {
  char buf[8];
  music_core::format_clock(buf, sizeof(buf), false, 0);
  TEST_ASSERT_EQUAL_STRING("--:--", buf);

  music_core::format_clock(buf, sizeof(buf), true, 0);
  TEST_ASSERT_EQUAL_STRING("00:00", buf);
  music_core::format_clock(buf, sizeof(buf), true, 14 * 3600 + 32 * 60 + 59);
  TEST_ASSERT_EQUAL_STRING("14:32", buf);
  music_core::format_clock(buf, sizeof(buf), true, 23 * 3600 + 59 * 60 + 59);
  TEST_ASSERT_EQUAL_STRING("23:59", buf);
  music_core::format_clock(buf, sizeof(buf), true, 86400);
  TEST_ASSERT_EQUAL_STRING("--:--", buf);

  // 2025-12-31 23:59:30 UTC.
  const int64_t epoch = 1767225570;
  uint32_t sec = music_core::clock_local_seconds(epoch, 0, 0);
  TEST_ASSERT_EQUAL_UINT32(23 * 3600 + 59 * 60 + 30, sec);
  // 45 seconds later the local clock crosses midnight.
  sec = music_core::clock_local_seconds(epoch, 0, 45000);
  TEST_ASSERT_EQUAL_UINT32(15, sec);
  music_core::format_clock(buf, sizeof(buf), true, sec);
  TEST_ASSERT_EQUAL_STRING("00:00", buf);

  // Positive and negative local offsets wrap around the day.
  sec = music_core::clock_local_seconds(epoch, 10800, 0);
  TEST_ASSERT_EQUAL_UINT32(2 * 3600 + 59 * 60 + 30, sec);
  sec = music_core::clock_local_seconds(epoch, -3600, 0);
  TEST_ASSERT_EQUAL_UINT32(22 * 3600 + 59 * 60 + 30, sec);
}

void test_home_text_table() {
  using music_core::HomeTextKey;
  using music_core::Language;
  using music_core::home_text;

  struct Entry {
    HomeTextKey key;
    const char *ru;
    const char *en;
  };
  static const Entry ENTRIES[] = {
      {HomeTextKey::Title, "Главная", "Home"},
      {HomeTextKey::Ram, "ОЗУ", "RAM"},
      {HomeTextKey::NetDown, "Приём", "Down"},
      {HomeTextKey::NetUp, "Отдача", "Up"},
  };
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(HomeTextKey::Count),
                           sizeof(ENTRIES) / sizeof(ENTRIES[0]));
  for (const Entry &e : ENTRIES) {
    TEST_ASSERT_EQUAL_STRING(e.ru, home_text(e.key, Language::Russian));
    TEST_ASSERT_EQUAL_STRING(e.en, home_text(e.key, Language::English));
  }
}

void test_auto_return_to_home() {
  music_core::AutoReturn ar;
  ar.configure(30000, 1000);
  TEST_ASSERT_FALSE(music_core::auto_return_to_home(ar, 30999, true, false));
  // Home itself is the target and never triggers a return.
  TEST_ASSERT_FALSE(music_core::auto_return_to_home(ar, 31000, true, true));
  TEST_ASSERT_FALSE(music_core::auto_return_to_home(ar, 31000, false, false));
  TEST_ASSERT_TRUE(music_core::auto_return_to_home(ar, 31000, true, false));
  TEST_ASSERT_FALSE(music_core::auto_return_to_home(ar, 40000, true, false));

  ar.activity(50000);
  TEST_ASSERT_FALSE(music_core::auto_return_to_home(ar, 79999, true, false));
  TEST_ASSERT_TRUE(music_core::auto_return_to_home(ar, 80000, true, false));
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_clock_formatting_and_rollover);
  RUN_TEST(test_home_text_table);
  RUN_TEST(test_auto_return_to_home);
  return UNITY_END();
}
