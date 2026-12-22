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
  // Скользящее окно (now - 3600000, now]: пуск ровно часовой давности НЕ учитывается.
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

  // Выключение режима не должно обрывать выбег насоса:
  // из активных состояний сначала уходим в PUMP_LAG, и только потом в OFF_SUMMER.
  if (in.mode_off_summer) {
    if (st == FsmState::HEAT_ON || st == FsmState::FROST || st == FsmState::PUMP_LEAD) {
      go(FsmState::PUMP_LAG); return st;
    }
    if (st != FsmState::PUMP_LAG) { go(FsmState::OFF_SUMMER); return st; }
  }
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

// ---------------- Controller ----------------
static const uint32_t MAINT_TIMEOUT_MS = 1800000UL;

void Controller::begin(const Config& c, uint32_t now_ms) {
  pi_.kp = c.pi_kp; pi_.ti = c.pi_ti; pi_.db = c.pi_db;
  pi_.out_min = -c.pi_trim; pi_.out_max = c.pi_trim;
  pi_.reset(0);
  guard_ = RelayGuard{};
  fsm_ = Fsm{};
  fr_ = FaultReg{};
  mode_ = c.mode; cfg_mode_seen_ = c.mode;
  gas_on_ms_ = pump_on_ms_ = maint_since_ = 0;
  cross_since_ = flow_since_ = noflame_since_ = 0;
  rate_ms_ = pi_last_ = 0; acc_ms_ = now_ms;
  last_ex_ = now_ms;
  rate_prev_ = 0; ne_ref_ = 0; ne_armed_ = false; pump_prev_ = false;
  last_target_ = c.cool_sp;
  cfg_dirty_ = false;
}

void Controller::external_gas_off(uint32_t now_ms) {
  if (guard_.on) { guard_.set(false, now_ms); gas_on_ms_ = 0; }
  fr_.latch(F_SAFETY_MISMATCH);
}

void Controller::force_off(uint32_t now_ms) {
  if (guard_.on) {
    guard_.set(false, now_ms);   // last_off_ms -> min_off соблюдается при рестарте
    gas_on_ms_ = 0;
  }
  ne_armed_ = false;
  mode_ = Mode::OFF;
  cfg_mode_seen_ = Mode::OFF;
  // Насос оставляем на выбег: остаточное тепло надо снять.
  fsm_.st = FsmState::PUMP_LAG;
  fsm_.entry_ms = now_ms;
}

void Controller::reconfigure(const Config& c) {
  pi_.kp = c.pi_kp;
  pi_.ti = c.pi_ti;
  pi_.db = c.pi_db;
  pi_.out_min = -c.pi_trim;
  pi_.out_max = c.pi_trim;
  if (pi_.integ > pi_.out_max) pi_.integ = pi_.out_max;
  if (pi_.integ < pi_.out_min) pi_.integ = pi_.out_min;
  if (pi_.out > pi_.out_max) pi_.out = pi_.out_max;
  if (pi_.out < pi_.out_min) pi_.out = pi_.out_min;
  pi_.sat = false;
  // fr_, guard_, fsm_, mode_ НЕ трогаем: правка настроек не должна снимать latch-аварии.
}

uint32_t Controller::ack(const Config& c, const ControlIn& in) {
  uint32_t clearable = 0;
  if (in.boiler_valid && in.t_boiler < c.cool_alarm_clr) clearable |= F_OVERTEMP;
  if (in.boiler_valid && !in.boiler_failed)              clearable |= F_SENSOR_BOILER;
  if (!(in.supply_valid && in.boiler_valid && in.t_supply - in.t_boiler > c.cross_dT)) clearable |= F_CROSSCHECK;
  if (!(in.supply_valid && in.return_valid && in.t_supply - in.t_return > c.flow_dt_high)) clearable |= F_NO_FLOW;
  if (in.boiler_valid && (!in.diag_available || !in.diag_welded)) clearable |= F_RELAY_WELDED | F_RELAY_NO_EFFECT;
  return fr_.ack(clearable);
}

