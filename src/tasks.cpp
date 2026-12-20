#include "tasks.h"
#include "hal.h"
#include <Preferences.h>
#include <esp_task_wdt.h>
#include "../lib/control_core/core_cfg_map.h"

heat::Config g_cfg;
TaskHandle_t g_ctrl_handle=nullptr, g_safe_handle=nullptr, g_sens_handle=nullptr,
             g_diag_handle=nullptr, g_sd_handle=nullptr;

static heat::PiController s_pi;
static heat::RelayGuard s_guard;
static heat::Fsm s_fsm;
static heat::FaultReg s_fr;
static portMUX_TYPE f_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE st_mux = portMUX_INITIALIZER_UNLOCKED;
static StateSnapshot st;

static uint32_t s_gas_on_ms=0, s_pump_on_ms=0, s_last_ex_ms=0;
static float s_ne_ref=0; static bool s_ne_armed=false;
static uint32_t s_cross_since=0, s_flow_since=0, s_noflame_since=0;
static float s_rate_prev=0; static uint32_t s_rate_ms=0;
static float s_last_target=55;
static uint32_t s_cfg_ver=1; static bool s_cfg_ver_bad=false;

static portMUX_TYPE r_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_gas_cyc=0, s_pump_cyc=0;
static uint64_t s_gas_ms_tot=0, s_pump_ms_tot=0;
static uint32_t s_last_acc_ms=0;
static uint32_t s_maint_since=0;
static bool s_cfg_dirty=false;
static const uint32_t MAINT_TIMEOUT_MS = 1800000UL;   // 30 мин, SAF-10

void res_load() {
  Preferences p; p.begin("res", true);
  s_gas_cyc  = p.getUInt("gas_cyc", 0);
  s_pump_cyc = p.getUInt("pump_cyc", 0);
  s_gas_ms_tot  = (uint64_t)p.getUInt("gas_s", 0)  * 1000ULL;
  s_pump_ms_tot = (uint64_t)p.getUInt("pump_s", 0) * 1000ULL;
  p.end();
}
void res_save() {
  uint32_t gc, pc, gs, ps;
  portENTER_CRITICAL(&r_mux);
  gc = s_gas_cyc; pc = s_pump_cyc;
  gs = (uint32_t)(s_gas_ms_tot / 1000); ps = (uint32_t)(s_pump_ms_tot / 1000);
  portEXIT_CRITICAL(&r_mux);
  hal_flash_lock();
  Preferences p; p.begin("res", false);
  p.putUInt("gas_cyc", gc); p.putUInt("pump_cyc", pc);
  p.putUInt("gas_s", gs);   p.putUInt("pump_s", ps);
  p.end();
  hal_flash_unlock();
}
bool cfg_take_dirty() { bool d = s_cfg_dirty; s_cfg_dirty = false; return d; }

// ---------- Конфиг: маппинг из core_cfg_map.h (генерируется из схемы) ----------
static void cfg_rw(bool save) {
  auto one = [&](const char* ns, auto fn) { Preferences p; p.begin(ns, !save); fn(p); p.end(); };
#define LD_F(j,ns,k,f,d) one(ns,[&](Preferences&p){ g_cfg.f = p.getFloat(k,d); });
#define LD_U(j,ns,k,f,d) one(ns,[&](Preferences&p){ g_cfg.f = p.getUInt(k,d); });
#define LD_C(j,ns,k,f,d) one(ns,[&](Preferences&p){ g_cfg.f = p.getUChar(k,d); });
#define LD_B(j,ns,k,f,d) one(ns,[&](Preferences&p){ g_cfg.f = p.getBool(k,d); });
#define LD_E(j,ns,k,f,d) one(ns,[&](Preferences&p){ g_cfg.f = (decltype(g_cfg.f))p.getUChar(k,d); });
#define SV_F(j,ns,k,f,d) one(ns,[&](Preferences&p){ p.putFloat(k,g_cfg.f); });
#define SV_U(j,ns,k,f,d) one(ns,[&](Preferences&p){ p.putUInt(k,g_cfg.f); });
#define SV_C(j,ns,k,f,d) one(ns,[&](Preferences&p){ p.putUChar(k,g_cfg.f); });
#define SV_B(j,ns,k,f,d) one(ns,[&](Preferences&p){ p.putBool(k,g_cfg.f); });
#define SV_E(j,ns,k,f,d) one(ns,[&](Preferences&p){ p.putUChar(k,(uint8_t)g_cfg.f); });
  if (save) { HEAT_CFG_F(SV_F) HEAT_CFG_U(SV_U) HEAT_CFG_C(SV_C) HEAT_CFG_B(SV_B) HEAT_CFG_E(SV_E) }
  else      { HEAT_CFG_F(LD_F) HEAT_CFG_U(LD_U) HEAT_CFG_C(LD_C) HEAT_CFG_B(LD_B) HEAT_CFG_E(LD_E) }
#undef LD_F
#undef LD_U
#undef LD_C
#undef LD_B
#undef LD_E
#undef SV_F
#undef SV_U
#undef SV_C
#undef SV_B
#undef SV_E
  one("sys", [&](Preferences&p){
    if (save) p.putUInt("cfgver", HEAT_CFG_VERSION);
    else { s_cfg_ver = p.getUInt("cfgver", HEAT_CFG_VERSION); s_cfg_ver_bad = (s_cfg_ver != HEAT_CFG_VERSION); }
  });
}

