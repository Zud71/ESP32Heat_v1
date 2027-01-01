#pragma once
#include <stdint.h>
#include "sensors.h"

enum class SrcKind : uint8_t { OW = 0, HA = 1 };

struct Binding {
  Role role = Role::NONE;
  SrcKind src = SrcKind::OW;
  uint8_t rom[8] = {0};
  char topic[96] = {0};
  float offset = 0;
};

void sensor_map_load();
void sensor_map_save();
void sensor_map_clear();

uint8_t sensor_map_count();
bool sensor_map_get(uint8_t i, Binding& out);
bool sensor_map_parse_role(const char* s, Role& r);
bool sensor_map_add(Role r, SrcKind s, const uint8_t* rom, const char* topic,
                    float offset, const char** err);
bool sensor_map_del(uint8_t idx);
void sensor_map_dump();

// Роль занята источником HA — локальному датчику её назначать нельзя.
bool sensor_map_role_is_ha(Role r);
// Явная привязка OW по ROM.
bool sensor_map_ow_role(const uint8_t* rom, Role& role, float& offset);
// Поправка для локального датчика, если привязан с offset.
float sensor_map_ow_offset(Role r);

// Кэш значений из HA. Вызывается транспортом (этап 2) или Serial для отладки.
void sensor_map_ha_set(const char* topic, float v);
void sensor_map_dump_ha();
void sensor_map_ha_alive(const char* topic, bool online);
void sensor_map_ha_touch(const char* topic);
void sensor_map_ha_bridge(bool online);

// Агрегация: среднее валидных после отбраковки по медиане.
bool sensor_map_room(float& out, uint32_t now, float outlier, uint32_t stale_ms);
bool sensor_map_outdoor(float& out, uint32_t now, uint32_t stale_ms);

// Топики для подписки.
uint8_t sensor_map_topics(const char** out, uint8_t max);

const char* sensor_map_role_name(Role r);
bool sensor_map_set_offset(uint8_t idx, float offset);