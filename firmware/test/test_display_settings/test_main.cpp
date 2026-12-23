#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_background_and_auto_off_settings() {
  music_core::Settings s;
  s.configure(200, 30000);
  TEST_ASSERT_EQUAL_UINT8(6, music_core::Settings::ROW_COUNT);
  TEST_ASSERT_EQUAL_UINT32(0, s.offMs);
  TEST_ASSERT_TRUE(s.background == music_core::BackgroundStyle::Solid);

  s.restore(120, 60000, 300000, 1);
  TEST_ASSERT_EQUAL_INT(120, s.brightness);
  TEST_ASSERT_EQUAL_UINT32(60000, s.dimMs);
  TEST_ASSERT_EQUAL_UINT32(300000, s.offMs);
  TEST_ASSERT_TRUE(s.background == music_core::BackgroundStyle::Gradient);

  // Invalid persisted off delay/background are ignored.
  s.restore(120, 60000, 12345, 2);
  TEST_ASSERT_EQUAL_UINT32(300000, s.offMs);
  TEST_ASSERT_TRUE(s.background == music_core::BackgroundStyle::Gradient);

  s.configure(200, 30000, 0, 0);
  s.nextRow();
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(2, s.row);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(60000, s.offMs);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(300000, s.offMs);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(900000, s.offMs);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_EQUAL_UINT32(0, s.offMs);

  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(3, s.row);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.background == music_core::BackgroundStyle::Gradient);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.background == music_core::BackgroundStyle::Solid);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(4, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(5, s.row);
  s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(0, s.row);

  TEST_ASSERT_TRUE(music_core::validOffMs(0));
  TEST_ASSERT_TRUE(music_core::validOffMs(60000));
  TEST_ASSERT_TRUE(music_core::validOffMs(900000));
  TEST_ASSERT_FALSE(music_core::validOffMs(45000));
}

void test_screen_timer_auto_off() {
  music_core::ScreenTimer t(30000, 0);
  t.activity(1000);
  t.setTimers(30000, 60000, 1000);
  TEST_ASSERT_TRUE(t.update(30999) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(31000) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(60999) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(61000) == music_core::ScreenLevel::Off);

  // Turning auto-off back off makes the screen stay dimmed instead of off.
  t.setTimers(30000, 0, 61000);
  TEST_ASSERT_TRUE(t.update(61000) == music_core::ScreenLevel::Awake);
  TEST_ASSERT_TRUE(t.update(91000) == music_core::ScreenLevel::Dimmed);
  TEST_ASSERT_TRUE(t.update(10000000) == music_core::ScreenLevel::Dimmed);
}

void test_gradient_pixel_dithers_banding() {
  const uint32_t top = 0x000000;
  const uint32_t bottom = 0x282828;
  constexpr int H = 135;

  // A flat gradient returns the exact solid color.
  TEST_ASSERT_EQUAL_HEX32(0x123456, music_core::gradient_pixel(0x123456, 0x123456, 3, 50, H));

  // A vertical gradient has more than one dithered color across a row when the
  // ideal value falls between two RGB565 levels, breaking up visible bands.
  uint32_t seen[16];
  int count = 0;
  for (int x = 0; x < 8; x++) {
    uint32_t c = music_core::gradient_pixel(top, bottom, x, 67, H);
    bool known = false;
    for (int i = 0; i < count; i++) {
      if (seen[i] == c) known = true;
    }
    if (!known) seen[count++] = c;
  }
  TEST_ASSERT_GREATER_THAN(1, count);

  // Average brightness of a 4x4 dithered block tracks the linear ramp closely.
  uint32_t sum = 0;
  for (int y = 64; y < 68; y++) {
    for (int x = 0; x < 4; x++) {
      uint32_t c = music_core::gradient_pixel(top, bottom, x, y, H);
      sum += ((c >> 16) & 0xFF) + ((c >> 8) & 0xFF) + (c & 0xFF);
    }
  }
  // Ideal average per channel at y ~ 65.5: 40 * 65.5 / 134 ~= 19.6.
  const int avg = static_cast<int>(sum / (16 * 3));
  TEST_ASSERT_INT_WITHIN(4, 20, avg);

  // Out-of-range rows are clamped to the gradient ends.
  uint32_t low = music_core::gradient_pixel(0x400000, 0x100000, 0, -5, H);
  uint32_t high = music_core::gradient_pixel(0x400000, 0x100000, 0, 1000, H);
  TEST_ASSERT_TRUE(low != high);
  TEST_ASSERT_EQUAL_HEX32(low, music_core::gradient_pixel(0x400000, 0x100000, 0, 0, H));
  TEST_ASSERT_EQUAL_HEX32(high, music_core::gradient_pixel(0x400000, 0x100000, 0, H - 1, H));
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_background_and_auto_off_settings);
  RUN_TEST(test_screen_timer_auto_off);
  RUN_TEST(test_gradient_pixel_dithers_banding);
  return UNITY_END();
}
