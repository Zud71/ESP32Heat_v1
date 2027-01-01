#include "tasks.h"
#include "hal.h"
#include "sensor_map.h"
#include <Preferences.h>
#include <esp_task_wdt.h>
#include "../lib/control_core/core_cfg_map.h"

heat::Config g_cfg;
TaskHandle_t g_ctrl_handle=nullptr, g_safe_handle=nullptr, g_sens_handle=nullptr,
             g_diag_handle=nullptr, g_sd_handle=nullptr;

static heat::Controller s_ctrl;
static heat::Override s_override;
static heat::ControlCommand s_pending_cmd;
static portMUX_TYPE cmd_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE st_mux = portMUX_INITIALIZER_UNLOCKED;
static StateSnapshot st;
static uint32_t s_cfg_ver = 1;
static bool s_cfg_ver_bad = false;
static bool s_cfg_dirty = false;

void control_enqueue(const heat::ControlCommand& cmd) {
  portENTER_CRITICAL(&cmd_mux);
  s_pending_cmd = cmd;
  portEXIT_CRITICAL(&cmd_mux);
}

// ---------- Конфиг ----------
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

void cfg_reconfigure() {
  s_ctrl.reconfigure(g_cfg);

  SensorsCfg sc;
  sc.period_ms = g_cfg.ow_period * 1000;
  sc.retry = g_cfg.ow_retry;
  sc.fail_tries = g_cfg.boiler_fail_tries;
  sc.stuck_ms = g_cfg.stuck_timeout * 1000;
  sc.room_outlier = 3.0f;
  sc.stale_ha_ms  = 21600000UL;
  sc.stale_out_ms = 21600000UL;
  {
    Preferences p;
    p.begin("room", true);
    if (p.isKey("outlier")) sc.room_outlier = p.getFloat("outlier", 3.0f);
    p.end();
    p.begin("sens", true);
    sc.stale_ha_ms  = p.getUInt("stale_ha", 21600) * 1000UL;
    sc.stale_out_ms = p.getUInt("stale_out", 21600) * 1000UL;
    p.end();
  }
  sensors_configure(sc);

  DiagCfg dc;
  dc.emf_min = g_cfg.emf_min;
  diag_configure(dc);
}


static void nvs_del(const char* ns, const char* key) {
  Preferences p; p.begin(ns, false);
  if (p.isKey(key)) p.remove(key);   // без isKey ядро пишет [E] NOT_FOUND
  p.end();
}

void cfg_load() {
  s_cfg_ver_bad = false;
  bool was_reset = false;

  {
    Preferences p;
    p.begin("sys", false);
    bool virgin = !p.isKey("cfgver");
    p.end();
    if (virgin) {
      Serial.println("[CFG] чистая NVS -> записываю дефолты");
      g_cfg = heat::Config{};
      cfg_save();
    }
  }

  cfg_rw(false);
  if (s_cfg_ver_bad || !heat::cfg_validate(g_cfg)) {
    g_cfg = heat::Config{};
    Serial.printf("[CFG] invalid (ver=%lu) -> defaults\n", (unsigned long)s_cfg_ver);
    cfg_save();
    was_reset = true;
  }

  nvs_del("room", "fb");
  nvs_del("room", "hyst");
  if (was_reset) {
    { Preferences p; p.begin("inner", false); p.clear(); p.end(); }
    nvs_del("cool", "min_always");
    nvs_del("wx", "tau");
    nvs_del("wx", "stale");
    nvs_del("wx", "sp_hyst");
    nvs_del("sens", "stale_room");
    nvs_del("diag", "v_cl_max");
    nvs_del("diag", "v_open_min");
    nvs_del("diag", "cnt_base");
    nvs_del("diag", "cnt_warn_x");
    Serial.println("[CFG] удалённые ключи вычищены из NVS");
  }

  s_ctrl.begin(g_cfg, millis());
  cfg_reconfigure();
  s_ctrl.set_live(heat::F_CONFIG, was_reset);
}


