#include <unity.h>

#include "music_core.h"

void setUp() {}
void tearDown() {}

void test_url_empty_token_adds_nothing() {
  char out[64];
  TEST_ASSERT_TRUE(music_core::build_url_path(out, sizeof(out), "/ws", ""));
  TEST_ASSERT_EQUAL_STRING("/ws", out);
  TEST_ASSERT_TRUE(music_core::build_url_path(out, sizeof(out), "/art/0123456789abcdef", nullptr));
  TEST_ASSERT_EQUAL_STRING("/art/0123456789abcdef", out);
}

void test_url_plain_token() {
  char out[96];
  TEST_ASSERT_TRUE(music_core::build_url_path(out, sizeof(out), "/ws", "secret-token_1"));
  TEST_ASSERT_EQUAL_STRING("/ws?token=secret-token_1", out);
  TEST_ASSERT_TRUE(
      music_core::build_url_path(out, sizeof(out), "/art/0123456789abcdef", "abcXYZ"));
  TEST_ASSERT_EQUAL_STRING("/art/0123456789abcdef?token=abcXYZ", out);
}

void test_url_encodes_special_characters() {
  char out[160];
  TEST_ASSERT_TRUE(
      music_core::build_url_path(out, sizeof(out), "/ws", "a b&c=d?e/f+g%h"));
  TEST_ASSERT_EQUAL_STRING("/ws?token=a%20b%26c%3Dd%3Fe%2Ff%2Bg%25h", out);

  TEST_ASSERT_TRUE(music_core::build_url_path(out, sizeof(out), "/ws", "AZaz09-._~"));
  TEST_ASSERT_EQUAL_STRING("/ws?token=AZaz09-._~", out);

  TEST_ASSERT_TRUE(music_core::build_url_path(out, sizeof(out), "/ws", "\xD1\x82\xD0\xBE\xD0\xBA"));
  TEST_ASSERT_EQUAL_STRING("/ws?token=%D1%82%D0%BE%D0%BA", out);
}

void test_url_buffer_limits() {
  char small[10];
  TEST_ASSERT_FALSE(
      music_core::build_url_path(small, sizeof(small), "/ws", "1234567890"));
  TEST_ASSERT_EQUAL_STRING("", small);

  TEST_ASSERT_FALSE(music_core::build_url_path(small, 3, "/ws", ""));
  TEST_ASSERT_EQUAL_STRING("", small);

  // Exact fit: "/ws?token=x" is 11 bytes including the terminator.
  char exact[12];
  TEST_ASSERT_TRUE(music_core::build_url_path(exact, sizeof(exact), "/ws", "x"));
  TEST_ASSERT_EQUAL_STRING("/ws?token=x", exact);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_url_empty_token_adds_nothing);
  RUN_TEST(test_url_plain_token);
  RUN_TEST(test_url_encodes_special_characters);
  RUN_TEST(test_url_buffer_limits);
  return UNITY_END();
}
