#pragma once
#include <stdint.h>

enum class Role : uint8_t { NONE, BOILER, SUPPLY, RETURN, OUTDOOR, ROOM };

struct SensorSnapshot {
  float t_boiler=0, t_supply=0, t_return=0, t_out=0, t_room=0;
  bool boiler_valid=false, supply_valid=false, return_valid=false, out_valid=false, room_valid=false;
  bool boiler_failed=false;
  uint32_t boiler_age_ms=0, room_age_ms=0, boiler_errors=0;
  uint8_t gas_toggles=0;
};

void sensors_init();
void sensors_task(void*);
SensorSnapshot sensors_get();
void sensors_set_room_external(float t, uint32_t ttl_s);   // HA/BLE (P2)
void sensors_notify_gas(bool on);                          // для stuck-detect
void sensors_bind(Role role, const uint8_t rom[8]);        // привязка из конфига (P1)