#include "sensor_map.h"
#include <Arduino.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <string.h>
#include <math.h>

static const uint8_t MAX_BIND = 12;
static const uint8_t MAX_HA   = 6;

static Binding s_b[MAX_BIND];
static uint8_t s_n = 0;

// Кэш значений из HA. Отдельно от привязок: топик приходит от транспорта.
struct HaVal {
  char topic[96] = {0};
  float v = 0;
  uint32_t ms = 0;
  bool used = false;
  int8_t alive = -1;   // -1 неизвестно, 0 offline, 1 online
};
static HaVal s_ha[MAX_HA];
static bool s_bridge = true;   // zigbee2mqtt bridge

static HaVal* ha_find(const char* topic) {
  for (uint8_t i = 0; i < MAX_HA; i++)
    if (s_ha[i].used && !strcmp(s_ha[i].topic, topic)) return &s_ha[i];
  return nullptr;
}

// Живость + страховочный потолок. Батарейные датчики молчат часами —
// возраст сам по себе не признак отказа.
static bool ha_lookup(const char* topic, float& v, uint32_t now, uint32_t stale_ms) {
  if (!s_bridge) return false;                    // мост лёг — источники недостоверны
  HaVal* h = ha_find(topic);
  if (!h) return false;
  if (h->alive == 0) return false;                // явно offline
  if (!h->ms || (now - h->ms) > stale_ms) return false;
  v = h->v;
  return true;
}

static bool rom_eq(const uint8_t* a, const uint8_t* b) {
  for (int i = 0; i < 8; i++) if (a[i] != b[i]) return false;
  return true;
}

bool sensor_map_parse_role(const char* s, Role& r) {
  if (!strcmp(s, "BOILER"))  { r = Role::BOILER;  return true; }
  if (!strcmp(s, "SUPPLY"))  { r = Role::SUPPLY;  return true; }
  if (!strcmp(s, "RETURN"))  { r = Role::RETURN;  return true; }
  if (!strcmp(s, "OUTDOOR")) { r = Role::OUTDOOR; return true; }
  if (!strcmp(s, "ROOM"))    { r = Role::ROOM;    return true; }
  return false;
}

const char* sensor_map_role_name(Role r) {
  switch (r) {
    case Role::BOILER:  return "BOILER";
    case Role::SUPPLY:  return "SUPPLY";
    case Role::RETURN:  return "RETURN";
    case Role::OUTDOOR: return "OUTDOOR";
    case Role::ROOM:    return "ROOM";
    default:            return "NONE";
  }
}

// ---------- привязки: NVS ----------

void sensor_map_load() {
  s_n = 0;
  Preferences p; p.begin("sens", true);
  if (!p.isKey("bind")) { p.end(); return; }
  size_t len = p.getBytesLength("bind");
  if (!len) { p.end(); return; }
  char* buf = (char*)malloc(len + 1);
  if (!buf) { p.end(); return; }
  p.getBytes("bind", buf, len);
  buf[len] = 0;
  p.end();

  JsonDocument doc;
  if (deserializeJson(doc, buf)) { free(buf); return; }
  JsonArray arr = doc.as<JsonArray>();
  for (JsonObject o : arr) {
    if (s_n >= MAX_BIND) break;
    Role r;
    if (!sensor_map_parse_role(o["role"] | "NONE", r)) continue;
    Binding b;
    b.role = r;
    const char* src = o["source"] | "OW";
    b.src = (strcmp(src, "HA") == 0) ? SrcKind::HA : SrcKind::OW;
    b.offset = o["offset"] | 0.0f;
    if (b.src == SrcKind::OW) {
      const char* id = o["id"] | "";
      uint64_t v = strtoull(id, nullptr, 16);
      for (int i = 7; i >= 0; i--) { b.rom[i] = (uint8_t)(v & 0xFF); v >>= 8; }
    } else {
      const char* t = o["ha_topic"] | "";
      strncpy(b.topic, t, sizeof(b.topic) - 1);
    }
    s_b[s_n++] = b;
  }
  free(buf);
}

