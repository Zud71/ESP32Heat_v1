#include <unity.h>
#include "ota_guard.h"
#include "crypto_util.h"
#include <string.h>
#include <stdlib.h>

void setUp(void) {}
void tearDown(void) {}

using namespace ota;

// ---------------- boot guard ----------------
void test_normal_boot_when_not_pending() {
  BootState s;
  BootResult r = boot_evaluate(s);
  TEST_ASSERT_EQUAL((int)BootAction::NORMAL, (int)r.action);
  TEST_ASSERT_EQUAL_UINT32(0, r.next.attempts);
}

void test_pending_increments_attempts() {
  BootState s = pending_start(3);
  BootResult r = boot_evaluate(s);
  TEST_ASSERT_EQUAL((int)BootAction::CONTINUE_PENDING, (int)r.action);
  TEST_ASSERT_EQUAL_UINT32(1, r.next.attempts);
  TEST_ASSERT_EQUAL_UINT32(1, r.next.pending);
}

void test_rollback_after_max_attempts() {
  BootState s = pending_start(3);
  BootAction last = BootAction::NORMAL;
  for (int i = 0; i < 4; i++) {
    BootResult r = boot_evaluate(s);
    last = r.action;
    s = r.next;
    if (last == BootAction::ROLLBACK) break;
  }
  TEST_ASSERT_EQUAL((int)BootAction::ROLLBACK, (int)last);
  TEST_ASSERT_EQUAL_UINT32(0, s.pending);
  TEST_ASSERT_EQUAL_UINT32(0, s.attempts);
}

void test_three_boots_then_rollback() {
  BootState s = pending_start(3);
  TEST_ASSERT_EQUAL((int)BootAction::CONTINUE_PENDING, (int)boot_evaluate(s).action); s = boot_evaluate(s).next;
  TEST_ASSERT_EQUAL((int)BootAction::CONTINUE_PENDING, (int)boot_evaluate(s).action); s = boot_evaluate(s).next;
  TEST_ASSERT_EQUAL((int)BootAction::CONTINUE_PENDING, (int)boot_evaluate(s).action); s = boot_evaluate(s).next;
  TEST_ASSERT_EQUAL((int)BootAction::ROLLBACK,          (int)boot_evaluate(s).action);
}

void test_confirm_clears_pending() {
  BootState s = pending_start(3);
  s = boot_evaluate(s).next;
  BootState c = confirmed_state();
  BootResult r = boot_evaluate(c);
  TEST_ASSERT_EQUAL((int)BootAction::NORMAL, (int)r.action);
  TEST_ASSERT_EQUAL_UINT32(0, r.next.pending);
}

void test_corrupt_state_falls_back_to_normal() {
  BootState s; s.magic = 0xDEADBEEF; s.pending = 1; s.attempts = 99;
  BootResult r = boot_evaluate(s);
  TEST_ASSERT_EQUAL((int)BootAction::NORMAL, (int)r.action);
  TEST_ASSERT_EQUAL_UINT32(BOOT_MAGIC, r.next.magic);
  TEST_ASSERT_EQUAL_UINT32(0, r.next.pending);
}

// ---------------- health gate ----------------
void test_health_confirms_after_ticks() {
  HealthGate g; g.begin(0, 60000, 10);
  for (int i = 0; i < 9; i++) g.tick(i * 1000, true);
  TEST_ASSERT_FALSE(g.confirmed());
  g.tick(9000, true);
  TEST_ASSERT_TRUE(g.confirmed());
}

void test_health_resets_on_bad_config() {
  HealthGate g; g.begin(0, 60000, 10);
  for (int i = 0; i < 5; i++) g.tick(i * 1000, true);
  g.tick(5000, false);
  TEST_ASSERT_EQUAL_UINT32(0, g.ticks());
  TEST_ASSERT_FALSE(g.confirmed());
}

void test_health_window_expiry() {
  HealthGate g; g.begin(1000, 60000, 10);
  TEST_ASSERT_FALSE(g.window_expired(60000));
  TEST_ASSERT_TRUE(g.window_expired(61000));
  for (int i = 0; i < 10; i++) g.tick(2000 + i * 100, true);
  TEST_ASSERT_FALSE(g.window_expired(999999));   // подтверждён — окно не важно
}

// ---------------- политика ----------------
static Policy good_policy() {
  Policy p;
  p.maint_mode = true; p.gas_on = false; p.faults = 0;
  p.image_size = 1000000; p.max_size = 4000000; p.sig_present = true;
  return p;
}

void test_policy_allows_good() {
  const char* why = nullptr;
  TEST_ASSERT_TRUE(policy_allows(good_policy(), &why));
  TEST_ASSERT_NULL(why);
}

