#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_screen_dims_and_never_sleeps() {
  music_core::ScreenTimer t(30000);
  t.activity(1000);
  TEST_ASSERT_TRUE(t.update(30999) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(31000) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(121000) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(10000000) == music_core::ScreenLevel::Dimmed);

  // Press while dimmed only wakes the screen and is consumed.
  TEST_ASSERT_TRUE(t.press(10000000));
  TEST_ASSERT_TRUE(t.update(10000000) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_FALSE(t.press(10000100));
  TEST_ASSERT_TRUE(t.update(10030099) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(10030100) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(10030100 + 120000) == music_core::ScreenLevel::Dimmed);
}

void test_screen_no_sleep_wraparound() {
  music_core::ScreenTimer t(30000);
  const uint32_t start = 0xFFFFF000u;
  t.activity(start);
  TEST_ASSERT_TRUE(t.update(start + 29999u) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(start + 30000u) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(start + 120000u) == music_core::ScreenLevel::Dimmed);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_screen_dims_and_never_sleeps);
  RUN_TEST(test_screen_no_sleep_wraparound);
  return UNITY_END();
}
