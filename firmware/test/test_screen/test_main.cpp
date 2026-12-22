#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_screen_timer_levels() {
  music_core::ScreenTimer t(30000, 120000);
  t.activity(1000);
  TEST_ASSERT_TRUE(t.update(30999) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(31000) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(120999) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(121000) == music_core::ScreenLevel::Off);
}

void test_screen_timer_activity_resets() {
  music_core::ScreenTimer t(30000, 120000);
  t.activity(1000);
  TEST_ASSERT_TRUE(t.update(131000) == music_core::ScreenLevel::Off);

  // A track change resets the timer and wakes the screen.
  t.activity(131500);
  TEST_ASSERT_TRUE(t.update(131500) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(161499) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(161500) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(251500) == music_core::ScreenLevel::Off);
}

void test_screen_timer_press_wakes_and_is_consumed() {
  music_core::ScreenTimer t(30000, 120000);
  t.activity(0);
  TEST_ASSERT_TRUE(t.update(30000) == music_core::ScreenLevel::Dimmed);

  // First press while dimmed only wakes the screen.
  TEST_ASSERT_TRUE(t.press(30000));
  TEST_ASSERT_TRUE(t.update(30000) == music_core::ScreenLevel::Awake);

  // Next press while awake acts normally and resets the timer.
  TEST_ASSERT_FALSE(t.press(30100));
  TEST_ASSERT_TRUE(t.update(30299) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(60100) == music_core::ScreenLevel::Dimmed);

  TEST_ASSERT_TRUE(t.press(60100));
  TEST_ASSERT_TRUE(t.update(60100) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_FALSE(t.press(60150));

  // After the screen turns off, a press still only wakes it.
  TEST_ASSERT_TRUE(t.update(180150) == music_core::ScreenLevel::Off);
  TEST_ASSERT_TRUE(t.press(180150));
  TEST_ASSERT_TRUE(t.update(180150) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_FALSE(t.press(180300));
}

void test_screen_timer_wraparound() {
  music_core::ScreenTimer t(30000, 120000);
  const uint32_t start = 0xFFFFF000u;
  t.activity(start);
  TEST_ASSERT_TRUE(t.update(start + 29999u) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(start + 30000u) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(start + 120000u) == music_core::ScreenLevel::Off);
  TEST_ASSERT_TRUE(t.press(start + 120000u));
  TEST_ASSERT_TRUE(t.update(start + 120000u) == music_core::ScreenLevel::Awake);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_screen_timer_levels);
  RUN_TEST(test_screen_timer_activity_resets);
  RUN_TEST(test_screen_timer_press_wakes_and_is_consumed);
  RUN_TEST(test_screen_timer_wraparound);
  return UNITY_END();
}
