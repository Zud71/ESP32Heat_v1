#include "sensors.h"
#include "hal.h"
#include <Arduino.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <esp_task_wdt.h>
#include "../lib/control_core/control_core.h"
#include "sensor_map.h"

static OneWire ow_b(pins::OW_BOILER), ow_l(pins::OW_LOOP), ow_o(pins::OW_OUT);
static DallasTemperature dt_b(&ow_b), dt_l(&ow_l), dt_o(&ow_o);

struct Dev {
  uint8_t rom[8] = {0}; Role role = Role::NONE;
  float value = 0, prev = 0, stuck_ref = 0;
  bool valid = false, failed = false;
  uint32_t last_ok_ms = 0, prev_ms = 0, stuck_since = 0, err = 0, tries = 0;
  uint8_t toggles_at_stuck = 0;
};
struct Bus { OneWire* ow; DallasTemperature* dt; Dev devs[4]; uint8_t n = 0; };
static Bus buses[3] = { {&ow_b,&dt_b,{},0}, {&ow_l,&dt_l,{},0}, {&ow_o,&dt_o,{},0} };

static SensorsCfg s_cfg;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static SensorSnapshot s_snap;
static volatile uint8_t s_gas_toggles = 0; static volatile bool s_gas_last = false;
static float s_ext_room = 0; static uint32_t s_ext_room_expiry = 0; static bool s_ext_room_set = false;
static volatile bool s_rescan_req = false;

void sensors_configure(const SensorsCfg& c) { s_cfg = c; }
void sensors_request_rescan() { s_rescan_req = true; }

void sensors_notify_gas(bool on) {
  if (on != s_gas_last) { s_gas_last = on; uint8_t v = s_gas_toggles; s_gas_toggles = (uint8_t)(v + 1); }
}
void sensors_set_room_external(float t, uint32_t ttl_s) {
  portENTER_CRITICAL(&s_mux);
  s_ext_room = t; s_ext_room_set = true; s_ext_room_expiry = millis() + ttl_s * 1000;
  portEXIT_CRITICAL(&s_mux);
}

void sensors_dump() {
  const int buspin[3] = { pins::OW_BOILER, pins::OW_LOOP, pins::OW_OUT };
  uint8_t total = 0;
  for (uint8_t bi = 0; bi < 3; bi++) {
    Bus& b = buses[bi];
    for (uint8_t i = 0; i < b.n; i++) {
      Dev& d = b.devs[i];
      uint64_t v = 0;
      for (int k = 0; k < 8; k++) v = (v << 8) | d.rom[k];
      char tb[16];
      if (d.valid) snprintf(tb, sizeof(tb), "%.2f", (double)d.value);
      else         snprintf(tb, sizeof(tb), "---");
      Serial.printf("bus=GPIO%d rom=%016llX role=%-8s t=%-7s valid=%u err=%lu\n",
                    buspin[bi], (unsigned long long)v,
                    sensor_map_role_name(d.role), tb,
                    d.valid ? 1u : 0u, (unsigned long)d.err);
      total++;
    }
  }
  if (!total) Serial.println("датчиков не найдено; ow rescan для повторного поиска");
}


static bool read_scratchpad(OneWire& ow, const uint8_t* a, float& out, bool& poweron) {
  uint8_t sp[9];
  if (!ow.reset()) return false;
  ow.select(a); ow.write(0xBE);
  for (int i=0;i<9;i++) sp[i] = ow.read();
  if (OneWire::crc8(sp,8) != sp[8]) return false;
  int16_t raw = (int16_t)(sp[0] | (sp[1] << 8));
  out = raw / 16.0f;
  poweron = (out == 85.0f && sp[2]==0x4B && sp[3]==0x46 && sp[4]==0x7F);
  return true;
}
static void set_12bit(OneWire& ow, const uint8_t* a) {
  ow.reset(); ow.select(a); ow.write(0x4E); ow.write(0x4B); ow.write(0x46); ow.write(0x7F);
}
static void role_limits(Role r, float& lo, float& hi, float& slew) {
  switch (r) {
    case Role::BOILER: case Role::SUPPLY: case Role::RETURN: lo=-10; hi=110; slew=5; break;
    case Role::OUTDOOR: lo=-60; hi=60; slew=1; break;
    case Role::ROOM:    lo=-30; hi=60; slew=1; break;
    default: lo=-60; hi=110; slew=5; break;
  }
}
static bool rom_eq(const uint8_t* a, const uint8_t* b) { for (int i=0;i<8;i++) if (a[i]!=b[i]) return false; return true; }