void cfg_load() {
  s_cfg_ver_bad = false;
  cfg_rw(false);
  if (s_cfg_ver_bad || !heat::cfg_validate(g_cfg)) {
    g_cfg = heat::Config{};
    portENTER_CRITICAL(&f_mux); s_fr.set_live(heat::F_CONFIG, true); portEXIT_CRITICAL(&f_mux);
    Serial.printf("[CFG] invalid (ver=%lu) -> defaults, E_CONFIG_CORRUPT\n", (unsigned long)s_cfg_ver);
    cfg_save();
  }
  { Preferences p; p.begin("room", false); if (p.isKey("fb")) p.remove("fb"); p.end(); }
  s_pi.kp=g_cfg.pi_kp; s_pi.ti=g_cfg.pi_ti; s_pi.db=g_cfg.pi_db;
  s_pi.out_min=-g_cfg.pi_trim; s_pi.out_max=g_cfg.pi_trim; s_pi.reset(0);
    SensorsCfg sc;
  sc.period_ms = g_cfg.ow_period * 1000;
  sc.retry = g_cfg.ow_retry;
  sc.fail_tries = g_cfg.boiler_fail_tries;
  sc.stuck_ms = g_cfg.stuck_timeout * 1000;
  sensors_configure(sc);

  DiagCfg dc;
  dc.v_closed_max = g_cfg.v_closed_max;
  dc.v_open_min   = g_cfg.v_open_min;
  dc.emf_min      = g_cfg.emf_min;
  dc.contact_base = g_cfg.contact_base;
  dc.contact_warn_x = g_cfg.contact_warn_x;
  diag_configure(dc);
}
void cfg_save() { cfg_rw(true); }
void cfg_factory_reset() {
  const char* ns[] = {"ctrl","room","cool","inner","relay","pump","wx","frost",
                      "sens","cross","flow","diag","sys","res"};
  for (auto n : ns) { Preferences p; p.begin(n,false); p.clear(); p.end(); }
  portENTER_CRITICAL(&r_mux);
  s_gas_cyc = s_pump_cyc = 0; s_gas_ms_tot = s_pump_ms_tot = 0;
  portEXIT_CRITICAL(&r_mux);
  g_cfg = heat::Config{}; cfg_save();
  Serial.println("[CFG] factory reset");
}

StateSnapshot state_get() { StateSnapshot s; portENTER_CRITICAL(&st_mux); s=st; portEXIT_CRITICAL(&st_mux); return s; }
static void publish(const StateSnapshot& s) { portENTER_CRITICAL(&st_mux); st=s; portEXIT_CRITICAL(&st_mux); }
static uint32_t faults_active() { uint32_t f; portENTER_CRITICAL(&f_mux); f=s_fr.active(); portEXIT_CRITICAL(&f_mux); return f; }