void cfg_save() { cfg_rw(true); }
void cfg_request_save() { s_cfg_dirty = true; }

void cfg_factory_reset() {
  const char* ns[] = {"ctrl","room","cool","inner","relay","pump","wx","frost",
                      "sens","cross","flow","diag","net","sys","res"};
  for (auto n : ns) { Preferences p; p.begin(n,false); p.clear(); p.end(); }
  g_cfg = heat::Config{};
  cfg_save();
  s_ctrl.begin(g_cfg, millis());
  cfg_reconfigure();
  s_ctrl.set_live(heat::F_CONFIG, false);
  res_load();
  s_override = heat::Override{};
  sensor_map_clear();
  Serial.println("[CFG] factory reset (включая настройки сети)");
}

bool cfg_take_dirty() { bool d = s_cfg_dirty; s_cfg_dirty = false; return d; }

void res_load() {
  heat::ResourceCounters r;
  Preferences p; p.begin("res", true);
  r.gas_cyc  = p.getUInt("gc", 0);
  r.pump_cyc = p.getUInt("pc", 0);
  r.gas_ms   = p.getULong64("gm", 0);
  r.pump_ms  = p.getULong64("pm", 0);
  p.end();
  s_ctrl.resource_restore(r);
  {
    Preferences p2; p2.begin("res", true);
    if (p2.isKey("pi_integ")) s_ctrl.pi_restore(p2.getFloat("pi_integ", 0.0f));
    p2.end();
  }
  Serial.printf("[RES] газ %lu пусков / %.1f ч, насос %lu / %.1f ч\n",
                (unsigned long)r.gas_cyc, (double)(r.gas_ms / 3600000.0),
                (unsigned long)r.pump_cyc, (double)(r.pump_ms / 3600000.0));
}

void res_save() {
  StateSnapshot s = state_get();
  static uint32_t last_gc = 0xFFFFFFFFUL, last_pc = 0xFFFFFFFFUL;
  static uint64_t last_gm = 0, last_pm = 0;
  static float last_pi = NAN;
  float pi_integ = s_ctrl.pi_integ();

  bool changed = (s.gas_cycles != last_gc || s.pump_cycles != last_pc ||
                  s.gas_ms != last_gm || s.pump_ms != last_pm ||
                  pi_integ != last_pi);
  if (!changed) return;

  last_gc = s.gas_cycles; last_pc = s.pump_cycles;
  last_gm = s.gas_ms;     last_pm = s.pump_ms;
  last_pi = pi_integ;

  Preferences p; p.begin("res", false);
  p.putUInt("gc", s.gas_cycles);
  p.putUInt("pc", s.pump_cycles);
  p.putULong64("gm", s.gas_ms);
  p.putULong64("pm", s.pump_ms);
  p.putFloat("pi_integ", pi_integ);
  p.end();
}

StateSnapshot state_get() { StateSnapshot s; portENTER_CRITICAL(&st_mux); s=st; portEXIT_CRITICAL(&st_mux); return s; }
static void publish(const StateSnapshot& s) { portENTER_CRITICAL(&st_mux); st=s; portEXIT_CRITICAL(&st_mux); }

uint32_t faults_ack() {
  SensorSnapshot ss = sensors_get(); DiagSnapshot d = diag_get();
  heat::ControlIn in;
  in.now_ms = millis();
  in.mains = hal_mains_present();
  in.heartbeat_alive = hal_beat_age_ms() < 500;
  in.boiler_valid = ss.boiler_valid; in.supply_valid = ss.supply_valid; in.return_valid = ss.return_valid;
  in.t_boiler = ss.t_boiler; in.t_supply = ss.t_supply; in.t_return = ss.t_return;
  in.boiler_failed = ss.boiler_failed;
  in.diag_available = d.available; in.diag_welded = d.welded;
  uint32_t c = s_ctrl.ack(g_cfg, in);
  Serial.printf("[ACK] cleared=0x%08lX remain=0x%08lX\n",
                (unsigned long)c, (unsigned long)s_ctrl.faults());
  return c;
}