ControlOut Controller::step(const Config& c, const ControlIn& in) {
  const uint32_t now = in.now_ms;

  if (c.mode != cfg_mode_seen_) { mode_ = c.mode; cfg_mode_seen_ = c.mode; }

  // --- аварии ---
  fr_.set_live(F_ROOM_ALL_LOST, c.source == Source::ROOM && !in.room_valid);
  fr_.set_live(F_DIAG_ABSENT, c.diag_required && !in.diag_available);
  fr_.set_live(F_CONTACT_DEGRADED, in.diag_available && in.diag_degraded);

  if (guard_.on && in.diag_available && !in.diag_flame) {
    if (!noflame_since_) noflame_since_ = now;
    fr_.set_live(F_NO_FLAME, now - noflame_since_ >= c.emf_delay * 1000);
  } else { noflame_since_ = 0; fr_.set_live(F_NO_FLAME, false); }

  if (in.boiler_valid && in.t_boiler >= c.cool_alarm) fr_.latch(F_OVERTEMP);
  if (in.boiler_failed) fr_.latch(F_SENSOR_BOILER);
  if (in.diag_available && in.diag_welded) fr_.latch(F_RELAY_WELDED);
  if (!in.heartbeat_alive) fr_.latch(F_HEARTBEAT);

  if (in.boiler_valid && in.supply_valid && in.t_supply - in.t_boiler > c.cross_dT) {
    if (!cross_since_) cross_since_ = now;
    if (now - cross_since_ >= c.cross_delay * 1000) fr_.latch(F_CROSSCHECK);
  } else cross_since_ = 0;

  bool settled = pump_on_ms_ && (now - pump_on_ms_ >= c.settle_pump * 1000) &&
                 gas_on_ms_  && (now - gas_on_ms_  >= c.settle_burn * 1000);
  if (settled && in.supply_valid && in.return_valid) {
    float dT = in.t_supply - in.t_return;
    float rate = 0;
    if (rate_ms_ && now > rate_ms_) rate = (in.t_supply - rate_prev_) / ((now - rate_ms_) / 60000.0f);
    bool bad = (dT > c.flow_dt_high) || (rate > c.flow_rate) || (dT < c.flow_dt_low);
    if (bad) {
      if (!flow_since_) flow_since_ = now;
      if (now - flow_since_ >= 30000) fr_.latch(F_NO_FLOW);
    } else flow_since_ = 0;
  } else flow_since_ = 0;
  rate_prev_ = in.t_supply; rate_ms_ = now;

  if (guard_.on) {
    if (!ne_armed_) { ne_armed_ = true; ne_ref_ = in.t_boiler; }
    if (gas_on_ms_ && now - gas_on_ms_ >= c.ne_t * 1000 && in.boiler_valid &&
        (in.t_boiler - ne_ref_) < c.ne_dT) fr_.latch(F_RELAY_NO_EFFECT);
  } else ne_armed_ = false;

  uint32_t fact = fr_.active();
  bool inhibit = heat_inhibited(fact);

  // --- таймаут обслуживания ---
  if (mode_ == Mode::MAINT) {
    if (!maint_since_) maint_since_ = now;
    if (now - maint_since_ >= MAINT_TIMEOUT_MS) {
      mode_ = Mode::AUTO; cfg_mode_seen_ = Mode::AUTO;
      maint_since_ = 0; cfg_dirty_ = true;
    }
  } else maint_since_ = 0;

  // --- уставка ---
  bool frost = c.frost_en && ((in.room_valid && in.t_room < c.frost_on) ||
                              (!in.room_valid && in.supply_valid && in.t_supply < 10.0f));
  float ff = weather_ff(c, in.t_out, in.out_valid);
  float target = last_target_;

  if (c.source == Source::ROOM && in.room_valid) {
    if (now - pi_last_ >= c.pi_sample * 1000) {
      pi_last_ = now;
      pi_.step(c.room_sp, in.t_room, now, inhibit);
    }
    target = ff + pi_.out;
  } else if (c.source == Source::ROOM && !in.room_valid) {
    switch (c.room_fallback) {
      case RoomFallback::COOLANT_FIXED: target = c.cool_sp; break;
      case RoomFallback::STOP:          target = c.cool_min; break;
      case RoomFallback::LAST:          target = last_target_; break;
    }
  } else target = c.cool_sp;

  if (frost) target = c.frost_target;
  if (target < c.cool_min) target = c.cool_min;
  if (target > c.cool_max) target = c.cool_max;
  last_target_ = target;

  bool demand = in.boiler_valid && hyst_heat(guard_.on, in.t_boiler, target, c.cool_hyst);
  if (c.source == Source::ROOM && !in.room_valid && c.room_fallback == RoomFallback::STOP) demand = false;

  // --- разрешение ---
  PermitIn pin;
  pin.latched_fault = inhibit;
  pin.mains_present = in.mains;
  pin.boiler_valid = in.boiler_valid;
  pin.t_boiler = in.t_boiler; pin.cool_alarm = c.cool_alarm;
  pin.crosscheck_fault = (fact & F_CROSSCHECK) != 0;
  pin.flow_fault = (fact & F_NO_FLOW) != 0;
  pin.relay_welded = (fact & F_RELAY_WELDED) != 0;
  pin.pump_running = fsm_.pump_on();
  pin.pump_required = true;
  pin.mode_allows_heat = (mode_ == Mode::AUTO || mode_ == Mode::MANUAL) || frost;
  pin.demand = demand;
  pin.min_off_elapsed = guard_.can_on(now, c);
  pin.starts_ok = guard_.starts_last_hour(now) < c.max_starts_h;
  pin.heartbeat_alive = in.heartbeat_alive;

  uint32_t pm = permit_mask(pin);
  uint32_t sm = pm & SAFETY_BITS;
  bool permit = (pm == 0);

  // Гейт FSM не должен содержать PB_PUMP: иначе клинч —
  // насос нельзя запустить, потому что насос не запущен.
  // Блокировка по насосу продолжает запрещать ГАЗ через permit/sm.
  uint32_t fsm_sm = sm & ~PB_PUMP;

  // --- FSM ---
  FsmIn fi;
  fi.selftest_ok = in.boiler_valid && in.mains && !inhibit;
  fi.fault_latched = inhibit;
  fi.mains = in.mains;
  fi.maint_req = (mode_ == Mode::MAINT);
  fi.demand = demand; fi.frost = frost;
  fi.mode_off_summer = (mode_ == Mode::OFF || mode_ == Mode::SUMMER) && !frost;
  fi.safety_ok = (fsm_sm == 0);
  fi.exercise_req = !demand && (now - last_ex_ > c.pump_ex_d * 86400000UL);
  if (fi.exercise_req) last_ex_ = now;
  fsm_.step(fi, c, now);

  // --- насос ---
  bool pump_cmd = fsm_.pump_on();
  if (pump_cmd && !pump_on_ms_) pump_on_ms_ = now;
  if (!pump_cmd) pump_on_ms_ = 0;
  if (pump_cmd && !pump_prev_) pump_cyc_++;
  pump_prev_ = pump_cmd;

  // --- газ ---
  bool gas_want = fsm_.gas_on() && permit;
  if (gas_want && !guard_.on) {
    if (guard_.can_on(now, c)) { guard_.set(true, now); gas_on_ms_ = now; gas_cyc_++; }
  } else if (!gas_want && guard_.on) {
    bool emergency = (sm != 0);            // min_on обходится ТОЛЬКО по safety
    if (emergency || guard_.can_off(now, c)) { guard_.set(false, now); gas_on_ms_ = 0; }
  }

  // --- наработка ---
  if (acc_ms_ && now > acc_ms_) {
    uint32_t d = now - acc_ms_;
    if (guard_.on) gas_ms_ += d;
    if (pump_cmd)  pump_ms_ += d;
  }
  acc_ms_ = now;

  ControlOut o;
  o.gas = guard_.on; o.pump = pump_cmd;
  o.target = target; o.trim = pi_.out;
  o.fsm = fsm_.st; o.mode = mode_;
  o.permit = pm; o.faults = fact;
  o.gas_cycles = gas_cyc_; o.pump_cycles = pump_cyc_;
  o.gas_ms = gas_ms_; o.pump_ms = pump_ms_;
  o.maint_left_s = maint_since_ ? (MAINT_TIMEOUT_MS - (now - maint_since_)) / 1000 : 0;
  o.cfg_dirty = cfg_dirty_; cfg_dirty_ = false;
  return o;
}
} // namespace heat