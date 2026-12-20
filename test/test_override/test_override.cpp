#include <unity.h>
#include "override.h"

void setUp(void) {}
void tearDown(void) {}

using namespace heat;

void test_no_override_leaves_config() {
  Config c;
  float sp0 = c.room_sp; Mode m0 = c.mode;
  Override ov;
  apply_override(c, ov);
  TEST_ASSERT_EQUAL_FLOAT(sp0, c.room_sp);
  TEST_ASSERT_EQUAL(m0, (int)c.mode);
}

void test_override_mode_only() {
  Config c;
  float sp0 = c.room_sp;
  Override ov;
  ov.active = true; ov.has_mode = true; ov.mode = Mode::MANUAL;
  apply_override(c, ov);
  TEST_ASSERT_EQUAL((int)Mode::MANUAL, (int)c.mode);
  TEST_ASSERT_EQUAL_FLOAT(sp0, c.room_sp);   // уставку не тронули
}

void test_override_room_sp_only() {
  Config c;
  Mode m0 = c.mode;
  Override ov;
  ov.active = true; ov.has_room_sp = true; ov.room_sp = 25.0f;
  apply_override(c, ov);
  TEST_ASSERT_EQUAL_FLOAT(25.0f, c.room_sp);
  TEST_ASSERT_EQUAL(m0, (int)c.mode);        // режим не тронули
}

void test_expiry_logic() {
  Override ov;
  ov.active = true; ov.expires_ms = 10000;
  TEST_ASSERT_FALSE(ov.expired(9999));
  TEST_ASSERT_TRUE(ov.expired(10000));
  Override perm; perm.active = true; perm.expires_ms = 0;
  TEST_ASSERT_FALSE(perm.expired(999999999u));  // бессрочный
}

void test_set_creates_override_with_ttl() {
  Override cur;
  ControlCommand cmd;
  cmd.type = CmdType::SET;
  cmd.ov.has_room_sp = true; cmd.ov.room_sp = 24.0f;
  cmd.ttl_ms = 60000;
  Override o = apply_command(cur, cmd, 1000);
  TEST_ASSERT_TRUE(o.active);
  TEST_ASSERT_TRUE(o.has_room_sp);
  TEST_ASSERT_EQUAL_UINT32(61000, o.expires_ms);
}

void test_set_ttl_zero_is_permanent() {
  Override cur;
  ControlCommand cmd;
  cmd.type = CmdType::SET;
  cmd.ov.has_mode = true; cmd.ov.mode = Mode::OFF;
  cmd.ttl_ms = 0;
  Override o = apply_command(cur, cmd, 1000);
  TEST_ASSERT_TRUE(o.active);
  TEST_ASSERT_EQUAL_UINT32(0, o.expires_ms);
}

void test_set_merges_fields() {
  Override cur;
  ControlCommand c1; c1.type = CmdType::SET;
  c1.ov.has_room_sp = true; c1.ov.room_sp = 23.0f; c1.ttl_ms = 0;
  cur = apply_command(cur, c1, 100);

  ControlCommand c2; c2.type = CmdType::SET;
  c2.ov.has_mode = true; c2.ov.mode = Mode::MANUAL; c2.ttl_ms = 0;
  cur = apply_command(cur, c2, 200);

  TEST_ASSERT_TRUE(cur.active);
  TEST_ASSERT_TRUE(cur.has_room_sp);           // температура сохранилась
  TEST_ASSERT_EQUAL_FLOAT(23.0f, cur.room_sp);
  TEST_ASSERT_TRUE(cur.has_mode);              // режим добавился
  TEST_ASSERT_EQUAL((int)Mode::MANUAL, (int)cur.mode);
}

void test_clear_resets() {
  Override cur; cur.active = true; cur.has_mode = true;
  ControlCommand cmd; cmd.type = CmdType::CLEAR;
  Override o = apply_command(cur, cmd, 100);
  TEST_ASSERT_FALSE(o.active);
}

void test_expired_override_not_merged() {
  Override cur; cur.active = true; cur.expires_ms = 500; cur.has_mode = true;
  ControlCommand cmd; cmd.type = CmdType::SET;
  cmd.ov.has_room_sp = true; cmd.ov.room_sp = 21.0f; cmd.ttl_ms = 0;
  Override o = apply_command(cur, cmd, 1000);  // текущий уже истёк
  TEST_ASSERT_TRUE(o.active);
  TEST_ASSERT_FALSE(o.has_mode);               // истёкший режим не перенесён
  TEST_ASSERT_TRUE(o.has_room_sp);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_no_override_leaves_config);
  RUN_TEST(test_override_mode_only);
  RUN_TEST(test_override_room_sp_only);
  RUN_TEST(test_expiry_logic);
  RUN_TEST(test_set_creates_override_with_ttl);
  RUN_TEST(test_set_ttl_zero_is_permanent);
  RUN_TEST(test_set_merges_fields);
  RUN_TEST(test_clear_resets);
  RUN_TEST(test_expired_override_not_merged);
  return UNITY_END();
}