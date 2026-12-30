#pragma once
#include <stdint.h>
#include <stddef.h>

namespace heat {

enum class Mode : uint8_t { AUTO, MANUAL, OFF, SUMMER, MAINT };
enum class Source : uint8_t { ROOM, COOLANT };
enum class InnerMode : uint8_t { HYST, TPWM };
enum class RoomFallback : uint8_t { COOLANT_FIXED, STOP, LAST };
enum class FsmState : uint8_t {
  BOOT, SELFTEST, STANDBY, PUMP_LEAD, HEAT_ON, PUMP_LAG,
  PUMP_EXERCISE, FROST, FAULT, MAINT, OTA, PWR_FAIL, OFF_SUMMER
};

struct Config {
  Mode mode = Mode::AUTO;
  Source source = Source::ROOM;
  RoomFallback room_fallback = RoomFallback::COOLANT_FIXED;
  float room_sp = 22.0f, room_hyst = 0.3f;
  float pi_kp = 15.0f; uint32_t pi_ti = 15000, pi_sample = 300; float pi_db = 0.2f;
  float pi_trim = 15.0f;
  float cool_sp = 55, cool_hyst = 1, cool_min = 33, cool_max = 80;
  float cool_alarm = 87, cool_alarm_clr = 75;
  bool min_always = false;
  InnerMode inner = InnerMode::HYST; uint32_t inner_period = 1200;
  // pump_lead не используется: насос включается одновременно с газом.
  // pump_lag — выбег после ухода температуры ниже cool.min.
  uint32_t pump_lead = 0, pump_lag = 420, pump_ex_s = 30, pump_ex_d = 7;
  bool wx_en = true; float wx_base = 33, wx_k = 1.0f, wx_ref = 0;
  uint32_t wx_tau = 1800, wx_stale = 3600; float wx_sp_hyst = 2;
  bool frost_en = true; float frost_on = 5, frost_hyst = 2, frost_target = 45;
  uint32_t ow_period = 5, ow_retry = 3, boiler_fail_tries = 3;
  uint32_t stuck_timeout = 1800, stale_room = 900;
  float cross_dT = 15; uint32_t cross_delay = 120;
  float flow_dt_low = 2, flow_dt_high = 30, flow_rate = 3;
  uint32_t settle_pump = 300, settle_burn = 180;
  float ne_dT = 3; uint32_t ne_t = 300;
  float v_closed_max = 20, v_open_min = 150, emf_min = 250; uint32_t emf_delay = 60;
  float contact_base = 8, contact_warn_x = 2.0f;
  bool diag_required = true;
};

enum FaultBit : uint32_t {
  F_OVERTEMP         = 1u << 0,
  F_SENSOR_BOILER    = 1u << 1,
  F_CROSSCHECK       = 1u << 2,
  F_NO_FLOW          = 1u << 3,
  F_HEARTBEAT        = 1u << 4,
  F_CONFIG           = 1u << 5,
  F_RELAY_NO_EFFECT  = 1u << 6,
  F_RELAY_WELDED     = 1u << 7,
  F_NO_FLAME         = 1u << 8,
  F_DIAG_ABSENT      = 1u << 9,
  F_SAFETY_MISMATCH  = 1u << 10,
  F_ROOM_ALL_LOST    = 1u << 11,
  F_RETURN_LOW       = 1u << 12,
  F_CONTACT_DEGRADED = 1u << 13,
};

constexpr uint32_t LATCH_BITS = F_OVERTEMP | F_CROSSCHECK | F_NO_FLOW | F_HEARTBEAT |
                                F_RELAY_NO_EFFECT | F_RELAY_WELDED | F_SAFETY_MISMATCH;
constexpr uint32_t HEAT_INHIBIT_BITS = LATCH_BITS | F_DIAG_ABSENT | F_SENSOR_BOILER;

struct FaultReg {
  uint32_t latched = 0, live = 0;
  void latch(uint32_t b) { latched |= (b & LATCH_BITS); }
  void set_live(uint32_t b, bool on) { if (on) live |= b; else live &= ~b; }
  uint32_t active() const { return latched | live; }
  uint32_t ack(uint32_t clearable) { uint32_t c = latched & clearable; latched &= ~c; return c; }
};
inline bool heat_inhibited(uint32_t active) { return (active & HEAT_INHIBIT_BITS) != 0; }

enum PermitBit : uint32_t {
  PB_FAULT = 1u<<0, PB_MAINS = 1u<<1, PB_BOILER = 1u<<2, PB_OVERTEMP = 1u<<3,
  PB_CROSS = 1u<<4, PB_FLOW = 1u<<5, PB_WELDED = 1u<<6, PB_PUMP = 1u<<7,
  PB_MODE = 1u<<8, PB_DEMAND = 1u<<9, PB_HEARTBEAT = 1u<<12,
};
constexpr uint32_t SAFETY_BITS = PB_FAULT | PB_MAINS | PB_BOILER | PB_OVERTEMP | PB_CROSS |
                                 PB_FLOW | PB_WELDED | PB_PUMP | PB_MODE | PB_HEARTBEAT;

struct PermitIn {
  bool latched_fault = true, mains_present = false, boiler_valid = false;
  float t_boiler = 0, cool_alarm = 87;
  bool crosscheck_fault = false, flow_fault = false, relay_welded = false;
  bool pump_running = false, pump_required = true, mode_allows_heat = false;
  bool demand = false, heartbeat_alive = true;
};
uint32_t permit_mask(const PermitIn& in);
inline uint32_t permit_safety_mask(const PermitIn& in) { return permit_mask(in) & SAFETY_BITS; }
inline bool heat_permit(const PermitIn& in) { return permit_mask(in) == 0; }

struct PiController {
  float kp = 15, ti = 15000, db = 0.2f, out_min = 0, out_max = 15;
  float integ = 0, out = 0; uint32_t last_ms = 0; bool sat = false;
  float step(float sp, float pv, uint32_t now_ms, bool hold);
  void reset(float bump_out);
};

bool hyst_heat(bool cur_on, float t, float target, float hyst);

struct RelayGuard {
  bool on = false;
  void set(bool v, uint32_t now_ms) { (void)now_ms; on = v; }
};

struct FsmIn {
  bool selftest_ok = false, fault_latched = false, mains = false;
  bool maint_req = false, ota_req = false, exercise_req = false;
  bool demand = false, frost = false, mode_off_summer = false, safety_ok = false;
};
struct Fsm {
  FsmState st = FsmState::BOOT; uint32_t entry_ms = 0;
  FsmState step(const FsmIn& in, const Config& c, uint32_t now_ms);
  bool gas_on() const { return st == FsmState::HEAT_ON || st == FsmState::FROST; }
  bool pump_on() const {
    return st == FsmState::PUMP_LEAD || st == FsmState::HEAT_ON || st == FsmState::PUMP_LAG ||
           st == FsmState::FROST || st == FsmState::PUMP_EXERCISE;
  }
};

enum SensReason : uint32_t { SR_RANGE=1u<<0, SR_SLEW=1u<<1, SR_STUCK=1u<<2, SR_POWERON=1u<<3, SR_CRC=1u<<4 };
struct ValidationResult { bool valid; uint32_t reason_mask; };
ValidationResult validate_sample(float raw, float prev, uint32_t dt_ms, float lo, float hi,
                                 float max_slew_per_s, bool stuck_flag, bool poweron_sig, bool crc_ok);

bool cfg_validate(const Config& c);
float weather_ff(const Config& c, float t_out, bool out_valid);

struct ControlIn {
  uint32_t now_ms = 0;
  bool mains = true;
  bool boiler_valid = false, supply_valid = false, return_valid = false;
  bool out_valid = false, room_valid = false;
  float t_boiler = 0, t_supply = 0, t_return = 0, t_out = 0, t_room = 0;
  bool boiler_failed = false;
  bool diag_available = false, diag_flame = false, diag_welded = false, diag_degraded = false;
  bool heartbeat_alive = true;
};

struct ControlOut {
  bool gas = false, pump = false;
  float target = 55, trim = 0;
  FsmState fsm = FsmState::BOOT;
  Mode mode = Mode::AUTO;
  uint32_t permit = 0, faults = 0;
  uint32_t gas_cycles = 0, pump_cycles = 0;
  uint64_t gas_ms = 0, pump_ms = 0;
  uint32_t maint_left_s = 0;
  bool cfg_dirty = false;
};

struct ResourceCounters {
  uint32_t gas_cyc = 0, pump_cyc = 0;
  uint64_t gas_ms = 0, pump_ms = 0;
};

class Controller {
public:
  void begin(const Config& c, uint32_t now_ms);
  ControlOut step(const Config& c, const ControlIn& in);
  uint32_t ack(const Config& c, const ControlIn& in);
  void latch(uint32_t bits) { fr_.latch(bits); }
  void set_live(uint32_t bits, bool on) { fr_.set_live(bits, on); }
  void external_gas_off(uint32_t now_ms);
  void monitor_gas_off(uint32_t now_ms);
  void force_off(uint32_t now_ms);
  void reconfigure(const Config& c);
  uint32_t faults() const { return fr_.active(); }
  bool gas_on() const { return guard_.on; }
  void set_mode(Mode m) { mode_ = m; cfg_mode_seen_ = m; }

