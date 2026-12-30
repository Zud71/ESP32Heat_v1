#include <unity.h>
#include "control_core.h"
#include "override.h"

void setUp(void) {}
void tearDown(void) {}

using namespace heat;

static Config base_cfg() {
  Config c;
  c.diag_required = false;
  c.ne_t = 86400;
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

// ---------- арбитраж ----------
void test_local_blocks_ha() {
  Override ov;
  ControlCommand l; l.type = CmdType::SET; l.priority = (uint8_t)CmdSource::LOCAL;
  l.ov.has_room_sp = true; l.ov.room_sp = 25;
  ov = apply_command(ov, l, 100);

  ControlCommand h; h.type = CmdType::SET; h.priority = (uint8_t)CmdSource::HA;
  h.ov.has_room_sp = true; h.ov.room_sp = 18;
  ov = apply_command(ov, h, 200);

  TEST_ASSERT_EQUAL_FLOAT(25.0f, ov.room_sp);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)CmdSource::LOCAL, ov.priority);
}

void test_ha_cannot_clear_local() {
  Override ov;
  ControlCommand l; l.type = CmdType::SET; l.priority = (uint8_t)CmdSource::LOCAL;
  l.ov.has_mode = true; l.ov.mode = Mode::MANUAL;
  ov = apply_command(ov, l, 100);

  ControlCommand c; c.type = CmdType::CLEAR; c.priority = (uint8_t)CmdSource::HA;
  ov = apply_command(ov, c, 200);
  TEST_ASSERT_TRUE(ov.active);
  TEST_ASSERT_TRUE(ov.has_mode);
}

void test_same_priority_last_wins() {
  Override ov;
  ControlCommand a; a.type = CmdType::SET; a.priority = (uint8_t)CmdSource::HA;
  a.ov.has_room_sp = true; a.ov.room_sp = 20;
  ov = apply_command(ov, a, 100);
  ControlCommand b; b.type = CmdType::SET; b.priority = (uint8_t)CmdSource::HA;
  b.ov.has_room_sp = true; b.ov.room_sp = 24;
  ov = apply_command(ov, b, 200);
  TEST_ASSERT_EQUAL_FLOAT(24.0f, ov.room_sp);
}

void test_stop_overrides_local() {
  Override ov;
  ControlCommand l; l.type = CmdType::SET; l.priority = (uint8_t)CmdSource::LOCAL;
  l.ov.has_room_sp = true; l.ov.room_sp = 25;
  ov = apply_command(ov, l, 100);

  ControlCommand s; s.type = CmdType::STOP; s.priority = (uint8_t)CmdSource::STOP;
  ov = apply_command(ov, s, 200);
  TEST_ASSERT_EQUAL((int)Mode::OFF, (int)ov.mode);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)CmdSource::STOP, ov.priority);
}

void test_expired_accepts_lower_priority() {
  Override ov;
  ControlCommand l; l.type = CmdType::SET; l.priority = (uint8_t)CmdSource::LOCAL;
  l.ov.has_room_sp = true; l.ov.room_sp = 25; l.ttl_ms = 1000;
  ov = apply_command(ov, l, 100);

  ControlCommand h; h.type = CmdType::SET; h.priority = (uint8_t)CmdSource::HA;
  h.ov.has_room_sp = true; h.ov.room_sp = 19;
  Override before = apply_command(ov, h, 1000);
  TEST_ASSERT_EQUAL_FLOAT(25.0f, before.room_sp);

  Override after = apply_command(ov, h, 1200);
  TEST_ASSERT_EQUAL_FLOAT(19.0f, after.room_sp);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)CmdSource::HA, after.priority);
}

// Регрессия: после STOP локальный CLEAR обязан возобновить работу,
// иначе устройство залипает в OFF навсегда.
void test_local_can_clear_stop() {
  Override ov;
  ControlCommand s; s.type = CmdType::STOP; s.priority = (uint8_t)CmdSource::STOP;
  ov = apply_command(ov, s, 100);

  ControlCommand c; c.type = CmdType::CLEAR; c.priority = (uint8_t)CmdSource::LOCAL;
  ov = apply_command(ov, c, 200);
  TEST_ASSERT_FALSE(ov.active);
}

void test_ha_cannot_clear_stop() {
  Override ov;
  ControlCommand s; s.type = CmdType::STOP; s.priority = (uint8_t)CmdSource::STOP;
  ov = apply_command(ov, s, 100);

  ControlCommand c; c.type = CmdType::CLEAR; c.priority = (uint8_t)CmdSource::HA;
  ov = apply_command(ov, c, 200);
  TEST_ASSERT_TRUE(ov.active);
  TEST_ASSERT_EQUAL((int)Mode::OFF, (int)ov.mode);
}

