#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_battery_level_thresholds() {
  using music_core::BatteryLevel;
  TEST_ASSERT_TRUE(music_core::battery_level(-1) == BatteryLevel::Unknown);
  TEST_ASSERT_TRUE(music_core::battery_level(-100) == BatteryLevel::Unknown);

  TEST_ASSERT_TRUE(music_core::battery_level(0) == BatteryLevel::Empty);
  TEST_ASSERT_TRUE(music_core::battery_level(10) == BatteryLevel::Empty);

  TEST_ASSERT_TRUE(music_core::battery_level(11) == BatteryLevel::Low);
  TEST_ASSERT_TRUE(music_core::battery_level(25) == BatteryLevel::Low);

  TEST_ASSERT_TRUE(music_core::battery_level(26) == BatteryLevel::Medium);
  TEST_ASSERT_TRUE(music_core::battery_level(50) == BatteryLevel::Medium);

  TEST_ASSERT_TRUE(music_core::battery_level(51) == BatteryLevel::High);
  TEST_ASSERT_TRUE(music_core::battery_level(89) == BatteryLevel::High);

  TEST_ASSERT_TRUE(music_core::battery_level(90) == BatteryLevel::Full);
  TEST_ASSERT_TRUE(music_core::battery_level(100) == BatteryLevel::Full);
  TEST_ASSERT_TRUE(music_core::battery_level(150) == BatteryLevel::Full);
}

void test_format_battery() {
  char out[8];
  music_core::format_battery(out, sizeof(out), 0);
  TEST_ASSERT_EQUAL_STRING("0%", out);
  music_core::format_battery(out, sizeof(out), 87);
  TEST_ASSERT_EQUAL_STRING("87%", out);
  music_core::format_battery(out, sizeof(out), 100);
  TEST_ASSERT_EQUAL_STRING("100%", out);
  music_core::format_battery(out, sizeof(out), 150);
  TEST_ASSERT_EQUAL_STRING("100%", out);
  music_core::format_battery(out, sizeof(out), -1);
  TEST_ASSERT_EQUAL_STRING("--", out);

  // Never overflows a small buffer.
  char tiny[3];
  music_core::format_battery(tiny, sizeof(tiny), 87);
  TEST_ASSERT_EQUAL_STRING("87", tiny);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_battery_level_thresholds);
  RUN_TEST(test_format_battery);
  return UNITY_END();
}