static heat::ControlIn make_input(const SensorSnapshot& ss, const DiagSnapshot& d, bool mains, uint32_t now) {
  heat::ControlIn in;
  in.now_ms = now;
  in.mains = mains;
  in.boiler_valid = ss.boiler_valid; in.supply_valid = ss.supply_valid;
  in.return_valid = ss.return_valid; in.out_valid = ss.out_valid; in.room_valid = ss.room_valid;
  in.t_boiler = ss.t_boiler; in.t_supply = ss.t_supply; in.t_return = ss.t_return;
  in.t_out = ss.t_out; in.t_room = ss.t_room;
  in.boiler_failed = ss.boiler_failed;
  in.diag_available = d.available; in.diag_flame = d.flame;
  in.diag_welded = d.welded; in.diag_degraded = d.degraded;
  in.heartbeat_alive = hal_beat_age_ms() < 500;
  return in;
}

static RelayTestState& rts() { static RelayTestState s; return s; }

bool relay_test_start(RelayTarget t, uint32_t duration_ms, const char** err) {
  *err = nullptr;
  StateSnapshot s = state_get();
  if (t == RelayTarget::NONE)                 *err = "E_BAD_TARGET";
  else if (s.mode != heat::Mode::MAINT)       *err = "E_NOT_MAINT";
  else if (s.faults & TEST_BLOCK_MASK)        *err = "E_FAULT_ACTIVE";
  else if (hal_beat_age_ms() >= 500)          *err = "E_HEARTBEAT";
  if (*err) {
    strncpy(rts().err, *err, sizeof(rts().err) - 1);
    rts().err[sizeof(rts().err) - 1] = 0;
    return false;
  }
  const uint32_t cap = (t == RelayTarget::GAS) ? 5000UL : 30000UL;
  uint32_t ms = duration_ms;
  if (ms == 0 || ms > cap) ms = cap;
  rts().target = t;
  rts().until_ms = millis() + ms;
  rts().err[0] = 0;
  Serial.printf("[TEST] %s ON %lu ms (cap %lu)\n",
                t == RelayTarget::GAS ? "GAS+PUMP" : "PUMP",
                (unsigned long)ms, (unsigned long)cap);
  return true;
}

void relay_test_stop() {
  if (rts().target != RelayTarget::NONE) Serial.println("[TEST] OFF");
  rts().target = RelayTarget::NONE;
  rts().until_ms = 0;
}

RelayTestState relay_test_state() { return rts(); }