uint32_t faults_ack() {
  SensorSnapshot ss = sensors_get(); DiagSnapshot d = diag_get();
  uint32_t clearable = 0;
  if (ss.boiler_valid && ss.t_boiler < g_cfg.cool_alarm_clr) clearable |= heat::F_OVERTEMP;
  if (ss.boiler_valid && !ss.boiler_failed)                  clearable |= heat::F_SENSOR_BOILER;
  if (!(ss.supply_valid && ss.boiler_valid && ss.t_supply - ss.t_boiler > g_cfg.cross_dT)) clearable |= heat::F_CROSSCHECK;
  if (!(ss.supply_valid && ss.return_valid && ss.t_supply - ss.t_return > g_cfg.flow_dt_high)) clearable |= heat::F_NO_FLOW;
  if (ss.boiler_valid && (!d.available || !d.welded))        clearable |= heat::F_RELAY_WELDED | heat::F_RELAY_NO_EFFECT;
  portENTER_CRITICAL(&f_mux); uint32_t c = s_fr.ack(clearable); portEXIT_CRITICAL(&f_mux);
  Serial.printf("[ACK] cleared=0x%08lX remain=0x%08lX\n", (unsigned long)c, (unsigned long)faults_active());
  return c;
}

static bool mode_allows_heat(heat::Mode m) { return m==heat::Mode::AUTO || m==heat::Mode::MANUAL; }

static void update_faults(const SensorSnapshot& ss, const DiagSnapshot& d, uint32_t now, bool gas_on) {
  portENTER_CRITICAL(&f_mux);
  s_fr.set_live(heat::F_CONTACT_DEGRADED, d.available && d.degraded);
  s_fr.set_live(heat::F_ROOM_ALL_LOST, g_cfg.source==heat::Source::ROOM && !ss.room_valid);
  s_fr.set_live(heat::F_DIAG_ABSENT, g_cfg.diag_required && !d.available);
  if (gas_on && d.available && !d.flame) {
    if (!s_noflame_since) s_noflame_since = now;
    s_fr.set_live(heat::F_NO_FLAME, now - s_noflame_since >= g_cfg.emf_delay*1000);
  } else { s_noflame_since = 0; s_fr.set_live(heat::F_NO_FLAME, false); }
  if (ss.boiler_valid && ss.t_boiler >= g_cfg.cool_alarm) s_fr.latch(heat::F_OVERTEMP);
  if (ss.boiler_failed) s_fr.latch(heat::F_SENSOR_BOILER);
  if (d.available && d.welded) s_fr.latch(heat::F_RELAY_WELDED);
  portEXIT_CRITICAL(&f_mux);

  if (ss.boiler_valid && ss.supply_valid && ss.t_supply - ss.t_boiler > g_cfg.cross_dT) {
    if (!s_cross_since) s_cross_since = now;
    if (now - s_cross_since >= g_cfg.cross_delay*1000) { portENTER_CRITICAL(&f_mux); s_fr.latch(heat::F_CROSSCHECK); portEXIT_CRITICAL(&f_mux); }
  } else s_cross_since = 0;

  bool settled = s_pump_on_ms && (now - s_pump_on_ms >= g_cfg.settle_pump*1000) &&
                 s_gas_on_ms  && (now - s_gas_on_ms  >= g_cfg.settle_burn*1000);
  if (settled && ss.supply_valid && ss.return_valid) {
    float dT = ss.t_supply - ss.t_return;
    float rate = 0;
    if (s_rate_ms && now > s_rate_ms) rate = (ss.t_supply - s_rate_prev) / ((now - s_rate_ms)/60000.0f);
    bool bad = (dT > g_cfg.flow_dt_high) || (rate > g_cfg.flow_rate) || (dT < g_cfg.flow_dt_low);
    if (bad) { if (!s_flow_since) s_flow_since = now;
      if (now - s_flow_since >= 30000) { portENTER_CRITICAL(&f_mux); s_fr.latch(heat::F_NO_FLOW); portEXIT_CRITICAL(&f_mux); }
    } else s_flow_since = 0;
  } else s_flow_since = 0;
  s_rate_prev = ss.t_supply; s_rate_ms = now;

  if (gas_on) {
    if (!s_ne_armed) { s_ne_armed = true; s_ne_ref = ss.t_boiler; }
    if (s_gas_on_ms && now - s_gas_on_ms >= g_cfg.ne_t*1000 && ss.boiler_valid &&
        (ss.t_boiler - s_ne_ref) < g_cfg.ne_dT) {
      portENTER_CRITICAL(&f_mux); s_fr.latch(heat::F_RELAY_NO_EFFECT); portEXIT_CRITICAL(&f_mux);
    }
  } else s_ne_armed = false;
}

