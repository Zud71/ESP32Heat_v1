#include <Arduino.h>
#include "hal.h"
#include "sensors.h"
#include "diag.h"
#include "tasks.h"
#include "storage_sd.h"
#include "net_mgr.h"
#include "http_server.h"
#include "ota_mgr.h"
#include "../lib/control_core/core_cfg_map.h"
#include "sensor_map.h"
#include "mqtt_mgr.h"

static TaskHandle_t s_net_handle = nullptr;
static TaskHandle_t s_mqtt_handle = nullptr;

struct AlarmSt { uint32_t last_faults=0; bool acked=false; uint32_t next_ms=0; uint8_t phase=0; uint32_t ph_ms=0; };
static AlarmSt& al() { static AlarmSt s; return s; }
static void alarm_ack() { al().acked = true; }
static void console_redraw();   // определение ниже, до console_exec

// Двойной короткий сигнал раз в 10 с, пока есть latch-авария и она не квитирована.
static void alarm_tick() {
  uint32_t now = millis();
  uint32_t f = state_get().faults & heat::HEAT_INHIBIT_BITS;
  AlarmSt& a = al();
  if (f & ~a.last_faults) a.acked = false;   // новый отказ — звук возобновляется
  a.last_faults = f;
  if (!f || a.acked) { hal_buzzer(false); a.phase = 0; return; }
  switch (a.phase) {
    case 0: if ((int32_t)(now - a.next_ms) >= 0) { hal_buzzer(true);  a.phase=1; a.ph_ms=now; } break;
    case 1: if (now - a.ph_ms >= 120)          { hal_buzzer(false); a.phase=2; a.ph_ms=now; } break;
    case 2: if (now - a.ph_ms >= 120)          { hal_buzzer(true);  a.phase=3; a.ph_ms=now; } break;
    case 3: if (now - a.ph_ms >= 120)          { hal_buzzer(false); a.phase=0; a.next_ms=now+10000; } break;
  }
}


static void toggle_maint() {
  StateSnapshot s = state_get();
  heat::ControlCommand cmd;
  cmd.priority = (uint8_t)heat::CmdSource::LOCAL;
  if (s.mode == heat::Mode::MAINT) {
    cmd.type = heat::CmdType::CLEAR;
    Serial.println("[BTN] выход из MAINTENANCE");
  } else {
    cmd.type = heat::CmdType::SET;
    cmd.ov.has_mode = true;
    cmd.ov.mode = heat::Mode::MAINT;
    Serial.println("[BTN] вход в MAINTENANCE (таймаут 30 мин)");
  }
  control_enqueue(cmd);
}

// Форматирование температуры: NaN -> "---", иначе число.
// Проверка v != v не требует math.h и не зависит от флагов оптимизации.
static const char* tfmt(float v, char* buf, size_t n, int dec = 2) {
  if (v != v) snprintf(buf, n, "---");
  else snprintf(buf, n, "%.*f", dec, (double)v);
  return buf;
}

void setup() {
  hal_safe_gpio_first();          // SAF-06: реле разомкнуты до любой инициализации
  Serial.begin(115200); delay(100);
  Serial.println("\n[ESP32Heat] P1-h boot");

  ota_boot_early();               // до тяжёлой инициализации: счётчик загрузок

  Serial.printf("[HW] flash=%lu MB psram=%lu KB heap=%lu KB fw=%s\n",
    (unsigned long)(ESP.getFlashChipSize()/1048576),
    (unsigned long)(ESP.getPsramSize()/1024),
    (unsigned long)(ESP.getHeapSize()/1024),
    net_fw_version());

  hal_init();
  cfg_load();
  res_load();

  StorageCfg sc;
  sc.interval_s = 60;
  sc.raw_days = 90;
  sc.event_cap = 4096;
  storage_sd_configure(sc);
  storage_sd_init();

  sensor_map_load();
  sensors_init();
  diag_init();
  net_init();
  mqtt_init();
  http_init();

  xTaskCreatePinnedToCore(control_task,   "ctrl",  6144, nullptr, 20, &g_ctrl_handle, 1);
  xTaskCreatePinnedToCore(safety_task,    "safe",  4096, nullptr, 24, &g_safe_handle, 1);
  xTaskCreatePinnedToCore(sensors_task,   "sens",  6144, nullptr, 15, &g_sens_handle, 1);
  xTaskCreatePinnedToCore(diag_task,      "diag",  4096, nullptr, 12, &g_diag_handle, 1);
  xTaskCreatePinnedToCore(storage_sd_task,"sd",    6144, nullptr,  5, &g_sd_handle,   0);
  xTaskCreatePinnedToCore(net_task,       "net",   4096, nullptr,  6, &s_net_handle,  0);
  xTaskCreatePinnedToCore(mqtt_task, "mqtt", 8192, nullptr, 6, &s_mqtt_handle, 0);

  Serial.println("[ESP32Heat] tasks started");
  Serial.println("консоль: help — список команд, log on — включить печать состояния");
  console_redraw();
}

