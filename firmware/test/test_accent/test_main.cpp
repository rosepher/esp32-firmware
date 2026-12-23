#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_accent_themes() {
  using music_core::AccentTheme;
  using music_core::Language;

  TEST_ASSERT_TRUE(music_core::validAccentTheme(0));
  TEST_ASSERT_TRUE(music_core::validAccentTheme(4));
  TEST_ASSERT_FALSE(music_core::validAccentTheme(-1));
  TEST_ASSERT_FALSE(music_core::validAccentTheme(5));

  TEST_ASSERT_EQUAL_STRING("Бирюзовый", music_core::accent_name(AccentTheme::Teal));
  TEST_ASSERT_EQUAL_STRING("Бирюзовый",
                           music_core::accent_name(AccentTheme::Teal, Language::Russian));
  TEST_ASSERT_EQUAL_STRING("Синий", music_core::accent_name(AccentTheme::Blue));
  TEST_ASSERT_EQUAL_STRING("Фиолетовый", music_core::accent_name(AccentTheme::Violet));
  TEST_ASSERT_EQUAL_STRING("Янтарный", music_core::accent_name(AccentTheme::Amber));
  TEST_ASSERT_EQUAL_STRING("Розовый", music_core::accent_name(AccentTheme::Rose));
  TEST_ASSERT_EQUAL_STRING("Teal", music_core::accent_name(AccentTheme::Teal, Language::English));
  TEST_ASSERT_EQUAL_STRING("Blue", music_core::accent_name(AccentTheme::Blue, Language::English));
  TEST_ASSERT_EQUAL_STRING("Violet",
                           music_core::accent_name(AccentTheme::Violet, Language::English));
  TEST_ASSERT_EQUAL_STRING("Amber",
                           music_core::accent_name(AccentTheme::Amber, Language::English));
  TEST_ASSERT_EQUAL_STRING("Rose", music_core::accent_name(AccentTheme::Rose, Language::English));

  TEST_ASSERT_EQUAL_HEX32(0x5EEAD4, music_core::accent_color(AccentTheme::Teal));
  TEST_ASSERT_EQUAL_HEX32(0x60A5FA, music_core::accent_color(AccentTheme::Blue));
  TEST_ASSERT_EQUAL_HEX32(0xA78BFA, music_core::accent_color(AccentTheme::Violet));
  TEST_ASSERT_EQUAL_HEX32(0xFBBF24, music_core::accent_color(AccentTheme::Amber));
  TEST_ASSERT_EQUAL_HEX32(0xFB7185, music_core::accent_color(AccentTheme::Rose));
}

void test_settings_accent_row() {
  using music_core::AccentTheme;
  music_core::Settings s;
  s.configure(200, 30000);
  TEST_ASSERT_EQUAL_UINT8(6, music_core::Settings::ROW_COUNT);
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Teal);

  s.configure(200, 30000, 0, 0, 0, 2);
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Violet);
  s.configure(200, 30000, 0, 0, 0, 9);
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Teal);

  s.restore(200, 30000, 0, 0, 0, 3);
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Amber);
  s.restore(200, 30000, 0, 0, 0, -1);
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Amber);

  for (int i = 0; i < 5; i++) s.nextRow();
  TEST_ASSERT_EQUAL_UINT8(5, s.row);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Rose);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Teal);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Blue);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Violet);
  TEST_ASSERT_TRUE(s.changeSelected());
  TEST_ASSERT_TRUE(s.accent == AccentTheme::Amber);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_accent_themes);
  RUN_TEST(test_settings_accent_row);
  return UNITY_END();
}