void control_task(void*) {
  esp_task_wdt_add(nullptr);
  uint8_t tick = 0; uint32_t pi_last = 0;
  for (;;) {
    uint32_t now = millis();
    hal_tick_100ms();
    hal_wdt_reset();
    SensorSnapshot ss = sensors_get(); DiagSnapshot d = diag_get();
    bool mains = hal_mains_present();
    update_faults(ss, d, now, s_guard.on);
    uint32_t fact = faults_active();

    if (++tick >= 10) {
      
      // Таймаут обслуживания (SAF-10)
      if (g_cfg.mode == heat::Mode::MAINT) {
        if (!s_maint_since) s_maint_since = now;
        if (now - s_maint_since >= MAINT_TIMEOUT_MS) {
          g_cfg.mode = heat::Mode::AUTO; s_maint_since = 0; s_cfg_dirty = true;
          Serial.println("[MAINT] timeout 30 min -> AUTO");
        }
      } else s_maint_since = 0;

      // Наработка реле
      if (s_last_acc_ms) {
        uint32_t dms = now - s_last_acc_ms;
        portENTER_CRITICAL(&r_mux);
        if (s_guard.on)     s_gas_ms_tot  += dms;
        if (s_fsm.pump_on()) s_pump_ms_tot += dms;
        portEXIT_CRITICAL(&r_mux);
      }
      s_last_acc_ms = now;
      bool frost = g_cfg.frost_en && ((ss.room_valid && ss.t_room < g_cfg.frost_on) ||
                                     (!ss.room_valid && ss.supply_valid && ss.t_supply < 10));
      float ff = heat::weather_ff(g_cfg, ss.t_out, ss.out_valid);
      bool inhibit = heat::heat_inhibited(fact);
      float target = s_last_target;

      if (g_cfg.source == heat::Source::ROOM && ss.room_valid) {
        if (now - pi_last >= g_cfg.pi_sample*1000) { pi_last = now; s_pi.step(g_cfg.room_sp, ss.t_room, now, inhibit); }
        target = ff + s_pi.out;
      } else if (g_cfg.source == heat::Source::ROOM && !ss.room_valid) {
        switch (g_cfg.room_fallback) {
          case heat::RoomFallback::COOLANT_FIXED: target = g_cfg.cool_sp; break;
          case heat::RoomFallback::STOP:          target = g_cfg.cool_min; break;
          case heat::RoomFallback::LAST:          target = s_last_target; break;
        }
      } else target = g_cfg.cool_sp;

      if (frost) target = g_cfg.frost_target;
      if (target < g_cfg.cool_min) target = g_cfg.cool_min;
      if (target > g_cfg.cool_max) target = g_cfg.cool_max;
      s_last_target = target;

      bool demand = ss.boiler_valid && heat::hyst_heat(s_guard.on, ss.t_boiler, target, g_cfg.cool_hyst);
      if (g_cfg.source==heat::Source::ROOM && !ss.room_valid &&
          g_cfg.room_fallback==heat::RoomFallback::STOP) demand = false;

      heat::PermitIn pin;
      pin.latched_fault = inhibit;
      pin.mains_present = mains;
      pin.boiler_valid = ss.boiler_valid;
      pin.t_boiler = ss.t_boiler; pin.cool_alarm = g_cfg.cool_alarm;
      pin.crosscheck_fault = (fact & heat::F_CROSSCHECK) != 0;
      pin.flow_fault = (fact & heat::F_NO_FLOW) != 0;
      pin.relay_welded = (fact & heat::F_RELAY_WELDED) != 0;
      pin.pump_running = s_fsm.pump_on();
      pin.pump_required = true;
      pin.mode_allows_heat = mode_allows_heat(g_cfg.mode) || frost;
      pin.demand = demand;
      pin.min_off_elapsed = s_guard.can_on(now, g_cfg);
      pin.starts_ok = s_guard.starts_last_hour(now) < g_cfg.max_starts_h;
      pin.heartbeat_alive = hal_beat_age_ms() < 500;

      uint32_t pm = heat::permit_mask(pin);
      uint32_t sm = pm & heat::SAFETY_BITS;
      bool permit = (pm == 0);

      heat::FsmIn fi;
      fi.selftest_ok = ss.boiler_valid && mains && !inhibit;
      fi.fault_latched = inhibit;
      fi.mains = mains;
      fi.maint_req = (g_cfg.mode == heat::Mode::MAINT);
      fi.demand = demand; fi.frost = frost;
      fi.mode_off_summer = (g_cfg.mode==heat::Mode::OFF || g_cfg.mode==heat::Mode::SUMMER) && !frost;
      fi.safety_ok = (sm == 0);
      fi.exercise_req = !demand && (now - s_last_ex_ms > g_cfg.pump_ex_d*86400000UL);
      if (fi.exercise_req) s_last_ex_ms = now;
      s_fsm.step(fi, g_cfg, now);

      bool pump_cmd = s_fsm.pump_on();
      if (pump_cmd && !s_pump_on_ms) s_pump_on_ms = now;
      if (!pump_cmd) s_pump_on_ms = 0;
      static bool s_pump_prev = false;
      if (pump_cmd && !s_pump_prev) { portENTER_CRITICAL(&r_mux); s_pump_cyc++; portEXIT_CRITICAL(&r_mux); }
      s_pump_prev = pump_cmd;
      hal_pump(pump_cmd);

      bool gas_want = s_fsm.gas_on() && permit;
      if (gas_want && !s_guard.on) {
        if (s_guard.can_on(now, g_cfg)) {
          hal_gas(true); s_guard.set(true, now); s_gas_on_ms = now;
          portENTER_CRITICAL(&r_mux); s_gas_cyc++; portEXIT_CRITICAL(&r_mux);
        }
      } else if (!gas_want && s_guard.on) {
        bool emergency = (sm != 0);
        if (emergency || s_guard.can_off(now, g_cfg)) { hal_gas(false); s_guard.set(false, now); s_gas_on_ms = 0; }
      }
      diag_set_gas_cmd(s_guard.on);
      sensors_notify_gas(s_guard.on);

      StateSnapshot o;
      o.fsm=s_fsm.st; o.t_boiler=ss.t_boiler; o.t_supply=ss.t_supply; o.t_return=ss.t_return;
      o.t_out=ss.t_out; o.t_room=ss.t_room; o.cool_target=target; o.pi_trim=s_pi.out;
      o.emf_mv=d.emf_mv; o.v_contact_mv=d.v_contact_mv; o.diag_available=d.available; o.flame=d.flame;
      o.gas=s_guard.on; o.pump=pump_cmd; o.mains=mains; o.permit=permit; o.permit_mask=pm; o.faults=fact;
      portENTER_CRITICAL(&r_mux);
      o.gas_cycles = s_gas_cyc; o.pump_cycles = s_pump_cyc;
      o.gas_hours  = (float)(s_gas_ms_tot  / 3600000.0);
      o.pump_hours = (float)(s_pump_ms_tot / 3600000.0);
      portEXIT_CRITICAL(&r_mux);
      o.maint_left_s = s_maint_since ? (MAINT_TIMEOUT_MS - (now - s_maint_since)) / 1000 : 0;
      publish(o);
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void safety_task(void*) {
  esp_task_wdt_add(nullptr);
  uint8_t mismatch = 0;
  for (;;) {
    bool hb = hal_beat_age_ms() < 500;
    if (!hb) { portENTER_CRITICAL(&f_mux); s_fr.latch(heat::F_HEARTBEAT); portEXIT_CRITICAL(&f_mux); }
    if (hal_gas_read()) {
      SensorSnapshot ss = sensors_get();
      uint32_t fact = faults_active();
      bool safe = ss.boiler_valid && hal_mains_present() &&
                  ss.t_boiler < g_cfg.cool_alarm && !heat::heat_inhibited(fact) && hb;
      if (!safe) {
        hal_gas(false);
        portENTER_CRITICAL(&f_mux); s_fr.latch(heat::F_SAFETY_MISMATCH); portEXIT_CRITICAL(&f_mux);
        if (++mismatch >= 3) hal_hb_enable(false);
      } else mismatch = 0;
    } else mismatch = 0;
    hal_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}