struct ConsoleSt {
  char buf[192];
  uint8_t n = 0;
  bool log_on = false;          // по умолчанию печать состояния выключена
  uint8_t esc = 0;
  char hist[4][192];
  uint8_t hist_n = 0, hist_pos = 0;
  uint32_t redraw_ms = 0;
};
static ConsoleSt& cs() { static ConsoleSt s; return s; }

static void console_redraw() {
  ConsoleSt& c = cs();
  Serial.print("\r\x1b[Kheat> ");
  if (c.n) Serial.write((const uint8_t*)c.buf, c.n);
  c.redraw_ms = millis();
}

static void console_history_push(const char* line) {
  ConsoleSt& c = cs();
  if (c.hist_n && !strcmp(c.hist[c.hist_n - 1], line)) { c.hist_pos = c.hist_n; return; }
  if (c.hist_n < 4) {
    strncpy(c.hist[c.hist_n], line, 191); c.hist[c.hist_n][191] = 0; c.hist_n++;
  } else {
    for (uint8_t i = 0; i < 3; i++) memcpy(c.hist[i], c.hist[i + 1], 192);
    strncpy(c.hist[3], line, 191); c.hist[3][191] = 0;
  }
  c.hist_pos = c.hist_n;
}

static void console_history(int8_t dir) {
  ConsoleSt& c = cs();
  if (!c.hist_n) return;
  int16_t p = (int16_t)c.hist_pos + dir;
  if (p < 0 || p > (int16_t)c.hist_n) return;
  c.hist_pos = (uint8_t)p;
  if (c.hist_pos == c.hist_n) { c.n = 0; c.buf[0] = 0; }
  else {
    strncpy(c.buf, c.hist[c.hist_pos], sizeof(c.buf) - 1);
    c.buf[sizeof(c.buf) - 1] = 0;
    c.n = (uint8_t)strlen(c.buf);
  }
  console_redraw();
}

