#include <stdint.h>

#include <unity.h>

#include "music_core.h"

namespace {

void put_pixel(uint8_t *frame, size_t index, uint16_t rgb565) {
  frame[index * 2] = static_cast<uint8_t>(rgb565 & 0xFF);
  frame[index * 2 + 1] = static_cast<uint8_t>(rgb565 >> 8);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_gradient_from_solid_cover() {
  uint8_t frame[4 * 2];
  for (size_t i = 0; i < 4; i++) put_pixel(frame, i, 0xF800);  // pure red

  auto g = music_core::cover_gradient(frame, 4, 0x05070A);
  TEST_ASSERT_EQUAL_HEX32(0x400000, g.top);
  TEST_ASSERT_EQUAL_HEX32(0x160000, g.bottom);
}

void test_gradient_uses_most_popular_color() {
  uint8_t frame[4 * 2];
  put_pixel(frame, 0, 0xFFFF);  // white minority
  put_pixel(frame, 1, 0x001F);  // blue majority
  put_pixel(frame, 2, 0x001F);
  put_pixel(frame, 3, 0x001F);

  auto g = music_core::cover_gradient(frame, 4, 0x05070A);
  TEST_ASSERT_EQUAL_HEX32(0x000040, g.top);
  TEST_ASSERT_EQUAL_HEX32(0x000016, g.bottom);
}

void test_gradient_averages_pixels_in_winning_bin() {
  uint8_t frame[2 * 2];
  put_pixel(frame, 0, 0x4204);  // expands to (66, 65, 33)
  put_pixel(frame, 1, 0x4A25);  // expands to (74, 69, 41)

  auto g = music_core::cover_gradient(frame, 2, 0x05070A);
  // Average is (70, 67, 37); top = 32%, bottom = 11%.
  TEST_ASSERT_EQUAL_HEX32(0x16150B, g.top);
  TEST_ASSERT_EQUAL_HEX32(0x070704, g.bottom);
}

void test_gradient_clamps_bright_colors_and_falls_back() {
  uint8_t frame[2 * 2];
  put_pixel(frame, 0, 0xFFFF);
  put_pixel(frame, 1, 0xFFFF);
  auto bright = music_core::cover_gradient(frame, 2, 0x05070A);
  TEST_ASSERT_EQUAL_HEX32(0x404040, bright.top);
  TEST_ASSERT_EQUAL_HEX32(0x161616, bright.bottom);

  auto empty = music_core::cover_gradient(nullptr, 0, 0x05070A);
  TEST_ASSERT_EQUAL_HEX32(0x05070A, empty.top);
  TEST_ASSERT_EQUAL_HEX32(0x05070A, empty.bottom);

  auto zero = music_core::cover_gradient(frame, 0, 0x112233);
  TEST_ASSERT_EQUAL_HEX32(0x112233, zero.top);
  TEST_ASSERT_EQUAL_HEX32(0x112233, zero.bottom);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_gradient_from_solid_cover);
  RUN_TEST(test_gradient_uses_most_popular_color);
  RUN_TEST(test_gradient_averages_pixels_in_winning_bin);
  RUN_TEST(test_gradient_clamps_bright_colors_and_falls_back);
  return UNITY_END();
}
