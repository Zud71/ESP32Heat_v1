#include <unity.h>
#include "control_core.h"
#include "sim_model.h"
#include <stdio.h>

void setUp(void) {}
void tearDown(void) {}

struct Runner {
  heat::Controller ctrl;
  heat::Config cfg;
  SimPlant plant;
  uint32_t now = 0;
  bool boiler_ok = true, room_ok = true, out_ok = true;
  heat::ControlOut out;
  bool boiler_failed = false;

  void begin() { cfg.diag_required = false; ctrl.begin(cfg, 0); }

  heat::ControlIn input() {
    heat::ControlIn in;
    in.now_ms = now;
    in.mains = plant.mains;
    in.boiler_valid = boiler_ok;
    in.supply_valid = boiler_ok;
    in.return_valid = boiler_ok;
    in.out_valid = out_ok;
    in.room_valid = room_ok;
    in.t_boiler = (float)plant.t_w;
    in.t_supply = (float)plant.supply();
    in.t_return = (float)plant.ret();
    in.t_out = (float)plant.t_out;
    in.t_room = (float)plant.t_room;
    in.diag_available = false;
    in.heartbeat_alive = true;
    in.boiler_failed = boiler_failed;
    return in;
  }

  void tick() {
    now += 1000;
    out = ctrl.step(cfg, input());
    plant.step(1.0, out.gas, out.pump);
  }

  void run(uint32_t seconds) { for (uint32_t i = 0; i < seconds; i++) tick(); }
};

void test_sensor_fault_live_auto_resume() {
  Runner r; r.begin();
  r.run(1800);
  TEST_ASSERT_TRUE(r.out.gas_cycles > 0);

  r.boiler_ok = false; r.boiler_failed = true;
  r.run(10);
  TEST_ASSERT_TRUE(r.out.faults & heat::F_SENSOR_BOILER);
  TEST_ASSERT_FALSE(r.out.gas);
  TEST_ASSERT_EQUAL(heat::FsmState::FAULT, r.out.fsm);

  // датчик вернулся — БЕЗ квитирования
  r.boiler_ok = true; r.boiler_failed = false;
  r.plant.t_w = 30.0;
  r.run(120);
  TEST_ASSERT_FALSE(r.out.faults & heat::F_SENSOR_BOILER);
  TEST_ASSERT_NOT_EQUAL(heat::FsmState::FAULT, r.out.fsm);
  TEST_ASSERT_TRUE(r.out.gas);
}

void test_frost_hysteresis_no_chatter() {
  Runner r; r.begin();
  r.cfg.mode = heat::Mode::OFF;
  r.ctrl.set_mode(heat::Mode::OFF);
  r.plant.t_room = 4.0; r.plant.t_out = -20;
  r.run(60);
  TEST_ASSERT_EQUAL(heat::FsmState::FROST, r.out.fsm);

  // Выше порога входа (5), ниже порога выхода (5+2=7) — держимся.
  r.plant.t_room = 6.0;
  r.run(30);
  TEST_ASSERT_EQUAL(heat::FsmState::FROST, r.out.fsm);

  // Выше порога выхода — выходим.
  r.plant.t_room = 8.0;
  r.run(30);
  TEST_ASSERT_NOT_EQUAL(heat::FsmState::FROST, r.out.fsm);
}

// Регрессия на клинч "насос ↔ разрешение": газ обязан зажечься с холодного старта.
void test_gas_ignites_from_cold() {
  Runner r; r.begin();
  r.plant.t_w = 20; r.plant.t_room = 16;
  r.run(900);                       // SELFTEST + PUMP_LEAD(60) + запас
  TEST_ASSERT_TRUE(r.out.gas_cycles > 0);
  TEST_ASSERT_TRUE(r.out.pump);
}

void test_cold_start_reaches_setpoint() {
  Runner r; r.begin();
  r.plant.t_w = 20; r.plant.t_room = 16; r.plant.t_out = -5;
  r.run(6 * 3600);
  TEST_ASSERT_TRUE(r.plant.t_room > 21.0);
  TEST_ASSERT_TRUE(r.out.gas_cycles > 0);
}

void test_steady_24h_no_chatter() {
  Runner r; r.begin();
  r.run(24 * 3600);
  TEST_ASSERT_TRUE(r.plant.t_room > 20.5);
  TEST_ASSERT_TRUE(r.plant.t_room < 24.0);
  TEST_ASSERT_TRUE(r.out.gas_cycles > 0);
}

void test_boiler_sensor_loss_stops_gas() {
  Runner r; r.begin();
  r.run(3600);
  TEST_ASSERT_TRUE(r.out.gas_cycles > 0);   // до отказа нагрев реально шёл
  r.boiler_ok = false;
  r.tick(); r.tick();
  TEST_ASSERT_FALSE(r.out.gas);
}

void test_mains_loss_stops_gas() {
  Runner r; r.begin();
  r.run(3600);
  r.plant.mains = false;
  r.tick();
  TEST_ASSERT_FALSE(r.out.gas);
  TEST_ASSERT_FALSE(r.out.pump);
}

void test_overtemp_latch_and_ack() {
  Runner r; r.begin();
  r.run(1800);
  r.plant.t_w = 90.0;
  r.tick();
  TEST_ASSERT_TRUE(r.out.faults & heat::F_OVERTEMP);
  TEST_ASSERT_FALSE(r.out.gas);
  uint32_t cleared = r.ctrl.ack(r.cfg, r.input());
  TEST_ASSERT_EQUAL_UINT32(0, cleared & heat::F_OVERTEMP);
  r.plant.t_w = 70.0;
  r.tick();
  cleared = r.ctrl.ack(r.cfg, r.input());
  TEST_ASSERT_TRUE(cleared & heat::F_OVERTEMP);
}

void test_room_sensors_lost_fallback_continues() {
  Runner r; r.begin();
  r.run(3600);
  r.room_ok = false;
  r.run(3600);
  TEST_ASSERT_TRUE(r.out.faults & heat::F_ROOM_ALL_LOST);
  TEST_ASSERT_FALSE(heat::heat_inhibited(r.out.faults));
  TEST_ASSERT_TRUE(r.out.gas_cycles > 0);
}

void test_frost_overrides_off_mode() {
  Runner r; r.begin();
  r.cfg.mode = heat::Mode::OFF;
  r.ctrl.set_mode(heat::Mode::OFF);
  r.plant.t_room = 4.0; r.plant.t_out = -20;
  r.run(120);
  TEST_ASSERT_EQUAL(heat::FsmState::FROST, r.out.fsm);
  TEST_ASSERT_TRUE(r.out.pump);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_gas_ignites_from_cold);
  RUN_TEST(test_cold_start_reaches_setpoint);
  RUN_TEST(test_steady_24h_no_chatter);
  RUN_TEST(test_boiler_sensor_loss_stops_gas);
  RUN_TEST(test_mains_loss_stops_gas);
  RUN_TEST(test_overtemp_latch_and_ack);
  RUN_TEST(test_room_sensors_lost_fallback_continues);
  RUN_TEST(test_frost_overrides_off_mode);
  return UNITY_END();
}