static void console_exec(char* line) {
  char* cmd = strtok(line, " \t");
  if (!cmd) return;

  if (strcmp(cmd, "help") == 0) {
    Serial.println("команды:");
    Serial.println("  info                    — состояние");
    Serial.println("  cfg                     — эффективный конфиг");
    Serial.println("  faults                  — биты активных аварий");
    Serial.println("  log on | log off        — печать состояния (по умолчанию выключена)");
    Serial.println("  maint                   — вход/выход MAINTENANCE");
    Serial.println("  ack                     — квитировать и заглушить зуммер");
    Serial.println("  ow list                 — найденные датчики: ROM, роль, температура");
    Serial.println("  ow rescan               — перечислить датчики заново");
    Serial.println("  bind list               — привязки ролей");
    Serial.println("  bind add <ROLE> OW <ROM> [offset]");
    Serial.println("  bind add <ROLE> HA <топик с пробелами>");
    Serial.println("  bind offset <idx> <value>");
    Serial.println("  bind del <idx> | bind clear");
    Serial.println("  ha <топик> <value>      — отладочная инъекция значения из HA");
    Serial.println("  ha list                 — кэш значений из HA");
    Serial.println("  wifi status | wifi <ssid> <pass>");
    Serial.println("  relay pump|gas [ms] | relay off");
    Serial.println("  mqtt status | on | off | set <host> <port> <user> <pass> [prefix]");
  } else if (strcmp(cmd, "info") == 0) {
    auto s = state_get();
    auto rt = relay_test_state();
    Serial.printf("fsm=%u mode=%u mains=%d permit_mask=0x%04lX faults=0x%08lX\n",
                  (unsigned)s.fsm, (unsigned)s.mode, s.mains,
                  (unsigned long)s.permit_mask, (unsigned long)s.faults);
    Serial.printf("gas=%d pump=%d test=%d maint_left=%lus\n",
                  s.gas, s.pump, s.test_active, (unsigned long)s.maint_left_s);
    if (rt.target != RelayTarget::NONE)
      Serial.printf("test target=%u left=%ld ms\n", (unsigned)rt.target, (long)(rt.until_ms - millis()));
  } else if (strcmp(cmd, "cfg") == 0) {
    Serial.println("--- эффективный конфиг ---");
#define PR_F(j,ns,k,f,d) Serial.printf("%-28s %.3f\n", j, (double)g_cfg.f);
#define PR_U(j,ns,k,f,d) Serial.printf("%-28s %lu\n", j, (unsigned long)g_cfg.f);
#define PR_C(j,ns,k,f,d) Serial.printf("%-28s %u\n", j, (unsigned)g_cfg.f);
#define PR_B(j,ns,k,f,d) Serial.printf("%-28s %s\n", j, g_cfg.f ? "true" : "false");
#define PR_E(j,ns,k,f,d) Serial.printf("%-28s %u\n", j, (unsigned)g_cfg.f);
    HEAT_CFG_F(PR_F) HEAT_CFG_U(PR_U) HEAT_CFG_C(PR_C) HEAT_CFG_B(PR_B) HEAT_CFG_E(PR_E)
#undef PR_F
#undef PR_U
#undef PR_C
#undef PR_B
#undef PR_E
  } else if (strcmp(cmd, "log") == 0) {
    char* a = strtok(nullptr, " \t");
    if (!a) { Serial.println("log on | log off"); return; }
    if (!strcmp(a, "on"))  { cs().log_on = true;  Serial.println("OK печать включена"); }
    else if (!strcmp(a, "off")) { cs().log_on = false; Serial.println("OK печать выключена"); }
    else Serial.println("log on | log off");
  } else if (strcmp(cmd, "faults") == 0) {
    uint32_t f = state_get().faults;
    if (!f) Serial.println("аварий нет");
    else {
      Serial.printf("маска 0x%08lX, биты:", (unsigned long)f);
      for (uint8_t b = 0; b < 32; b++) if (f & (1u << b)) Serial.printf(" %u", b);
      Serial.println();
    }
  } else if (strcmp(cmd, "maint") == 0) {
    toggle_maint();
  } else if (strcmp(cmd, "ack") == 0) {
    faults_ack(); alarm_ack();
  } else if (strcmp(cmd, "ow") == 0) {
    char* sub = strtok(nullptr, " \t");
    if (!sub) { Serial.println("ow list | ow rescan"); return; }
    if (!strcmp(sub, "list")) sensors_dump();
    else if (!strcmp(sub, "rescan")) { sensors_request_rescan(); Serial.println("OK rescan"); }
    else Serial.println("ow list | ow rescan");
  } else if (strcmp(cmd, "bind") == 0) {
    char* sub = strtok(nullptr, " \t");
    if (!sub) { Serial.println("bind list|add|offset|del|clear"); return; }
    if (!strcmp(sub, "list"))  { sensor_map_dump(); return; }
    if (!strcmp(sub, "clear")) { sensor_map_clear(); sensors_request_rescan(); Serial.println("OK"); return; }
    if (!strcmp(sub, "del")) {
      char* a = strtok(nullptr, " \t");
      if (!a) { Serial.println("bind del <idx>"); return; }
      Serial.println(sensor_map_del((uint8_t)strtoul(a, nullptr, 10)) ? "OK" : "E_IDX");
      sensors_request_rescan();
      return;
    }
    if (!strcmp(sub, "offset")) {
      char* a = strtok(nullptr, " \t");
      char* v = strtok(nullptr, " \t");
      if (!a || !v) { Serial.println("bind offset <idx> <value>"); return; }
      Serial.println(sensor_map_set_offset((uint8_t)strtoul(a,nullptr,10), strtof(v,nullptr)) ? "OK" : "E_IDX");
      return;
    }
    if (!strcmp(sub, "add")) {
      char* rs = strtok(nullptr, " \t");
      char* ss = strtok(nullptr, " \t");
      if (!rs || !ss) { Serial.println("bind add <ROLE> OW <ROM> [offset] | bind add <ROLE> HA <топик>"); return; }
      Role r;
      if (!sensor_map_parse_role(rs, r)) { Serial.println("E_ROLE"); return; }
      const char* err = nullptr;
      bool ok;
      if (!strcmp(ss, "OW")) {
        char* id = strtok(nullptr, " \t");
        char* os = strtok(nullptr, " \t");
        if (!id) { Serial.println("bind add <ROLE> OW <ROM> [offset]"); return; }
        float off = os ? strtof(os, nullptr) : 0.0f;
        uint64_t v = strtoull(id, nullptr, 16);
        uint8_t rom[8];
        for (int i = 7; i >= 0; i--) { rom[i] = (uint8_t)(v & 0xFF); v >>= 8; }
        ok = sensor_map_add(r, SrcKind::OW, rom, nullptr, off, &err);
      } else if (!strcmp(ss, "HA")) {
        // Остаток строки целиком: топик может содержать пробелы и кириллицу.
        char* topic = strtok(nullptr, "");
        while (topic && (*topic == ' ' || *topic == '\t')) topic++;
        if (!topic || !*topic) { Serial.println("bind add <ROLE> HA <топик>"); return; }
        ok = sensor_map_add(r, SrcKind::HA, nullptr, topic, 0.0f, &err);
      } else { Serial.println("E_SOURCE"); return; }
      Serial.println(ok ? "OK" : err);
      sensors_request_rescan();
      return;
    }
    Serial.println("bind list|add|offset|del|clear");
  } else if (strcmp(cmd, "ha") == 0) {
    char* a = strtok(nullptr, " \t");
    if (!a) { Serial.println("ha <топик> <value> | ha list"); return; }
    if (!strcmp(a, "list")) { sensor_map_dump_ha(); return; }
    char* v = strtok(nullptr, " \t");
    if (!v) { Serial.println("ha <топик> <value>"); return; }
    sensor_map_ha_set(a, strtof(v, nullptr));
    Serial.println("OK");
  } else if (strcmp(cmd, "wifi") == 0) {
    char* a1 = strtok(nullptr, " \t");
    if (!a1) { Serial.println("wifi status | wifi <ssid> <pass>"); return; }
    if (strcmp(a1, "status") == 0) {
      auto n = net_status();
      auto c = net_get_cfg();
      Serial.printf("ssid=%s sta=%d ip=%s rssi=%d lost=%lus recon=%u\n",
                    c.ssid, n.sta_connected, n.ip, n.rssi,
                    (unsigned long)n.sta_lost_s, n.reconnects);
      Serial.printf("ap=%d setup=%d ssid=%s ip=%s clients=%u\n",
                    n.ap_active, n.ap_setup_mode, n.ap_ssid, n.ap_ip, n.ap_clients);
      return;
    }
    char* a2 = strtok(nullptr, " \t");
    if (!a2) { Serial.println("нужен пароль: wifi <ssid> <pass>"); return; }
    NetCfg c = net_get_cfg();
    strncpy(c.ssid, a1, sizeof(c.ssid) - 1); c.ssid[sizeof(c.ssid) - 1] = 0;
    strncpy(c.pass, a2, sizeof(c.pass) - 1); c.pass[sizeof(c.pass) - 1] = 0;
    hal_flash_lock();
    net_save_cfg(c);
    hal_flash_unlock();
    Serial.printf("OK ssid=%s, подключаюсь\n", c.ssid);
  } else if (strcmp(cmd, "relay") == 0) {
    char* what = strtok(nullptr, " \t");
    if (!what) { Serial.println("relay pump|gas|off [ms]"); return; }
    if (strcmp(what, "off") == 0) { relay_test_stop(); Serial.println("OK"); return; }
    RelayTarget t = RelayTarget::NONE;
    if (strcmp(what, "pump") == 0) t = RelayTarget::PUMP;
    else if (strcmp(what, "gas") == 0) t = RelayTarget::GAS;
    if (t == RelayTarget::NONE) { Serial.println("неизвестное реле"); return; }
    char* arg = strtok(nullptr, " \t");
    uint32_t ms = arg ? (uint32_t)strtoul(arg, nullptr, 10) : 0;
    const char* err = nullptr;
    if (relay_test_start(t, ms, &err)) Serial.println("OK");
    else Serial.printf("ОТКАЗ %s\n", err);
  } else if (strcmp(cmd, "mqtt") == 0) {
    char* sub = strtok(nullptr, " \t");
    if (!sub || !strcmp(sub, "status")) { mqtt_dump(); return; }
    if (!strcmp(sub, "discovery")) { mqtt_request_discovery(); Serial.println("OK, публикация в очереди"); return; }
    if (!strcmp(sub, "on") || !strcmp(sub, "off")) {
      MqttCfg c = mqtt_get_cfg();
      c.enabled = !strcmp(sub, "on");
      hal_flash_lock(); mqtt_save_cfg(c); hal_flash_unlock();
      Serial.println(c.enabled ? "OK включен" : "OK выключен");
      return;
    }
    if (!strcmp(sub, "set")) {
      // mqtt set <host> <port> <user> <pass> [prefix]
      char* h = strtok(nullptr, " \t");
      char* p = strtok(nullptr, " \t");
      char* u = strtok(nullptr, " \t");
      char* w = strtok(nullptr, " \t");
      char* pf = strtok(nullptr, " \t");
      if (!h || !p || !u || !w) {
        Serial.println("mqtt set <host> <port> <user> <pass> [prefix]");
        Serial.println("для пустого логина/пароля передать -");
        return;
      }
      MqttCfg c = mqtt_get_cfg();
      strncpy(c.host, h, sizeof(c.host)-1); c.host[sizeof(c.host)-1]=0;
      c.port = (uint16_t)strtoul(p, nullptr, 10);
      if (strcmp(u,"-")) { strncpy(c.user,u,sizeof(c.user)-1); c.user[sizeof(c.user)-1]=0; } else c.user[0]=0;
      if (strcmp(w,"-")) { strncpy(c.pass,w,sizeof(c.pass)-1); c.pass[sizeof(c.pass)-1]=0; } else c.pass[0]=0;
      if (pf) { strncpy(c.prefix,pf,sizeof(c.prefix)-1); c.prefix[sizeof(c.prefix)-1]=0; }
      c.enabled = true;
      hal_flash_lock(); mqtt_save_cfg(c); hal_flash_unlock();
      Serial.println("OK, подключаюсь");
      return;
    }
    Serial.println("mqtt status|on|off|set|discovery");}
    else {
    Serial.println("неизвестная команда, help");
  }
}