void control_task(void*) {
  esp_task_wdt_add(nullptr);
  uint8_t tick = 0;
  for (;;) {
    uint32_t now = millis();
    hal_tick_100ms();
    hal_wdt_reset();

    if (++tick >= 10) {
      tick = 0;

      {
        heat::ControlCommand cmd;
        portENTER_CRITICAL(&cmd_mux);
        cmd = s_pending_cmd;
        s_pending_cmd.type = heat::CmdType::NONE;
        portEXIT_CRITICAL(&cmd_mux);
        if (cmd.type != heat::CmdType::NONE) {
          if (cmd.type == heat::CmdType::STOP) s_ctrl.force_off(now);
          s_override = heat::apply_command(s_override, cmd, now);
          // Постоянные уставки (без таймаута) сохраняем в конфиг,
          // чтобы они пережили перезагрузку.
          if (cmd.type == heat::CmdType::SET && cmd.ttl_ms == 0) {
            bool dirty = false;
            if (cmd.ov.has_room_sp) { g_cfg.room_sp = cmd.ov.room_sp; dirty = true; }
            if (cmd.ov.has_cool_sp) { g_cfg.cool_sp = cmd.ov.cool_sp; dirty = true; }
            if (dirty) cfg_request_save();
          }
        }
      }
      if (s_override.expired(now)) s_override = heat::Override{};

      heat::Config eff = g_cfg;
      heat::apply_override(eff, s_override);

      SensorSnapshot ss = sensors_get();
      DiagSnapshot d = diag_get();
      heat::ControlIn in = make_input(ss, d, hal_mains_present(), now);
      heat::ControlOut o = s_ctrl.step(eff, in);

      if (o.cfg_dirty) { g_cfg.mode = o.mode; s_cfg_dirty = true; }

      RelayTestState rt = relay_test_state();
      bool testing = (rt.target != RelayTarget::NONE);
      if (testing && (eff.mode != heat::Mode::MAINT || (int32_t)(now - rt.until_ms) >= 0)) {
        relay_test_stop();
        testing = false;
      }
      bool gas_out  = testing ? (rt.target == RelayTarget::GAS) : o.gas;
      bool pump_out = testing ? true : o.pump;

      hal_pump(pump_out);
      hal_gas(gas_out);
      diag_set_gas_cmd(gas_out);
      sensors_notify_gas(gas_out);

      StateSnapshot s;
      s.fsm = o.fsm;
      s.t_boiler = ss.t_boiler; s.t_supply = ss.t_supply; s.t_return = ss.t_return;
      s.t_out = ss.t_out; s.t_room = ss.t_room;
      s.cool_target = o.target; s.pi_trim = o.trim;
      s.emf_mv = d.emf_mv; s.v_contact_mv = d.v_contact_mv;
      s.diag_available = d.available; s.flame = d.flame;
      s.gas = gas_out; s.pump = pump_out; s.mains = in.mains;
      s.permit = (o.permit == 0); s.permit_mask = o.permit; s.faults = o.faults;
      s.gas_cycles = o.gas_cycles; s.pump_cycles = o.pump_cycles;
      s.gas_ms = o.gas_ms; s.pump_ms = o.pump_ms;
      s.gas_hours = (float)(o.gas_ms / 3600000.0);
      s.pump_hours = (float)(o.pump_ms / 3600000.0);
      s.maint_left_s = o.maint_left_s;
      s.mode = eff.mode;
      s.room_setpoint = eff.room_sp;
      s.cool_setpoint = eff.cool_sp;
      s.override_active = s_override.active;
      s.override_left_s = (s_override.active && s_override.expires_ms)
                          ? (s_override.expires_ms - now) / 1000 : 0;
      s.test_active = testing;
      publish(s);
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void safety_task(void*) {
  esp_task_wdt_add(nullptr);
  uint8_t disobey = 0;
  for (;;) {
    uint32_t now = millis();
    bool hb = hal_beat_age_ms() < 500;
    if (!hb) s_ctrl.latch(heat::F_HEARTBEAT);

    if (hal_gas_read()) {
      SensorSnapshot ss = sensors_get();
      bool testing = (relay_test_state().target == RelayTarget::GAS);
      bool commanded = s_ctrl.gas_on() || testing;
      bool safe;
      if (testing) {
        safe = !(s_ctrl.faults() & TEST_BLOCK_MASK) && hb &&
               (!ss.boiler_valid || ss.t_boiler < g_cfg.cool_alarm);
      } else {
        safe = ss.boiler_valid && hal_mains_present() &&
               ss.t_boiler < g_cfg.cool_alarm &&
               !heat::heat_inhibited(s_ctrl.faults()) && hb;
      }

      if (!commanded) {
        // Реле замкнуто вопреки снятой команде — неповиновение железа.
        // Гасим сразу, latch ставим только после 3 подряд подтверждений,
        // чтобы не поймать микроокно между решением контроллера и записью пина.
        hal_gas(false);
        if (++disobey >= 3) { s_ctrl.external_gas_off(now); disobey = 0; }
      } else {
        disobey = 0;
        if (!safe) {
          // Штатное снятие по условию безопасности: гасим и синхронизируем
          // контроллер, но latch НЕ ставим — это не отказ железа.
          hal_gas(false);
          s_ctrl.monitor_gas_off(now);
        }
      }
    } else {
      disobey = 0;
    }
    hal_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}