static void enumerate(Bus& b, Role first, Role second) {
  b.n = 0; b.ow->reset_search();
  uint8_t a[8];
  Role cand[2] = { first, second };
  uint8_t ci = 0;
  while (b.n < 4 && b.ow->search(a)) {
    if (OneWire::crc8(a,7) != a[7]) continue;
    Dev& d = b.devs[b.n];
    if (!rom_eq(d.rom, a)) { d = Dev{}; }
    for (int i=0;i<8;i++) d.rom[i] = a[i];

    Role br; float bo;
    if (sensor_map_ow_role(a, br, bo)) {
      d.role = br;                       // явная привязка по ROM
    } else {
      while (ci < 2 && sensor_map_role_is_ha(cand[ci])) ci++;
      d.role = (ci < 2) ? cand[ci++] : Role::NONE;
    }
    set_12bit(*b.ow, d.rom);
    b.n++;
  }
}

void sensors_init() {
  // Верхний PNP-ключ: LOW = питание датчиков подано.
  digitalWrite(pins::OW_PWR_EN, LOW);
  delay(50);
  dt_b.begin(); dt_l.begin(); dt_o.begin();
  dt_b.setWaitForConversion(false); dt_l.setWaitForConversion(false); dt_o.setWaitForConversion(false);
  hal_flash_lock();
  enumerate(buses[0], Role::BOILER, Role::NONE);
  enumerate(buses[1], Role::SUPPLY, Role::RETURN);
  enumerate(buses[2], Role::OUTDOOR, Role::ROOM);
  hal_flash_unlock();
}

static void publish(const SensorSnapshot& s) { portENTER_CRITICAL(&s_mux); s_snap = s; portEXIT_CRITICAL(&s_mux); }
SensorSnapshot sensors_get() { SensorSnapshot s; portENTER_CRITICAL(&s_mux); s = s_snap; portEXIT_CRITICAL(&s_mux); return s; }

static Dev* find_role(Role r) {
  for (auto& b : buses) for (uint8_t i=0;i<b.n;i++) if (b.devs[i].role == r) return &b.devs[i];
  return nullptr;
}