static void serial_console() {
  ConsoleSt& c = cs();
  while (Serial.available()) {
    int ch = Serial.read();
    if (ch < 0) break;

    // ESC-последовательности: стрелки — история, прочее глотаем.
    if (c.esc) {
      if (c.esc == 1) { c.esc = (ch == '[' || ch == 'O') ? 2 : 0; continue; }
      c.esc = 0;
      if (ch == 'A') console_history(-1);
      else if (ch == 'B') console_history(+1);
      continue;
    }
    if (ch == 27) { c.esc = 1; continue; }

    if (ch == '\r' || ch == '\n') {
      c.buf[c.n] = 0;
      Serial.println();
      if (c.n) {
        char line[192];
        memcpy(line, c.buf, c.n + 1);
        c.n = 0;
        console_history_push(line);
        console_exec(line);
      }
      console_redraw();
      continue;
    }
    if (ch == 8 || ch == 127) {                 // Backspace
      if (c.n) { c.n--; console_redraw(); }
      continue;
    }
    if (ch == 21) { c.n = 0; console_redraw(); continue; }   // Ctrl-U
    if (ch == 3)  { c.n = 0; Serial.println("^C"); console_redraw(); continue; }
    if (ch == 9)  continue;                     // Tab

    // Печатаемые ASCII и байты UTF-8 (кириллица в топиках).
    if (ch >= 32 && ch != 127 && c.n < sizeof(c.buf) - 1) {
      c.buf[c.n++] = (char)ch;
      Serial.write((uint8_t)ch);
    }
  }

  // Если асинхронная строка затёрла ввод — восстанавливаем строку ввода.
  if (c.n && millis() - c.redraw_ms >= 300) console_redraw();
}