void test_policy_rejects_each_condition() {
  const char* why = nullptr;
  Policy p;
  p = good_policy(); p.maint_mode = false;
  TEST_ASSERT_FALSE(policy_allows(p, &why)); TEST_ASSERT_EQUAL_STRING("E_NOT_MAINT", why);
  p = good_policy(); p.gas_on = true;
  TEST_ASSERT_FALSE(policy_allows(p, &why)); TEST_ASSERT_EQUAL_STRING("E_HEAT_ACTIVE", why);
  p = good_policy(); p.faults = 1;
  TEST_ASSERT_FALSE(policy_allows(p, &why)); TEST_ASSERT_EQUAL_STRING("E_FAULT_ACTIVE", why);
  p = good_policy(); p.image_size = 0;
  TEST_ASSERT_FALSE(policy_allows(p, &why)); TEST_ASSERT_EQUAL_STRING("E_SIZE", why);
  p = good_policy(); p.image_size = 5000000;
  TEST_ASSERT_FALSE(policy_allows(p, &why)); TEST_ASSERT_EQUAL_STRING("E_TOO_BIG", why);
  p = good_policy(); p.sig_present = false;
  TEST_ASSERT_FALSE(policy_allows(p, &why)); TEST_ASSERT_EQUAL_STRING("E_NO_SIG", why);
}

// ---------------- сессия и потоковый хеш ----------------
void test_streaming_matches_oneshot() {
  const size_t N = 10000;
  uint8_t* buf = (uint8_t*)malloc(N);
  for (size_t i = 0; i < N; i++) buf[i] = (uint8_t)(i * 7 + 3);

  uint8_t one[32];
  cryptoutil::sha256(buf, N, one);

  cryptoutil::Sha256 s;
  size_t off = 0;
  const size_t chunk = 337;          // намеренно не кратна 64
  while (off < N) {
    size_t n = (N - off) < chunk ? (N - off) : chunk;
    s.update(buf + off, n);
    off += n;
  }
  uint8_t streamed[32];
  s.finish(streamed);
  free(buf);
  TEST_ASSERT_TRUE(cryptoutil::ct_equal(one, streamed, 32));
}

void test_session_correct_digest() {
  const size_t N = 4096;
  uint8_t* buf = (uint8_t*)malloc(N);
  for (size_t i = 0; i < N; i++) buf[i] = (uint8_t)(i & 0xFF);
  uint8_t want[32];
  cryptoutil::sha256(buf, N, want);

  Session s; s.begin((uint32_t)N);
  size_t off = 0;
  while (off < N) {
    size_t n = (N - off) < 512 ? (N - off) : 512;
    TEST_ASSERT_TRUE(s.feed(buf + off, n));
    off += n;
  }
  TEST_ASSERT_EQUAL((int)SessionState::VERIFYING, (int)s.state());
  TEST_ASSERT_TRUE(s.finish(want));
  TEST_ASSERT_EQUAL((int)SessionState::VERIFIED, (int)s.state());
  free(buf);
}

void test_session_wrong_digest() {
  uint8_t buf[64] = {0};
  uint8_t bad[32]; memset(bad, 0xAA, 32);
  Session s; s.begin(sizeof(buf));
  TEST_ASSERT_TRUE(s.feed(buf, sizeof(buf)));
  TEST_ASSERT_FALSE(s.finish(bad));
  TEST_ASSERT_EQUAL((int)SessionState::FAILED, (int)s.state());
}

void test_session_overflow_rejected() {
  uint8_t buf[16] = {0};
  Session s; s.begin(8);
  TEST_ASSERT_FALSE(s.feed(buf, 16));
  TEST_ASSERT_EQUAL((int)SessionState::FAILED, (int)s.state());
}

void test_session_finish_before_complete() {
  uint8_t buf[8] = {0};
  uint8_t want[32] = {0};
  Session s; s.begin(16);
  s.feed(buf, 8);
  TEST_ASSERT_EQUAL((int)SessionState::UPLOADING, (int)s.state());
  TEST_ASSERT_FALSE(s.finish(want));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_normal_boot_when_not_pending);
  RUN_TEST(test_pending_increments_attempts);
  RUN_TEST(test_rollback_after_max_attempts);
  RUN_TEST(test_three_boots_then_rollback);
  RUN_TEST(test_confirm_clears_pending);
  RUN_TEST(test_corrupt_state_falls_back_to_normal);
  RUN_TEST(test_health_confirms_after_ticks);
  RUN_TEST(test_health_resets_on_bad_config);
  RUN_TEST(test_health_window_expiry);
  RUN_TEST(test_policy_allows_good);
  RUN_TEST(test_policy_rejects_each_condition);
  RUN_TEST(test_streaming_matches_oneshot);
  RUN_TEST(test_session_correct_digest);
  RUN_TEST(test_session_wrong_digest);
  RUN_TEST(test_session_overflow_rejected);
  RUN_TEST(test_session_finish_before_complete);
  return UNITY_END();
}