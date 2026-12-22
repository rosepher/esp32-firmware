#include <cmath>
#include <cstring>

#include <unity.h>

#include "music_core.h"

namespace {

int measure_bytes(const char *text, void *ctx) {
  int scale = *static_cast<int *>(ctx);
  return static_cast<int>(strlen(text)) * scale;
}

int measure_codepoints(const char *text, void *ctx) {
  int scale = *static_cast<int *>(ctx);
  int count = 0;
  for (size_t i = 0; text[i]; i++) {
    if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) count++;
  }
  return count * scale;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_copy_helpers() {
  char buf[16];
  music_core::copy_str(buf, 4, "abcdef");
  TEST_ASSERT_EQUAL_STRING("abc", buf);
  music_core::copy_str(buf, sizeof(buf), nullptr);
  TEST_ASSERT_EQUAL_STRING("", buf);

  // Cyrillic "Привет": cutting inside a two-byte character backs off.
  music_core::copy_utf8(buf, 6, "Привет");
  TEST_ASSERT_EQUAL_STRING("Пр", buf);
  music_core::copy_utf8(buf, 7, "Привет");
  TEST_ASSERT_EQUAL_STRING("При", buf);
}

void test_sanitize() {
  char buf[64];
  music_core::sanitize(buf, sizeof(buf), "  Hello\t world \n  Привет  \xC2\xA0\xE2\x80\x8B!");
  TEST_ASSERT_EQUAL_STRING("Hello world Привет !", buf);

  music_core::sanitize(buf, sizeof(buf), "A\x80" "B\xD0" "XC");
  TEST_ASSERT_EQUAL_STRING("ABXC", buf);

  music_core::sanitize(buf, sizeof(buf), "\x01\x02" "A   B   ");
  TEST_ASSERT_EQUAL_STRING("A B", buf);

  music_core::sanitize(buf, sizeof(buf), nullptr);
  TEST_ASSERT_EQUAL_STRING("", buf);

  char small[8];
  music_core::sanitize(small, sizeof(small), "Привет мир");
  TEST_ASSERT_EQUAL_STRING("Пр", small);
}

void test_format_time() {
  char buf[16];
  music_core::format_time(buf, sizeof(buf), 0);
  TEST_ASSERT_EQUAL_STRING("0:00", buf);
  music_core::format_time(buf, sizeof(buf), 59);
  TEST_ASSERT_EQUAL_STRING("0:59", buf);
  music_core::format_time(buf, sizeof(buf), 60);
  TEST_ASSERT_EQUAL_STRING("1:00", buf);
  music_core::format_time(buf, sizeof(buf), 3599);
  TEST_ASSERT_EQUAL_STRING("59:59", buf);
  music_core::format_time(buf, sizeof(buf), 3600);
  TEST_ASSERT_EQUAL_STRING("1:00:00", buf);
  music_core::format_time(buf, sizeof(buf), 3661);
  TEST_ASSERT_EQUAL_STRING("1:01:01", buf);
  music_core::format_time(buf, sizeof(buf), -5);
  TEST_ASSERT_EQUAL_STRING("0:00", buf);
}

void test_progress_and_position() {
  TEST_ASSERT_EQUAL_INT(0, music_core::progress_width(10.0f, 0.0f, 118));
  TEST_ASSERT_EQUAL_INT(0, music_core::progress_width(0.0f, 100.0f, 118));
  TEST_ASSERT_EQUAL_INT(59, music_core::progress_width(50.0f, 100.0f, 118));
  TEST_ASSERT_EQUAL_INT(30, music_core::progress_width(25.0f, 100.0f, 118));
  TEST_ASSERT_EQUAL_INT(4, music_core::progress_width(2.0f, 100.0f, 118));
  TEST_ASSERT_EQUAL_INT(118, music_core::progress_width(100.0f, 100.0f, 118));
  TEST_ASSERT_EQUAL_INT(118, music_core::progress_width(120.0f, 100.0f, 118));
  TEST_ASSERT_EQUAL_INT(0, music_core::progress_width(-1.0f, 100.0f, 118));

  TEST_ASSERT_FLOAT_WITHIN(0.001f, 10.0f,
                           music_core::current_position(10.0f, false, 1000, 6500, 30.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 15.5f,
                           music_core::current_position(10.0f, true, 1000, 6500, 30.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 30.0f,
                           music_core::current_position(25.0f, true, 1000, 11000, 30.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f,
                           music_core::current_position(-5.0f, false, 1000, 2000, 0.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 15.0f,
                           music_core::current_position(10.0f, true, 1000, 6000, 0.0f));
}

void test_layout_title() {
  int scale = 10;
  char line1[music_core::TITLE_CAP];
  char line2[music_core::TITLE_CAP];

  bool scroll = music_core::layout_title("Hello", 118, measure_bytes, &scale, line1, line2);
  TEST_ASSERT_FALSE(scroll);
  TEST_ASSERT_EQUAL_STRING("Hello", line1);
  TEST_ASSERT_EQUAL_STRING("", line2);

  scroll = music_core::layout_title("Hello wonderful", 118, measure_bytes, &scale, line1, line2);
  TEST_ASSERT_FALSE(scroll);
  TEST_ASSERT_EQUAL_STRING("Hello", line1);
  TEST_ASSERT_EQUAL_STRING("wonderful", line2);

  scroll = music_core::layout_title("12345 67890", 50, measure_bytes, &scale, line1, line2);
  TEST_ASSERT_FALSE(scroll);
  TEST_ASSERT_EQUAL_STRING("12345", line1);
  TEST_ASSERT_EQUAL_STRING("67890", line2);

  scroll = music_core::layout_title("Hello supercalifragilistic", 118, measure_bytes, &scale,
                                    line1, line2);
  TEST_ASSERT_TRUE(scroll);
  TEST_ASSERT_EQUAL_STRING("", line1);
  TEST_ASSERT_EQUAL_STRING("", line2);

  scroll = music_core::layout_title("Supercalifragilistic", 118, measure_bytes, &scale, line1, line2);
  TEST_ASSERT_TRUE(scroll);

  scroll = music_core::layout_title("Привет мир", 70, measure_codepoints, &scale, line1, line2);
  TEST_ASSERT_FALSE(scroll);
  TEST_ASSERT_EQUAL_STRING("Привет", line1);
  TEST_ASSERT_EQUAL_STRING("мир", line2);
}

void test_step_marquee() {
  music_core::Marquee m;
  TEST_ASSERT_FALSE(music_core::step_marquee(m, 200, 118, 1399, 26.0f, 1400));
  TEST_ASSERT_EQUAL_UINT8(0, m.phase);
  TEST_ASSERT_FALSE(music_core::step_marquee(m, 200, 118, 1, 26.0f, 1400));
  TEST_ASSERT_EQUAL_UINT8(1, m.phase);

  TEST_ASSERT_TRUE(music_core::step_marquee(m, 200, 118, 1000, 26.0f, 1400));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 26.0f, m.offset);

  // Sub-pixel motion in the same rounded offset does not request a redraw.
  TEST_ASSERT_FALSE(music_core::step_marquee(m, 200, 118, 10, 26.0f, 1400));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 26.26f, m.offset);

  TEST_ASSERT_TRUE(music_core::step_marquee(m, 200, 118, 2200, 26.0f, 1400));
  TEST_ASSERT_EQUAL_UINT8(2, m.phase);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 82.0f, m.offset);

  TEST_ASSERT_FALSE(music_core::step_marquee(m, 200, 118, 1399, 26.0f, 1400));
  TEST_ASSERT_EQUAL_UINT8(2, m.phase);
  TEST_ASSERT_TRUE(music_core::step_marquee(m, 200, 118, 1, 26.0f, 1400));
  TEST_ASSERT_EQUAL_UINT8(0, m.phase);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, m.offset);
}

void test_hold_button() {
  music_core::HoldButton btn;
  btn.press(1000);
  TEST_ASSERT_EQUAL(music_core::ButtonAction::None,
                    btn.update(true, 1549, 550));
  TEST_ASSERT_EQUAL(music_core::ButtonAction::Prev,
                    btn.update(true, 1550, 550));
  TEST_ASSERT_EQUAL(music_core::ButtonAction::None,
                    btn.update(true, 1600, 550));
  TEST_ASSERT_EQUAL(music_core::ButtonAction::None,
                    btn.release());

  btn.press(2000);
  TEST_ASSERT_EQUAL(music_core::ButtonAction::None,
                    btn.update(true, 2100, 550));
  TEST_ASSERT_EQUAL(music_core::ButtonAction::PlayPause,
                    btn.release());

  // millis() == 0 is treated as "not pressed", matching the old code.
  btn.press(0);
  TEST_ASSERT_EQUAL(music_core::ButtonAction::None,
                    btn.update(true, 1000, 550));
  TEST_ASSERT_EQUAL(music_core::ButtonAction::None,
                    btn.release());
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_copy_helpers);
  RUN_TEST(test_sanitize);
  RUN_TEST(test_format_time);
  RUN_TEST(test_progress_and_position);
  RUN_TEST(test_layout_title);
  RUN_TEST(test_step_marquee);
  RUN_TEST(test_hold_button);
  return UNITY_END();
}