  // Наработка реле: переживает перезагрузку через NVS.
  ResourceCounters resource() const { return {gas_cyc_, pump_cyc_, gas_ms_, pump_ms_}; }
  void resource_restore(const ResourceCounters& r) {
    gas_cyc_ = r.gas_cyc; pump_cyc_ = r.pump_cyc;
    gas_ms_ = r.gas_ms;   pump_ms_ = r.pump_ms;
  }

private:
  PiController pi_;
  RelayGuard guard_;
  Fsm fsm_;
  FaultReg fr_;
  Mode mode_ = Mode::AUTO, cfg_mode_seen_ = Mode::AUTO;
  uint32_t gas_on_ms_ = 0, pump_on_ms_ = 0, last_ex_ = 0, maint_since_ = 0;
  uint32_t cross_since_ = 0, flow_since_ = 0, noflame_since_ = 0;
  uint32_t rate_ms_ = 0, pi_last_ = 0, acc_ms_ = 0;
  uint32_t below_since_ = 0, exercise_until_ = 0;
  float rate_prev_ = 0, ne_ref_ = 0, last_target_ = 55;
  bool ne_armed_ = false, pump_prev_ = false;
  uint32_t gas_cyc_ = 0, pump_cyc_ = 0;
  uint64_t gas_ms_ = 0, pump_ms_ = 0;
  bool cfg_dirty_ = false;
};

} // namespace heat