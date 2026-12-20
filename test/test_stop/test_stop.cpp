#include <unity.h>
#include "control_core.h"
#include "override.h"

void setUp(void) {}
void tearDown(void) {}

using namespace heat;

static Config base_cfg() {
  Config c;
  c.diag_required = false;
  c.ne_t = 86400;          // отключаем no-effect: в тесте температура не растёт
  return c;
}

static ControlIn warm(uint32_t now) {
  ControlIn in;
  in.now_ms = now;
  in.mains = true;
  in.boiler_valid = true; in.supply_valid = true; in.return_valid = true;
  in.out_valid = true; in.room_valid = true;
  in.t_boiler = 40; in.t_supply = 39.5f; in.t_return = 34;
  in.t_out = -5; in.t_room = 18;
  in.heartbeat_alive = true;
  return in;
}

void test_stop_command_sets_off_permanent() {
  Override ov;
  ControlCommand cmd; cmd.type = CmdType::STOP;
  ov = apply_command(ov, cmd, 1000);
  TEST_ASSERT_TRUE(ov.active);
  TEST_ASSERT_TRUE(ov.has_mode);
  TEST_ASSERT_EQUAL((int)Mode::OFF, (int)ov.mode);
  TEST_ASSERT_EQUAL_UINT32(0, ov.expires_ms);   // бессрочно
}

void test_stop_discards_setpoints() {
  Override ov;
  ControlCommand s; s.type = CmdType::SET;
  s.ov.has_room_sp = true; s.ov.room_sp = 25;
  ov = apply_command(ov, s, 100);
  ControlCommand st; st.type = CmdType::STOP;
  ov = apply_command(ov, st, 200);
  TEST_ASSERT_FALSE(ov.has_room_sp);
}

void test_force_off_opens_gas_immediately() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  uint32_t t = 0; ControlOut o;
  for (int i = 0; i < 900; i++) { t += 1000; o = ct.step(c, warm(t)); }
  TEST_ASSERT_TRUE(o.gas);            // горит, min_on ещё не истёк бы для штатного снятия
  ct.force_off(t);
  TEST_ASSERT_FALSE(ct.gas_on());     // погашено немедленно
  TEST_ASSERT_FALSE(heat_inhibited(ct.faults()));  // это не авария
}

void test_stop_keeps_gas_off() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  uint32_t t = 0; ControlOut o;
  for (int i = 0; i < 900; i++) { t += 1000; o = ct.step(c, warm(t)); }

  Override ov; ControlCommand cmd; cmd.type = CmdType::STOP;
  ov = apply_command(ov, cmd, t);
  ct.force_off(t);
  Config eff = c; apply_override(eff, ov);

  for (int i = 0; i < 1800; i++) { t += 1000; o = ct.step(eff, warm(t)); }
  TEST_ASSERT_FALSE(o.gas);
  TEST_ASSERT_EQUAL((int)Mode::OFF, (int)o.mode);
}

void test_clear_override_restores_after_min_off() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  uint32_t t = 0; ControlOut o;
  for (int i = 0; i < 900; i++) { t += 1000; o = ct.step(c, warm(t)); }

  Override ov; ControlCommand st; st.type = CmdType::STOP;
  ov = apply_command(ov, st, t);
  ct.force_off(t);
  Config eff = c; apply_override(eff, ov);
  t += 1000; ct.step(eff, warm(t));

  ControlCommand cl; cl.type = CmdType::CLEAR;
  ov = apply_command(ov, cl, t);
  eff = c; apply_override(eff, ov);

  t += 1000; o = ct.step(eff, warm(t));
  TEST_ASSERT_FALSE(o.gas);           // min_off 300 с ещё не прошёл

  for (int i = 0; i < 400; i++) { t += 1000; o = ct.step(eff, warm(t)); }
  TEST_ASSERT_TRUE(o.gas);            // снова греет
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_stop_command_sets_off_permanent);
  RUN_TEST(test_stop_discards_setpoints);
  RUN_TEST(test_force_off_opens_gas_immediately);
  RUN_TEST(test_stop_keeps_gas_off);
  RUN_TEST(test_clear_override_restores_after_min_off);
  return UNITY_END();
}