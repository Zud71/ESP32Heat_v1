#pragma once
#include <Arduino.h>
#include <math.h>
#include "../lib/control_core/control_core.h"
#include "../lib/control_core/override.h"
#include "sensors.h"
#include "diag.h"

struct StateSnapshot {
  heat::FsmState fsm = heat::FsmState::BOOT;
  float t_boiler=NAN, t_supply=NAN, t_return=NAN, t_out=NAN, t_room=NAN;
  float cool_target=55, pi_trim=0, emf_mv=NAN, v_contact_mv=NAN;
  bool gas=false, pump=false, mains=false, permit=false, diag_available=false, flame=false;
  uint32_t permit_mask=0, faults=0;
  uint32_t gas_cycles=0, pump_cycles=0;
  float gas_hours=0, pump_hours=0;
  uint64_t gas_ms=0, pump_ms=0;
  uint32_t maint_left_s=0;
  heat::Mode mode = heat::Mode::AUTO;
  float room_setpoint=22, cool_setpoint=55;
  bool override_active=false;
  uint32_t override_left_s=0;
  bool test_active=false;
};

enum class RelayTarget : uint8_t { NONE = 0, PUMP = 1, GAS = 2 };
struct RelayTestState {
  RelayTarget target = RelayTarget::NONE;
  uint32_t until_ms = 0;
  char err[32] = {0};
};
// Аварии, блокирующие ручной тест: перегрев, heartbeat, залипание, нарушение безопасности.
constexpr uint32_t TEST_BLOCK_MASK = heat::F_OVERTEMP | heat::F_HEARTBEAT |
                                     heat::F_RELAY_WELDED | heat::F_SAFETY_MISMATCH;

extern heat::Config g_cfg;
extern TaskHandle_t g_ctrl_handle, g_safe_handle, g_sens_handle, g_diag_handle, g_sd_handle;

void cfg_load();
void cfg_save();
void cfg_request_save();
void cfg_reconfigure();
void cfg_factory_reset();
bool cfg_take_dirty();
void res_load();
void res_save();
void control_task(void*);
void safety_task(void*);
StateSnapshot state_get();
uint32_t faults_ack();
void control_enqueue(const heat::ControlCommand& cmd);

bool relay_test_start(RelayTarget t, uint32_t duration_ms, const char** err);
void relay_test_stop();
RelayTestState relay_test_state();