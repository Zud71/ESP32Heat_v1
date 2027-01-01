#pragma once
#include <stdint.h>
#include <math.h>

enum class Role : uint8_t { NONE, BOILER, SUPPLY, RETURN, OUTDOOR, ROOM };

struct SensorsCfg {
  uint32_t period_ms = 5000;
  uint32_t retry = 3;
  uint32_t fail_tries = 3;
  uint32_t stuck_ms = 1800000;
  float room_outlier = 3.0f;      // отбраковка отклонения от медианы, K
  uint32_t stale_ha_ms = 900000;  // устаревание значения из HA
  uint32_t stale_out_ms = 3600000;
};

struct SensorSnapshot {
  float t_boiler=NAN, t_supply=NAN, t_return=NAN, t_out=NAN, t_room=NAN;
  bool boiler_valid=false, supply_valid=false, return_valid=false, out_valid=false, room_valid=false;
  bool boiler_failed=false;
  uint32_t boiler_age_ms=0, room_age_ms=0, boiler_errors=0;
  uint8_t gas_toggles=0;
};

void sensors_configure(const SensorsCfg& c);
void sensors_init();
void sensors_task(void*);
SensorSnapshot sensors_get();
void sensors_set_room_external(float t, uint32_t ttl_s);
void sensors_notify_gas(bool on);
void sensors_request_rescan();
void sensors_dump();