void sensors_task(void*) {
  esp_task_wdt_add(nullptr);
  uint32_t req_ms = millis() - s_cfg.period_ms;
  bool waiting = false;
  static uint32_t last_recovery_ms = 0;
  static uint32_t last_rescan_ms = 0;
  const uint32_t REARM_MS  = 300000UL;
  const uint32_t RESCAN_MS = 30000UL;

  for (;;) {
    uint32_t now = millis();
    const uint32_t period = s_cfg.period_ms;
    const uint32_t stale  = 3 * period;

    if (hal_io_paused()) {
      waiting = false; req_ms = now;
      esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(100)); continue;
    }

    if (s_rescan_req) { s_rescan_req = false; last_rescan_ms = now; sensors_init(); }

    if (!waiting && find_role(Role::BOILER) == nullptr && (now - last_rescan_ms) >= RESCAN_MS) {
      last_rescan_ms = now;
      sensors_init();
    }

    if (!waiting && now - req_ms >= period) {
      hal_flash_lock();
      for (auto& b : buses) if (b.n) b.dt->requestTemperatures();
      hal_flash_unlock();
      req_ms = now; waiting = true;
    } else if (waiting && now - req_ms >= 800) {
      waiting = false;
      SensorSnapshot s;
      bool need_recovery = false;

      hal_flash_lock();
      for (auto& b : buses) {
        for (uint8_t i = 0; i < b.n; i++) {
          Dev& d = b.devs[i];
          if (d.role == Role::NONE) continue;
          float raw = 0; bool po = false;
          bool ok = read_scratchpad(*b.ow, d.rom, raw, po);
          float lo, hi, slew; role_limits(d.role, lo, hi, slew);
          bool stuck = false;
          if (fabsf(raw - d.stuck_ref) > 0.07f) {
            d.stuck_ref = raw; d.stuck_since = now; d.toggles_at_stuck = s_gas_toggles;
          } else if (d.role == Role::BOILER &&
                     (uint8_t)(s_gas_toggles - d.toggles_at_stuck) > 0 &&
                     now - d.stuck_since > s_cfg.stuck_ms) stuck = true;
          uint32_t dt = d.prev_ms ? now - d.prev_ms : 0;
          auto v = heat::validate_sample(raw, d.prev, dt, lo, hi, slew, stuck, po, ok);
          if (v.valid) {
            d.value = raw; d.valid = true; d.last_ok_ms = now;
            d.prev = raw; d.prev_ms = now;
            d.err = 0; d.tries = 0; d.failed = false;
          } else {
            d.valid = false; d.err++;
            if (d.err >= s_cfg.retry) {
              d.tries++;
              if (d.role == Role::BOILER && d.tries >= s_cfg.fail_tries) d.failed = true;
              bool rearm = (now - last_recovery_ms) >= REARM_MS;
              if (d.tries < s_cfg.fail_tries || rearm) need_recovery = true;
            }
          }
        }
      }
      hal_flash_unlock();

      if (need_recovery) {
        last_recovery_ms = now;
        digitalWrite(pins::OW_PWR_EN, HIGH); vTaskDelay(pdMS_TO_TICKS(300));
        digitalWrite(pins::OW_PWR_EN, LOW);  vTaskDelay(pdMS_TO_TICKS(200));
        sensors_init();
      }

      auto fill = [&](Role r, float& dst, bool& vflag) {
        Dev* d = find_role(r);
        if (d && d->valid && now - d->last_ok_ms <= stale) {
          dst = d->value + sensor_map_ow_offset(r);
          vflag = true;
        }
      };
      fill(Role::BOILER, s.t_boiler, s.boiler_valid);
      fill(Role::SUPPLY, s.t_supply, s.supply_valid);
      fill(Role::RETURN, s.t_return, s.return_valid);
      fill(Role::OUTDOOR, s.t_out, s.out_valid);
      fill(Role::ROOM,   s.t_room,   s.room_valid);

      // Источник HA per-role. Если данные устарели — роль остаётся невалидной,
      // локальным датчиком молча не подменяем: работает штатный fallback.
      float hv;
      if (sensor_map_room(hv, now, s_cfg.room_outlier, s_cfg.stale_ha_ms)) {
        s.t_room = hv; s.room_valid = true; s.room_age_ms = 0;
      }
      if (sensor_map_outdoor(hv, now, s_cfg.stale_out_ms)) {
        s.t_out = hv; s.out_valid = true;
      }

      Dev* db = find_role(Role::BOILER);
      if (db) {
        s.boiler_failed = db->failed; s.boiler_errors = db->err;
        s.boiler_age_ms = db->last_ok_ms ? now - db->last_ok_ms : now;
      } else {
        s.boiler_failed = true;
      }
      portENTER_CRITICAL(&s_mux);
      bool ext_ok = s_ext_room_set && (int32_t)(now - s_ext_room_expiry) < 0;
      float ext_v = s_ext_room;
      portEXIT_CRITICAL(&s_mux);
      if (!s.room_valid && ext_ok) { s.t_room = ext_v; s.room_valid = true; s.room_age_ms = 0; }
      else if (s.room_valid) s.room_age_ms = 0;
      s.gas_toggles = s_gas_toggles;
      publish(s);
    }
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}