void sensor_map_save() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (uint8_t i = 0; i < s_n; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["role"] = sensor_map_role_name(s_b[i].role);
    o["source"] = (s_b[i].src == SrcKind::HA) ? "HA" : "OW";
    o["offset"] = s_b[i].offset;
    if (s_b[i].src == SrcKind::OW) {
      char id[20];
      uint64_t v = 0;
      for (int k = 0; k < 8; k++) v = (v << 8) | s_b[i].rom[k];
      snprintf(id, sizeof(id), "%016llX", (unsigned long long)v);
      o["id"] = id;
    } else {
      o["ha_topic"] = s_b[i].topic;
    }
  }
  char buf[1536];
  size_t n = serializeJson(doc, buf, sizeof(buf));
  Preferences p; p.begin("sens", false);
  p.putBytes("bind", buf, n);
  p.end();
}

void sensor_map_clear() { s_n = 0; sensor_map_save(); }

uint8_t sensor_map_count() { return s_n; }

bool sensor_map_get(uint8_t i, Binding& out) {
  if (i >= s_n) return false;
  out = s_b[i];
  return true;
}

bool sensor_map_add(Role r, SrcKind s, const uint8_t* rom, const char* topic,
                    float offset, const char** err) {
  *err = nullptr;
  if (r == Role::NONE) { *err = "E_BAD_ROLE"; return false; }
  // Защитные и диагностические роли — только локально.
  if (s == SrcKind::HA && (r == Role::BOILER || r == Role::SUPPLY || r == Role::RETURN)) {
    *err = "E_LOCAL_ONLY"; return false;
  }
  if (s == SrcKind::HA && (!topic || !topic[0])) { *err = "E_NO_TOPIC"; return false; }
  if (s == SrcKind::OW && !rom) { *err = "E_NO_ROM"; return false; }
  if (s_n >= MAX_BIND) { *err = "E_FULL"; return false; }

  // ROOM допускает несколько привязок, остальные роли — одну.
  if (r != Role::ROOM) {
    for (uint8_t i = 0; i < s_n; i++) {
      if (s_b[i].role == r) { *err = "E_ROLE_BUSY"; return false; }
    }
  }
  for (uint8_t i = 0; i < s_n; i++) {
    if (s == SrcKind::OW && s_b[i].src == SrcKind::OW && rom_eq(s_b[i].rom, rom)) {
      *err = "E_ROM_BUSY"; return false;
    }
    if (s == SrcKind::HA && s_b[i].src == SrcKind::HA && !strcmp(s_b[i].topic, topic)) {
      *err = "E_TOPIC_BUSY"; return false;
    }
  }

  Binding b;
  b.role = r; b.src = s; b.offset = offset;
  if (s == SrcKind::OW) memcpy(b.rom, rom, 8);
  else { strncpy(b.topic, topic, sizeof(b.topic) - 1); b.topic[sizeof(b.topic)-1] = 0; }
  s_b[s_n++] = b;
  sensor_map_save();
  return true;
}

bool sensor_map_del(uint8_t idx) {
  if (idx >= s_n) return false;
  for (uint8_t i = idx; i + 1 < s_n; i++) s_b[i] = s_b[i + 1];
  s_n--;
  sensor_map_save();
  return true;
}

bool sensor_map_role_is_ha(Role r) {
  for (uint8_t i = 0; i < s_n; i++)
    if (s_b[i].role == r && s_b[i].src == SrcKind::HA) return true;
  return false;
}

bool sensor_map_ow_role(const uint8_t* rom, Role& role, float& offset) {
  for (uint8_t i = 0; i < s_n; i++) {
    if (s_b[i].src == SrcKind::OW && rom_eq(s_b[i].rom, rom)) {
      role = s_b[i].role; offset = s_b[i].offset; return true;
    }
  }
  return false;
}

float sensor_map_ow_offset(Role r) {
  for (uint8_t i = 0; i < s_n; i++)
    if (s_b[i].src == SrcKind::OW && s_b[i].role == r) return s_b[i].offset;
  return 0.0f;
}

bool sensor_map_set_offset(uint8_t idx, float offset) {
  if (idx >= s_n) return false;
  s_b[idx].offset = offset;
  sensor_map_save();
  return true;
}

// ---------- значения из HA ----------

void sensor_map_ha_bridge(bool online) { s_bridge = online; }

