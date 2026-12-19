#include "control_core.h"
#include "core_cfg_check.h"
#include <math.h>

namespace heat {

uint32_t permit_mask(const PermitIn& in) {
  uint32_t m = 0;
  if (in.latched_fault) m |= PB_FAULT;
  if (!in.mains_present) m |= PB_MAINS;
  if (!in.boiler_valid) m |= PB_BOILER;
  if (in.boiler_valid && in.t_boiler >= in.cool_alarm) m |= PB_OVERTEMP;
  if (in.crosscheck_fault) m |= PB_CROSS;
  if (in.flow_fault) m |= PB_FLOW;
  if (in.relay_welded) m |= PB_WELDED;
  if (in.pump_required && !in.pump_running) m |= PB_PUMP;
  if (!in.mode_allows_heat) m |= PB_MODE;
  if (!in.demand) m |= PB_DEMAND;
  if (!in.min_off_elapsed) m |= PB_MIN_OFF;
  if (!in.starts_ok) m |= PB_STARTS;
  if (!in.heartbeat_alive) m |= PB_HEARTBEAT;
  return m;
}

float PiController::step(float sp, float pv, uint32_t now_ms, bool hold) {
  float e = sp - pv;
  if (fabsf(e) < db) e = 0;
  float dt = last_ms ? (now_ms - last_ms) * 0.001f : 0.0f;
  last_ms = now_ms;
  if (dt <= 0) return out;
  float p = kp * e;
  float u = p + integ;
  sat = (u > out_max) || (u < out_min);
  if (!hold && !sat && ti > 0) integ += kp * e * dt / ti;
  if (integ > out_max) integ = out_max;
  if (integ < out_min) integ = out_min;
  u = p + integ;
  out = u > out_max ? out_max : (u < out_min ? out_min : u);
  sat = (u > out_max) || (u < out_min);
  return out;
}
void PiController::reset(float bump_out) {
  integ = bump_out; out = bump_out; last_ms = 0; sat = false;
  if (integ > out_max) integ = out_max;
  if (integ < out_min) integ = out_min;
}

bool hyst_heat(bool cur_on, float t, float target, float hyst) {
  if (t < target - hyst * 0.5f) return true;
  if (t > target + hyst * 0.5f) return false;
  return cur_on;
}

uint8_t RelayGuard::starts_last_hour(uint32_t now_ms) const {
  uint8_t cnt = 0;
  for (uint8_t i = 0; i < n; i++) {
    int32_t age = (int32_t)(now_ms - starts[i]);
    if (age >= 0 && age < 3600000) cnt++;
  }
  return cnt;
}
bool RelayGuard::can_on(uint32_t now_ms, const Config& c) const {
  if (on) return true;
  if (last_off_ms != 0 && (int32_t)(now_ms - last_off_ms) < (int32_t)(c.min_off * 1000)) return false;
  return starts_last_hour(now_ms) < c.max_starts_h;
}
bool RelayGuard::can_off(uint32_t now_ms, const Config& c) const {
  if (!on) return true;
  return (int32_t)(now_ms - last_on_ms) >= (int32_t)(c.min_on * 1000);
}
void RelayGuard::set(bool v, uint32_t now_ms) {
  if (v == on) return;
  on = v;
  if (v) { last_on_ms = now_ms; starts[idx] = now_ms; idx = (idx+1)%10; if (n<10) n++; }
  else   { last_off_ms = now_ms; }
}

FsmState Fsm::step(const FsmIn& in, const Config& c, uint32_t now_ms) {
  auto go = [&](FsmState s) { if (s != st) { st = s; entry_ms = now_ms; } };
  if (st == FsmState::BOOT) { go(FsmState::SELFTEST); return st; }
  if (in.fault_latched) { go(FsmState::FAULT); return st; }
  if (!in.mains)        { go(FsmState::PWR_FAIL); return st; }
  if (st == FsmState::SELFTEST) { if (in.selftest_ok) go(FsmState::STANDBY); return st; }
  if (st == FsmState::PWR_FAIL) { if (in.mains) go(FsmState::SELFTEST); return st; }
  if (st == FsmState::FAULT) return st;
  if (in.ota_req)   { go(FsmState::OTA);   return st; }
  if (in.maint_req) { go(FsmState::MAINT); return st; }
  if (st == FsmState::MAINT || st == FsmState::OTA) return st;
  if (in.frost) { go(FsmState::FROST); return st; }
  if (in.mode_off_summer) { go(FsmState::OFF_SUMMER); return st; }
  if (st == FsmState::OFF_SUMMER && !in.mode_off_summer) go(FsmState::STANDBY);

  uint32_t in_state = now_ms - entry_ms;
  switch (st) {
    case FsmState::STANDBY:
      if (in.exercise_req) go(FsmState::PUMP_EXERCISE);
      else if (in.demand && in.safety_ok) go(FsmState::PUMP_LEAD);
      break;
    case FsmState::PUMP_EXERCISE:
      if (in_state >= c.pump_ex_s * 1000) go(FsmState::STANDBY);
      break;
    case FsmState::PUMP_LEAD:
      if (!in.safety_ok) go(FsmState::PUMP_LAG);
      else if (in_state >= c.pump_lead * 1000) go(FsmState::HEAT_ON);
      break;
    case FsmState::HEAT_ON:
      if (!in.safety_ok || !in.demand) go(FsmState::PUMP_LAG);
      break;
    case FsmState::PUMP_LAG:
      if (in_state >= c.pump_lag * 1000) go(FsmState::STANDBY);
      break;
    case FsmState::FROST:
      // Выход только по снятию условия мороза или аварии; спрос внутри FROST рулит газом через guard.
      if (!in.frost || !in.safety_ok) go(FsmState::PUMP_LAG);
      break;
    default: break;
  }
  return st;
}

ValidationResult validate_sample(float raw, float prev, uint32_t dt_ms, float lo, float hi,
                                 float max_slew_per_s, bool stuck_flag, bool poweron_sig, bool crc_ok) {
  uint32_t m = 0;
  if (!crc_ok) m |= SR_CRC;
  if (poweron_sig) m |= SR_POWERON;
  if (raw < lo || raw > hi) m |= SR_RANGE;
  if (dt_ms > 0 && fabsf(raw - prev) > max_slew_per_s * (dt_ms * 0.001f)) m |= SR_SLEW;
  if (stuck_flag) m |= SR_STUCK;
  return {m == 0, m};
}

bool cfg_validate(const Config& c) {
  if (c.min_on + c.min_off > c.inner_period) return false;
  if (3600.0f / c.inner_period > c.max_starts_h) return false;
  if (!(c.cool_min <= c.cool_sp && c.cool_sp <= c.cool_max && c.cool_max < c.cool_alarm)) return false;
  if (!(c.cool_alarm_clr < c.cool_alarm)) return false;
  if (!(c.cool_min <= c.wx_base && c.wx_base <= c.cool_max)) return false;
  if (!(c.frost_on + c.frost_hyst <= c.room_sp)) return false;
  if (!(c.flow_dt_low < c.flow_dt_high)) return false;
  if (!(c.v_closed_max < c.v_open_min)) return false;
  if (c.pi_trim < 0 || c.pi_trim > 30) return false;
  if (c.ow_period < 2 || c.ow_period > 10) return false;
  return true;
}

float weather_ff(const Config& c, float t_out, bool out_valid) {
  if (!c.wx_en || !out_valid) return c.wx_base;
  float d = c.wx_ref - t_out; if (d < 0) d = 0;
  float v = c.wx_base + c.wx_k * d;
  if (v < c.cool_min) v = c.cool_min;
  if (v > c.cool_max) v = c.cool_max;
  return v;
}

} // namespace heat