// SET от LOCAL не должен молча снимать STOP: возобновление только явным CLEAR.
void test_local_set_does_not_clear_stop() {
  Override ov;
  ControlCommand s; s.type = CmdType::STOP; s.priority = (uint8_t)CmdSource::STOP;
  ov = apply_command(ov, s, 100);

  ControlCommand t; t.type = CmdType::SET; t.priority = (uint8_t)CmdSource::LOCAL;
  t.ov.has_room_sp = true; t.ov.room_sp = 26;
  ov = apply_command(ov, t, 200);
  TEST_ASSERT_EQUAL((int)Mode::OFF, (int)ov.mode);
  TEST_ASSERT_FALSE(ov.has_room_sp);
}

// ---------- reconfigure ----------
void test_reconfigure_keeps_latched_faults() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  ct.latch(F_OVERTEMP);
  Config c2 = c; c2.pi_trim = 5; c2.pi_kp = 3;
  ct.reconfigure(c2);
  TEST_ASSERT_TRUE(ct.faults() & F_OVERTEMP);
}

void test_reconfigure_clamps_trim_live() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  uint32_t t = 0; ControlOut o;
  for (int i = 0; i < 600; i++) { t += 1000; o = ct.step(c, warm(t)); }
  TEST_ASSERT_TRUE(o.trim > 5.0f);

  Config c2 = c; c2.pi_trim = 5;
  ct.reconfigure(c2);
  t += 1000; o = ct.step(c2, warm(t));
  TEST_ASSERT_TRUE(o.trim <= 5.0f);
  TEST_ASSERT_TRUE(o.trim >= -5.0f);
}

// Насос работает, пока котёл горячий, даже после STOP.
void test_stop_keeps_pump_while_hot() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  uint32_t t = 0; ControlOut o;
  for (int i = 0; i < 900; i++) { t += 1000; o = ct.step(c, warm(t)); }
  TEST_ASSERT_TRUE(o.gas);

  Override ov; ControlCommand s; s.type = CmdType::STOP; s.priority = (uint8_t)CmdSource::STOP;
  ov = apply_command(ov, s, t);
  ct.force_off(t);
  Config eff = c; apply_override(eff, ov);

  for (int i = 0; i < 600; i++) { t += 1000; o = ct.step(eff, warm(t)); }
  TEST_ASSERT_FALSE(o.gas);
  TEST_ASSERT_TRUE(o.pump);            // T=40 >= cool.min=33
  TEST_ASSERT_EQUAL(FsmState::OFF_SUMMER, o.fsm);
}

// Ниже cool.min насос выбегает pump_lag секунд и гаснет.
void test_pump_runon_below_min() {
  Config c = base_cfg();
  Controller ct; ct.begin(c, 0);
  uint32_t t = 0; ControlOut o;
  for (int i = 0; i < 900; i++) { t += 1000; o = ct.step(c, warm(t)); }

  Override ov; ControlCommand s; s.type = CmdType::STOP; s.priority = (uint8_t)CmdSource::STOP;
  ov = apply_command(ov, s, t);
  ct.force_off(t);
  Config eff = c; apply_override(eff, ov);

  ControlIn cold = warm(t);
  cold.t_boiler = 30; cold.t_supply = 29.5f; cold.t_return = 28;

  t += 1000; o = ct.step(eff, cold);
  TEST_ASSERT_FALSE(o.gas);
  TEST_ASSERT_TRUE(o.pump);            // выбег начался

  for (int i = 0; i < 300; i++) { t += 1000; cold.now_ms = t; o = ct.step(eff, cold); }
  TEST_ASSERT_TRUE(o.pump);            // 301 с < 420 с

  for (int i = 0; i < 200; i++) { t += 1000; cold.now_ms = t; o = ct.step(eff, cold); }
  TEST_ASSERT_FALSE(o.pump);           // 501 с > 420 с
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_local_blocks_ha);
  RUN_TEST(test_ha_cannot_clear_local);
  RUN_TEST(test_same_priority_last_wins);
  RUN_TEST(test_stop_overrides_local);
  RUN_TEST(test_expired_accepts_lower_priority);
  RUN_TEST(test_local_can_clear_stop);
  RUN_TEST(test_ha_cannot_clear_stop);
  RUN_TEST(test_local_set_does_not_clear_stop);
  RUN_TEST(test_reconfigure_keeps_latched_faults);
  RUN_TEST(test_reconfigure_clamps_trim_live);
  RUN_TEST(test_stop_keeps_pump_while_hot);
  RUN_TEST(test_pump_runon_below_min);
  return UNITY_END();
}