#include <cstring>

#include <unity.h>

#include "music_core.h"

namespace {

void feed_text(music_core::ArtFetcher &f, const char *text, uint32_t now) {
  f.feed(reinterpret_cast<const uint8_t *>(text), strlen(text), now);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_fetch_success_and_cache() {
  uint8_t buf[8] = {0};
  music_core::ArtFetcher f(buf, sizeof(buf), 5000);

  TEST_ASSERT_FALSE(f.has_buffer("abc"));
  TEST_ASSERT_TRUE(f.request("abc", 1000));
  TEST_ASSERT_TRUE(f.active());
  TEST_ASSERT_FALSE(f.request("abc", 1000));

  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Le", 1100);
  TEST_ASSERT_TRUE(f.active());
  feed_text(f, "ngth: 8\r\n\r\n1234", 1200);
  TEST_ASSERT_TRUE(f.active());
  TEST_ASSERT_EQUAL_UINT32(4, f.received());
  TEST_ASSERT_FALSE(f.request("abc", 1200));

  feed_text(f, "5678", 1300);
  TEST_ASSERT_FALSE(f.active());
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Ready);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::None);
  TEST_ASSERT_EQUAL_UINT8_ARRAY("12345678", buf, 8);
  TEST_ASSERT_TRUE(f.has_buffer("abc"));
  TEST_ASSERT_FALSE(f.request("abc", 1400));

  // A new cover invalidates the old buffer and starts a new fetch.
  TEST_ASSERT_TRUE(f.request("def", 1500));
  TEST_ASSERT_FALSE(f.has_buffer("abc"));
  TEST_ASSERT_TRUE(f.active());
}

void test_fetch_errors_and_no_retry_same_hash() {
  uint8_t buf[8] = {0};
  music_core::ArtFetcher f(buf, sizeof(buf), 5000);

  TEST_ASSERT_TRUE(f.request("a", 1000));
  feed_text(f, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", 1100);
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Failed);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::Http);
  TEST_ASSERT_FALSE(f.request("a", 1200));
  TEST_ASSERT_TRUE(f.request("b", 1300));

  // Wrong Content-Length is rejected.
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 7\r\n\r\n", 1400);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::BadResponse);
  TEST_ASSERT_FALSE(f.request("b", 1500));

  // Missing terminator / oversized headers are rejected.
  TEST_ASSERT_TRUE(f.request("c", 1600));
  char garbage[600];
  memset(garbage, 'A', sizeof(garbage));
  f.feed(reinterpret_cast<const uint8_t *>(garbage), sizeof(garbage), 1700);
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Failed);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::BadResponse);

  // Garbage status line is rejected.
  TEST_ASSERT_TRUE(f.request("d", 1800));
  feed_text(f, "SMTP ready\r\n\r\n", 1900);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::BadResponse);
}

void test_fetch_timeout_and_retry_reset() {
  uint8_t buf[8] = {0};
  music_core::ArtFetcher f(buf, sizeof(buf), 5000);

  TEST_ASSERT_TRUE(f.request("slow", 1000));
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\n12", 1100);
  f.tick(5999);
  TEST_ASSERT_TRUE(f.active());
  f.tick(6000);
  TEST_ASSERT_FALSE(f.active());
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Failed);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::Timeout);
  TEST_ASSERT_FALSE(f.request("slow", 6100));

  f.reset_retries();
  TEST_ASSERT_TRUE(f.request("slow", 7000));
  TEST_ASSERT_TRUE(f.active());
  TEST_ASSERT_EQUAL_UINT32(0, f.received());
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\nabcdefgh", 7100);
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Ready);
  TEST_ASSERT_EQUAL_UINT8_ARRAY("abcdefgh", buf, 8);
}

void test_fetch_disconnect_and_hash_change() {
  uint8_t buf[8] = {0};
  music_core::ArtFetcher f(buf, sizeof(buf), 5000);

  TEST_ASSERT_TRUE(f.request("a", 1000));
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\n1234", 1100);
  f.on_disconnect(1200);
  TEST_ASSERT_FALSE(f.active());
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Failed);
  TEST_ASSERT_TRUE(f.error() == music_core::ArtError::Disconnected);
  TEST_ASSERT_FALSE(f.request("a", 1300));

  // A different hash is allowed (only the same hash is suppressed).
  TEST_ASSERT_TRUE(f.request("b", 1400));
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\nabcdefgh", 1500);
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Ready);
  TEST_ASSERT_EQUAL_UINT8_ARRAY("abcdefgh", buf, 8);

  // Returning to the earlier failed hash after another hash does retry.
  TEST_ASSERT_TRUE(f.request("a", 1600));

  // Changing hash mid-fetch aborts the old request and resets progress.
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\n12", 1650);
  TEST_ASSERT_TRUE(f.request("c", 1700));
  TEST_ASSERT_TRUE(f.active());
  TEST_ASSERT_EQUAL_STRING("c", f.hash());
  TEST_ASSERT_EQUAL_UINT32(0, f.received());
  feed_text(f, "HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\n12345678", 1750);
  TEST_ASSERT_TRUE(f.phase() == music_core::ArtPhase::Ready);
  TEST_ASSERT_EQUAL_UINT8_ARRAY("12345678", buf, 8);

  // Empty hash aborts an active fetch but keeps a loaded buffer.
  TEST_ASSERT_TRUE(f.request("d", 1800));
  TEST_ASSERT_FALSE(f.request("", 1850));
  TEST_ASSERT_FALSE(f.active());
  TEST_ASSERT_TRUE(f.request("c", 1900));
  TEST_ASSERT_FALSE(f.has_buffer("c"));
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_fetch_success_and_cache);
  RUN_TEST(test_fetch_errors_and_no_retry_same_hash);
  RUN_TEST(test_fetch_timeout_and_retry_reset);
  RUN_TEST(test_fetch_disconnect_and_hash_change);
  return UNITY_END();
}
