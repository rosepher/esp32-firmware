#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_menu_opens_navigates_and_selects() {
  music_core::Menu menu;
  TEST_ASSERT_FALSE(menu.is_open());
  TEST_ASSERT_EQUAL_UINT8(0, menu.highlight());

  menu.open(2, 3);
  TEST_ASSERT_TRUE(menu.is_open());
  TEST_ASSERT_EQUAL_UINT8(2, menu.highlight());

  menu.next();
  TEST_ASSERT_EQUAL_UINT8(0, menu.highlight());
  menu.next();
  TEST_ASSERT_EQUAL_UINT8(1, menu.highlight());

  TEST_ASSERT_EQUAL_UINT8(1, menu.select());
  TEST_ASSERT_FALSE(menu.is_open());

  // Navigation does nothing while closed.
  menu.next();
  TEST_ASSERT_EQUAL_UINT8(1, menu.highlight());
}

void test_menu_supports_more_screens() {
  music_core::Menu menu;
  menu.open(0, 4);
  menu.next();
  TEST_ASSERT_EQUAL_UINT8(1, menu.highlight());
  menu.next();
  menu.next();
  TEST_ASSERT_EQUAL_UINT8(3, menu.highlight());
  menu.next();
  TEST_ASSERT_EQUAL_UINT8(0, menu.highlight());

  menu.open(1, 4);
  TEST_ASSERT_EQUAL_UINT8(1, menu.highlight());
  menu.close();
  TEST_ASSERT_FALSE(menu.is_open());

  // Zero screens: stays closed; out-of-range start falls back to the first item.
  menu.open(0, 0);
  TEST_ASSERT_FALSE(menu.is_open());
  menu.open(9, 3);
  TEST_ASSERT_EQUAL_UINT8(0, menu.highlight());
  TEST_ASSERT_FALSE(menu.select());
  TEST_ASSERT_FALSE(menu.is_open());
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_menu_opens_navigates_and_selects);
  RUN_TEST(test_menu_supports_more_screens);
  return UNITY_END();
}