void sensor_map_ha_set(const char* topic, float v) {
  if (!topic || !topic[0] || v != v) return;
  HaVal* h = ha_find(topic);
  if (!h) {
    uint8_t free_i = MAX_HA;
    for (uint8_t i = 0; i < MAX_HA; i++) if (!s_ha[i].used) { free_i = i; break; }
    if (free_i == MAX_HA) return;
    h = &s_ha[free_i];
    h->used = true;
    strncpy(h->topic, topic, sizeof(h->topic) - 1);
    h->topic[sizeof(h->topic)-1] = 0;
  }
  h->v = v; h->ms = millis(); h->alive = 1;   // пришло значение — датчик жив
}

// Любое сообщение от топика датчика (влажность, батарея) — живность подтверждена.
void sensor_map_ha_touch(const char* topic) {
  HaVal* h = ha_find(topic);
  if (!h) return;
  h->ms = millis(); h->alive = 1;
}

void sensor_map_ha_alive(const char* topic, bool online) {
  HaVal* h = ha_find(topic);
  if (!h) return;
  h->alive = online ? 1 : 0;
  if (online) h->ms = millis();
}

// ---------- агрегация ----------

bool sensor_map_room(float& out, uint32_t now, float outlier, uint32_t stale_ms) {
  float v[6]; uint8_t n = 0;
  for (uint8_t i = 0; i < s_n && n < 6; i++) {
    if (s_b[i].role != Role::ROOM || s_b[i].src != SrcKind::HA) continue;
    float t;
    if (ha_lookup(s_b[i].topic, t, now, stale_ms)) v[n++] = t + s_b[i].offset;
  }
  if (!n) return false;

  // Медиана, затем отбраковка отклонений больше outlier.
  for (uint8_t i = 1; i < n; i++) {
    float k = v[i]; int8_t j = (int8_t)i - 1;
    while (j >= 0 && v[j] > k) { v[j+1] = v[j]; j--; }
    v[j+1] = k;
  }
  float med = (n & 1) ? v[n/2] : 0.5f * (v[n/2 - 1] + v[n/2]);
  float sum = 0; uint8_t k = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (fabsf(v[i] - med) <= outlier) { sum += v[i]; k++; }
  }
  if (!k) { sum = med; k = 1; }             // все разбросались — берём медиану
  out = sum / k;
  return true;
}

bool sensor_map_outdoor(float& out, uint32_t now, uint32_t stale_ms) {
  for (uint8_t i = 0; i < s_n; i++) {
    if (s_b[i].role != Role::OUTDOOR || s_b[i].src != SrcKind::HA) continue;
    float t;
    if (ha_lookup(s_b[i].topic, t, now, stale_ms)) { out = t + s_b[i].offset; return true; }
  }
  return false;
}

uint8_t sensor_map_topics(const char** out, uint8_t max) {
  uint8_t n = 0;
  for (uint8_t i = 0; i < s_n && n < max; i++) {
    if (s_b[i].src != SrcKind::HA) continue;
    bool dup = false;
    for (uint8_t j = 0; j < n; j++) if (!strcmp(out[j], s_b[i].topic)) { dup = true; break; }
    if (!dup) out[n++] = s_b[i].topic;
  }
  return n;
}

// ---------- дампы ----------

void sensor_map_dump() {
  if (!s_n) { Serial.println("привязок нет: роли по порядку ROM"); return; }
  for (uint8_t i = 0; i < s_n; i++) {
    Serial.printf("[%u] %-8s ", i, sensor_map_role_name(s_b[i].role));
    if (s_b[i].src == SrcKind::OW) {
      uint64_t v = 0;
      for (int k = 0; k < 8; k++) v = (v << 8) | s_b[i].rom[k];
      Serial.printf("OW %016llX", (unsigned long long)v);
    } else {
      Serial.printf("HA %s", s_b[i].topic);
    }
    Serial.printf(" offset=%.2f\n", (double)s_b[i].offset);
  }
}

void sensor_map_dump_ha() {
  uint32_t now = millis();
  bool any = false;
  for (uint8_t i = 0; i < MAX_HA; i++) {
    if (!s_ha[i].used) continue;
    any = true;
    const char* st = s_ha[i].alive < 0 ? "?" : (s_ha[i].alive ? "online" : "OFFLINE");
    Serial.printf("%s = %.2f, age=%lus, %s\n", s_ha[i].topic, (double)s_ha[i].v,
                  (unsigned long)((now - s_ha[i].ms) / 1000), st);
  }
  if (!s_bridge) Serial.println("мост zigbee2mqtt OFFLINE — источники из HA недоступны");
  if (!any) Serial.println("значений из HA нет");
}