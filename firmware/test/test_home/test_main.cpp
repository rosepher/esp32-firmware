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

void test_date_and_weekday() {
  using music_core::CivilDate;
  using music_core::Language;
  using music_core::clock_local_date;
  using music_core::format_date;

  // 2025-12-31 23:59:30 UTC, Wednesday.
  CivilDate d = clock_local_date(1767225570LL, 0, 0);
  TEST_ASSERT_EQUAL_INT32(2025, d.year);
  TEST_ASSERT_EQUAL_UINT8(12, d.month);
  TEST_ASSERT_EQUAL_UINT8(31, d.day);
  TEST_ASSERT_EQUAL_UINT8(2, d.weekday);  // Monday = 0

  char buf[32];
  format_date(buf, sizeof(buf), true, d, Language::Russian);
  TEST_ASSERT_EQUAL_STRING("31 дек, ср", buf);
  format_date(buf, sizeof(buf), true, d, Language::English);
  TEST_ASSERT_EQUAL_STRING("Wed, 31 Dec", buf);

  format_date(buf, sizeof(buf), false, d, Language::Russian);
  TEST_ASSERT_EQUAL_STRING("--", buf);

  // The local date rolls over to Thursday, 1 January 2026.
  d = clock_local_date(1767225570LL, 0, 45000);
  TEST_ASSERT_EQUAL_INT32(2026, d.year);
  TEST_ASSERT_EQUAL_UINT8(1, d.month);
  TEST_ASSERT_EQUAL_UINT8(1, d.day);
  TEST_ASSERT_EQUAL_UINT8(3, d.weekday);
  format_date(buf, sizeof(buf), true, d, Language::Russian);
  TEST_ASSERT_EQUAL_STRING("1 янв, чт", buf);
  format_date(buf, sizeof(buf), true, d, Language::English);
  TEST_ASSERT_EQUAL_STRING("Thu, 1 Jan", buf);

  // Timezone offsets move the local date across midnight in both directions.
  d = clock_local_date(1767220200LL, 10800, 0);  // 22:30 UTC +03:00
  TEST_ASSERT_EQUAL_INT32(2026, d.year);
  TEST_ASSERT_EQUAL_UINT8(1, d.month);
  TEST_ASSERT_EQUAL_UINT8(1, d.day);
  TEST_ASSERT_EQUAL_UINT8(3, d.weekday);
  d = clock_local_date(1767227400LL, -7200, 0);  // 00:30 UTC -02:00
  TEST_ASSERT_EQUAL_INT32(2025, d.year);
  TEST_ASSERT_EQUAL_UINT8(12, d.month);
  TEST_ASSERT_EQUAL_UINT8(31, d.day);
  TEST_ASSERT_EQUAL_UINT8(2, d.weekday);

  // Leap day and the day after it.
  d = clock_local_date(1709208000LL, 0, 0);  // 2024-02-29 12:00 UTC
  TEST_ASSERT_EQUAL_INT32(2024, d.year);
  TEST_ASSERT_EQUAL_UINT8(2, d.month);
  TEST_ASSERT_EQUAL_UINT8(29, d.day);
  TEST_ASSERT_EQUAL_UINT8(3, d.weekday);
  d = clock_local_date(1740787200LL, 0, 0);  // 2025-03-01 00:00 UTC
  TEST_ASSERT_EQUAL_INT32(2025, d.year);
  TEST_ASSERT_EQUAL_UINT8(3, d.month);
  TEST_ASSERT_EQUAL_UINT8(1, d.day);
  TEST_ASSERT_EQUAL_UINT8(5, d.weekday);

  // Before the Unix epoch floor division must keep the previous day.
  d = clock_local_date(-1LL, 0, 0);  // 1969-12-31 23:59:59 UTC, Wednesday
  TEST_ASSERT_EQUAL_INT32(1969, d.year);
  TEST_ASSERT_EQUAL_UINT8(12, d.month);
  TEST_ASSERT_EQUAL_UINT8(31, d.day);
  TEST_ASSERT_EQUAL_UINT8(2, d.weekday);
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
  RUN_TEST(test_date_and_weekday);
  RUN_TEST(test_home_text_table);
  RUN_TEST(test_auto_return_to_home);
  return UNITY_END();
}
