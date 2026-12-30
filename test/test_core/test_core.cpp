#include <unity.h>
#include "control_core.h"
using namespace heat;

void setUp(void) {} void tearDown(void) {}

static PermitIn ok_in() {
  PermitIn i; i.latched_fault=false; i.mains_present=true; i.boiler_valid=true; i.t_boiler=50;
  i.mode_allows_heat=true; i.demand=true; i.pump_running=true;
  i.heartbeat_alive=true; return i;
}

void test_permit_ok_and_each_blocker() {
  TEST_ASSERT_EQUAL_UINT32(0, permit_mask(ok_in()));
  PermitIn m;
  m=ok_in(); m.latched_fault=true;   TEST_ASSERT_FALSE(heat_permit(m));
  m=ok_in(); m.mains_present=false;  TEST_ASSERT_FALSE(heat_permit(m));
  m=ok_in(); m.boiler_valid=false;   TEST_ASSERT_FALSE(heat_permit(m));
  m=ok_in(); m.t_boiler=87;          TEST_ASSERT_FALSE(heat_permit(m));
  m=ok_in(); m.pump_running=false;   TEST_ASSERT_FALSE(heat_permit(m));
  m=ok_in(); m.heartbeat_alive=false;TEST_ASSERT_FALSE(heat_permit(m));
}

// Штатное снятие спроса НЕ является аварией. Биты антициклирования удалены.
void test_safety_vs_cycle_bits() {
  PermitIn m = ok_in(); m.demand=false;
  TEST_ASSERT_FALSE(heat_permit(m));
  TEST_ASSERT_EQUAL_UINT32(0, permit_safety_mask(m));
  m = ok_in(); m.t_boiler=90;
  TEST_ASSERT_NOT_EQUAL(0, permit_safety_mask(m));
  m = ok_in(); m.mains_present=false;
  TEST_ASSERT_NOT_EQUAL(0, permit_safety_mask(m));
}

void test_hyst_no_chatter() {
  bool on=false;
  on=hyst_heat(on,52.4f,55,5); TEST_ASSERT_TRUE(on);
  on=hyst_heat(on,54.0f,55,5); TEST_ASSERT_TRUE(on);
  on=hyst_heat(on,57.6f,55,5); TEST_ASSERT_FALSE(on);
  on=hyst_heat(on,56.0f,55,5); TEST_ASSERT_FALSE(on);
}

void test_pi_hold_and_clamp() {
  PiController pi; pi.kp=10; pi.ti=1500; pi.db=0.2f; pi.out_min=-15; pi.out_max=15; pi.reset(0);
  pi.step(22,20,1000,false);
  float i1=pi.integ;
  pi.step(22,20,2000,true);
  TEST_ASSERT_EQUAL_FLOAT(i1, pi.integ);
  for (int k=0;k<200;k++) pi.step(30,10,3000+k*60000,false);
  TEST_ASSERT_TRUE(pi.out <= 15.0f);
  TEST_ASSERT_TRUE(pi.sat);
}

void test_fault_reg_ack() {
  FaultReg r;
  r.latch(F_OVERTEMP | F_RELAY_WELDED | F_HEARTBEAT);
  r.set_live(F_ROOM_ALL_LOST, true);
  TEST_ASSERT_TRUE(heat_inhibited(r.active()));
  uint32_t cleared = r.ack(F_OVERTEMP | F_RELAY_WELDED);
  TEST_ASSERT_EQUAL_UINT32(F_OVERTEMP|F_RELAY_WELDED, cleared);
  TEST_ASSERT_TRUE(r.active() & F_HEARTBEAT);
  r.set_live(F_ROOM_ALL_LOST, false);
  TEST_ASSERT_TRUE(heat_inhibited(r.active()));
}

void test_sensor_fault_is_live() {
  FaultReg r;
  r.latch(F_SENSOR_BOILER);
  TEST_ASSERT_EQUAL_UINT32(0, r.latched);          // больше не защёлкивается
  r.set_live(F_SENSOR_BOILER, true);
  TEST_ASSERT_TRUE(heat_inhibited(r.active()));    // но нагрев запрещает
  r.set_live(F_SENSOR_BOILER, false);
  TEST_ASSERT_FALSE(heat_inhibited(r.active()));   // и снимается сама
}

void test_room_lost_does_not_inhibit() {
  FaultReg r; r.set_live(F_ROOM_ALL_LOST, true);
  TEST_ASSERT_FALSE(heat_inhibited(r.active()));
}

void test_cfg_invariants() {
  Config c; TEST_ASSERT_TRUE(cfg_validate(c));
  c=Config{}; c.cool_alarm_clr=90; TEST_ASSERT_FALSE(cfg_validate(c));
  c=Config{}; c.ow_period=20;    TEST_ASSERT_FALSE(cfg_validate(c));
  c=Config{}; c.pi_trim=50;      TEST_ASSERT_FALSE(cfg_validate(c));
}

void test_weather_and_sensor() {
  Config c;
  TEST_ASSERT_EQUAL_FLOAT(33, weather_ff(c,-20,false));
  TEST_ASSERT_EQUAL_FLOAT(53, weather_ff(c,-20,true));
  TEST_ASSERT_EQUAL_FLOAT(33, weather_ff(c,5,true));
  auto r = validate_sample(85.0f,84.0f,1000,-10,110,5,false,true,true);
  TEST_ASSERT_FALSE(r.valid); TEST_ASSERT_TRUE(r.reason_mask & SR_POWERON);
  r = validate_sample(0.0f,0.5f,1000,-60,60,1,false,false,true);
  TEST_ASSERT_TRUE(r.valid);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_permit_ok_and_each_blocker);
  RUN_TEST(test_safety_vs_cycle_bits);
  RUN_TEST(test_hyst_no_chatter);
  RUN_TEST(test_pi_hold_and_clamp);
  RUN_TEST(test_fault_reg_ack);
  RUN_TEST(test_room_lost_does_not_inhibit);
  RUN_TEST(test_cfg_invariants);
  RUN_TEST(test_weather_and_sensor);
  return UNITY_END();
}