void loop() {
  serial_console();
  alarm_tick();

  {
    heat::ControlCommand cmd;
    bool got = false;
    if (mqtt_take_cmd(cmd)) { control_enqueue(cmd); got = true; }
    uint8_t src;
    if (mqtt_take_source(src)) { g_cfg.source = (heat::Source)src; cfg_request_save(); got = true; }
    if (mqtt_take_ack()) { faults_ack(); alarm_ack(); }
    if (got) mqtt_request_publish();
  }

  BtnEvent e = hal_button_poll();
  if (e == BtnEvent::SHORT) {
    faults_ack(); alarm_ack();
  } else if (e == BtnEvent::DOUBLE) {
    toggle_maint();
    hal_buzzer(true); delay(40); hal_buzzer(false);
  } else if (e == BtnEvent::AP_HOLD) {
    net_toggle_ap();
    net_print_ap_pass();
  } else if (e == BtnEvent::FACTORY_RESET) {
    hal_flash_lock();
    cfg_factory_reset();
    hal_flash_unlock();
    hal_buzzer(true); delay(600); hal_buzzer(false);
  }

  if (cfg_take_dirty()) { hal_flash_lock(); cfg_save(); hal_flash_unlock(); }
  http_ws_poll();
  ota_mgr_poll(millis());

  {
    StateSnapshot s = state_get();
    bool config_ok = (s.faults & heat::F_CONFIG) == 0;
    ota_health_tick(millis(), config_ok);
  }

  static uint32_t res_last = 0;
  if (millis() - res_last >= 900000UL) { res_last = millis(); res_save(); }

  static uint32_t last = 0;
  if (cs().log_on && millis() - last >= 5000) {
    last = millis();
    auto s = state_get();
    auto sd = storage_sd_status();
    auto n = net_status();
    auto o = ota_status();
    char b1[12], b2[12], b3[12], b4[12], b5[12], b6[12];
    Serial.print("\r\x1b[K");
    Serial.printf("fsm=%u mode=%u Tb=%s Ts=%s Tr=%s room=%s out=%s tgt=%.1f rsp=%.1f trm=%.2f emf=%s "
                  "gas=%d pump=%d test=%d faults=0x%08lX cyc=%lu/%lu sd=%d rec=%lu | "
                  "sta=%d ip=%s ap=%d heap=%lu | ota ph=%u pend=%d att=%lu/%lu keys=%u\n",
      (unsigned)s.fsm, (unsigned)s.mode,
      tfmt(s.t_boiler, b1, sizeof(b1)),
      tfmt(s.t_supply, b2, sizeof(b2)),
      tfmt(s.t_return, b3, sizeof(b3)),
      tfmt(s.t_room,   b4, sizeof(b4)),
      tfmt(s.t_out,    b5, sizeof(b5)),
      s.cool_target,
      (double)s.room_setpoint,
      (double)s.pi_trim,
      tfmt(s.emf_mv, b6, sizeof(b6), 0),
      s.gas, s.pump, s.test_active, (unsigned long)s.faults,
      (unsigned long)s.gas_cycles, (unsigned long)s.pump_cycles,
      sd.history_enabled, (unsigned long)sd.raw_count,
      n.sta_connected, n.ip, n.ap_active,
      (unsigned long)ESP.getFreeHeap(),
      o.phase, o.pending, (unsigned long)o.attempts, (unsigned long)o.max_attempts,
      o.pubkey_count);
    if (sd.last_error[0]) Serial.printf("[SD] %s\n", sd.last_error);
    if (o.error_code[0]) Serial.printf("[OTA] %s\n", o.error_code);
    console_redraw();
  }
  vTaskDelay(pdMS_TO_TICKS(50));
}


