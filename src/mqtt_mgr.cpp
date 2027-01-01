#include "mqtt_mgr.h"
#include "hal.h"
#include "tasks.h"
#include "net_mgr.h"
#include "sensor_map.h"
#include "storage_sd.h"
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <string.h>
#include <math.h>

static MqttCfg s_cfg;
static MqttStatus s_st;
static portMUX_TYPE m_mux = portMUX_INITIALIZER_UNLOCKED;

static WiFiClient s_wifi;
static PubSubClient s_mq(s_wifi);

static uint32_t s_last_attempt = 0;
static uint32_t s_backoff = 5000;
static uint32_t s_last_pub = 0;
static uint8_t s_disc_idx = 0;
static uint32_t s_last_disc = 0;
static uint32_t s_last_rx = 0;
static bool s_disc_pending = false;

static heat::ControlCommand s_pending_cmd;
static bool s_have_cmd = false;
static uint8_t s_pending_source = 0xFF;
static bool s_ack_req = false;
static portMUX_TYPE c_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_force_pub_ms = 0;

static void set_err(const char* e) {
  portENTER_CRITICAL(&m_mux);
  strncpy(s_st.last_error, e, sizeof(s_st.last_error) - 1);
  s_st.last_error[sizeof(s_st.last_error) - 1] = 0;
  portEXIT_CRITICAL(&m_mux);
}

void mqtt_request_publish() { s_force_pub_ms = millis(); }

void mqtt_load_cfg() {
  MqttCfg d;
  Preferences p; p.begin("mqtt", false);
  if (!p.isKey("host")) {
    p.putBool("en", d.enabled);
    p.putString("host", d.host);
    p.putUInt("port", d.port);
    p.putString("user", d.user);
    p.putString("pass", d.pass);
    p.putString("prefix", d.prefix);
    p.putUInt("int", d.interval_s);
    p.putBool("disc", d.discovery);
  }
  s_cfg.enabled = p.getBool("en", false);
  p.getString("host", s_cfg.host, sizeof(s_cfg.host));
  s_cfg.port = (uint16_t)p.getUInt("port", 1883);
  p.getString("user", s_cfg.user, sizeof(s_cfg.user));
  p.getString("pass", s_cfg.pass, sizeof(s_cfg.pass));
  p.getString("prefix", s_cfg.prefix, sizeof(s_cfg.prefix));
  s_cfg.interval_s = p.getUInt("int", 30);
  s_cfg.discovery = p.getBool("disc", true);
  p.end();
  if (!s_cfg.prefix[0]) strncpy(s_cfg.prefix, "esp32heat", sizeof(s_cfg.prefix) - 1);
}

void mqtt_save_cfg(const MqttCfg& c) {
  Preferences p; p.begin("mqtt", false);
  p.putBool("en", c.enabled);
  p.putString("host", c.host);
  p.putUInt("port", c.port);
  p.putString("user", c.user);
  p.putString("pass", c.pass);
  p.putString("prefix", c.prefix);
  p.putUInt("int", c.interval_s);
  p.putBool("disc", c.discovery);
  p.end();
  s_cfg = c;
  if (s_mq.connected()) s_mq.disconnect();
  s_last_attempt = 0; s_backoff = 5000;
}

MqttCfg mqtt_get_cfg() { return s_cfg; }

MqttStatus mqtt_status() {
  MqttStatus s;
  portENTER_CRITICAL(&m_mux);
  s = s_st;
  portEXIT_CRITICAL(&m_mux);
  s.last_rx_age_s = s_last_rx ? (millis() - s_last_rx) / 1000 : 0;
  return s;
}

void mqtt_request_discovery() { s_disc_pending = true; }

bool mqtt_take_cmd(heat::ControlCommand& out) {
  bool have;
  portENTER_CRITICAL(&c_mux);
  have = s_have_cmd;
  if (have) { out = s_pending_cmd; s_have_cmd = false; }
  portEXIT_CRITICAL(&c_mux);
  return have;
}

bool mqtt_take_source(uint8_t& out) {
  bool have;
  portENTER_CRITICAL(&c_mux);
  have = (s_pending_source != 0xFF);
  if (have) { out = s_pending_source; s_pending_source = 0xFF; }
  portEXIT_CRITICAL(&c_mux);
  return have;
}

bool mqtt_take_ack() {
  bool have;
  portENTER_CRITICAL(&c_mux);
  have = s_ack_req; s_ack_req = false;
  portEXIT_CRITICAL(&c_mux);
  return have;
}

// ---------- приём ----------

static bool topic_is(const char* topic, const char* suffix) {
  size_t pl = strlen(s_cfg.prefix);
  if (strncmp(topic, s_cfg.prefix, pl)) return false;
  if (topic[pl] != '/') return false;
  return strcmp(topic + pl + 1, suffix) == 0;
}

static void enqueue_set(float room_sp, bool has_room, float cool_sp, bool has_cool,
                        heat::Mode mode, bool has_mode) {
  heat::ControlCommand cmd;
  cmd.type = heat::CmdType::SET;
  cmd.priority = (uint8_t)heat::CmdSource::HA;
  cmd.ttl_ms = 0;
  if (has_room) { cmd.ov.has_room_sp = true; cmd.ov.room_sp = room_sp; }
  if (has_cool) { cmd.ov.has_cool_sp = true; cmd.ov.cool_sp = cool_sp; }
  if (has_mode) { cmd.ov.has_mode = true;    cmd.ov.mode = mode; }
  portENTER_CRITICAL(&c_mux);
  s_pending_cmd = cmd; s_have_cmd = true;
  portEXIT_CRITICAL(&c_mux);
}

static void on_msg(char* topic, uint8_t* payload, unsigned int len) {
  portENTER_CRITICAL(&m_mux);
  s_st.rx++;
  portEXIT_CRITICAL(&m_mux);
  s_last_rx = millis();

  char buf[512];
  unsigned int n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
  memcpy(buf, payload, n);
  buf[n] = 0;

  // Мост точно жив, если пришло любое сообщение устройства — независимо от
  // того, что и в каком формате публикуется в zigbee2mqtt/bridge/state.
  if (!strncmp(topic, "zigbee2mqtt/", 12) && strcmp(topic, "zigbee2mqtt/bridge/state")) {
    sensor_map_ha_bridge(true);
  }

  if (!strcmp(topic, "homeassistant/status")) {
    if (!strcmp(buf, "online")) s_disc_pending = true;
    return;
  }

  // Состояние моста: если лёг — все источники из HA недостоверны.
  if (!strcmp(topic, "zigbee2mqtt/bridge/state")) {
    bool on = !strcmp(buf, "online");
    sensor_map_ha_bridge(on);
    Serial.printf("[MQTT] мост zigbee2mqtt %s\n", buf);
    return;
  }

  // Availability конкретного датчика.
  {
    const char* suf = "/availability";
    size_t tl = strlen(topic), sl = strlen(suf);
    if (tl > sl && !strcmp(topic + tl - sl, suf)) {
      char base[128];
      size_t bl = tl - sl;
      if (bl < sizeof(base)) {
        memcpy(base, topic, bl); base[bl] = 0;
        sensor_map_ha_alive(base, !strcmp(buf, "online"));
      }
      return;
    }
  }

  if (topic_is(topic, "cmd/ack")) {
    portENTER_CRITICAL(&c_mux); s_ack_req = true; portEXIT_CRITICAL(&c_mux);
    Serial.println("[MQTT] ack из HA");
    return;
  }
  if (topic_is(topic, "cmd/room_sp")) {
    float v = strtof(buf, nullptr);
    if (v >= 10.0f && v <= 30.0f) { enqueue_set(v, true, 0, false, heat::Mode::AUTO, false);
      Serial.printf("[MQTT] уставка комнаты %.2f\n", (double)v); }
    else set_err("room_sp out of range");
    return;
  }
  if (topic_is(topic, "cmd/cool_sp")) {
    float v = strtof(buf, nullptr);
    if (v >= g_cfg.cool_min && v <= g_cfg.cool_max) { enqueue_set(0, false, v, true, heat::Mode::AUTO, false);
      Serial.printf("[MQTT] уставка теплоносителя %.1f\n", (double)v); }
    else set_err("cool_sp out of range");
    return;
  }
  if (topic_is(topic, "cmd/mode")) {
    heat::Mode m;
    if      (!strcmp(buf, "AUTO"))   m = heat::Mode::AUTO;
    else if (!strcmp(buf, "MANUAL")) m = heat::Mode::MANUAL;
    else if (!strcmp(buf, "OFF"))    m = heat::Mode::OFF;
    else if (!strcmp(buf, "SUMMER")) m = heat::Mode::SUMMER;
    else { set_err("bad mode"); return; }
    enqueue_set(0, false, 0, false, m, true);
    Serial.printf("[MQTT] режим %s\n", buf);
    return;
  }
  if (topic_is(topic, "cmd/source")) {
    uint8_t s;
    if      (!strcmp(buf, "ROOM"))    s = (uint8_t)heat::Source::ROOM;
    else if (!strcmp(buf, "COOLANT")) s = (uint8_t)heat::Source::COOLANT;
    else { set_err("bad source"); return; }
    portENTER_CRITICAL(&c_mux); s_pending_source = s; portEXIT_CRITICAL(&c_mux);
    Serial.printf("[MQTT] источник %s\n", buf);
    return;
  }

  // Значение датчика: JSON Zigbee2MQTT.
  JsonDocument doc;
  if (deserializeJson(doc, buf)) { set_err("bad json"); return; }
  float t = doc["temperature"] | NAN;
  if (t != t) {
    // Обновление влажности/батареи без температуры — датчик жив, значение держим.
    sensor_map_ha_touch(topic);
    return;
  }
  sensor_map_ha_set(topic, t);
}

// ---------- публикация ----------

static const char* mode_name(heat::Mode m) {
  switch (m) {
    case heat::Mode::AUTO:   return "AUTO";
    case heat::Mode::MANUAL: return "MANUAL";
    case heat::Mode::OFF:    return "OFF";
    case heat::Mode::SUMMER: return "SUMMER";
    case heat::Mode::MAINT:  return "MAINT";
    default: return "?";
  }
}

static const char* fsm_name(heat::FsmState s) {
  static const char* n[] = {"BOOT","SELFTEST","STANDBY","PUMP_LEAD","HEAT_ON","PUMP_LAG",
                            "PUMP_EXERCISE","FROST","FAULT","MAINT","OTA","PWR_FAIL","OFF_SUMMER"};
  uint8_t i = (uint8_t)s;
  return i < 13 ? n[i] : "?";
}

static void publish_state() {
  StateSnapshot s = state_get();
  auto net = net_status();

  JsonDocument doc;
  doc["fsm"]    = fsm_name(s.fsm);
  doc["mode"]   = mode_name(s.mode);
  doc["source"] = (g_cfg.source == heat::Source::ROOM) ? "ROOM" : "COOLANT";
  doc["tb"]     = s.t_boiler;
  doc["ts"]     = s.t_supply;
  doc["tr"]     = s.t_return;
  doc["room"]   = s.t_room;
  doc["out"]    = s.t_out;
  doc["target"] = s.cool_target;
  doc["emf"]    = s.emf_mv;
  doc["gas"]    = s.gas ? 1 : 0;
  doc["pump"]   = s.pump ? 1 : 0;
  doc["mains"]  = s.mains ? 1 : 0;
  doc["flame"]  = s.flame ? 1 : 0;
  doc["room_sp"] = s.room_setpoint;
  doc["cool_sp"] = s.cool_setpoint;
  doc["gas_cyc"] = s.gas_cycles;
  doc["pump_cyc"] = s.pump_cycles;
  doc["gas_h"]  = s.gas_hours;
  doc["pump_h"] = s.pump_hours;
  doc["rssi"]   = net.rssi;
  doc["heap"]   = (uint32_t)ESP.getFreeHeap();
  doc["uptime"] = millis() / 1000;
  doc["fw"]     = net_fw_version();

  char fb[16], pb[16];
  snprintf(fb, sizeof(fb), "0x%08lX", (unsigned long)s.faults);
  snprintf(pb, sizeof(pb), "0x%08lX", (unsigned long)s.permit_mask);
  doc["faults"] = fb;
  doc["permit"] = pb;
  doc["problem"] = heat::heat_inhibited(s.faults) ? 1 : 0;

  char buf[1024];
  size_t n = serializeJson(doc, buf, sizeof(buf));
  char topic[80];
  snprintf(topic, sizeof(topic), "%s/state", s_cfg.prefix);
  if (s_mq.publish(topic, buf, n)) {
    portENTER_CRITICAL(&m_mux); s_st.tx++; portEXIT_CRITICAL(&m_mux);
  } else set_err("state publish failed");
}

static void subscribe_all() {
  char topic[128];
  const char* subs[] = {"cmd/room_sp","cmd/cool_sp","cmd/mode","cmd/source","cmd/ack"};
  for (auto s : subs) {
    snprintf(topic, sizeof(topic), "%s/%s", s_cfg.prefix, s);
    s_mq.subscribe(topic);
  }
  s_mq.subscribe("homeassistant/status");
  s_mq.subscribe("zigbee2mqtt/bridge/state");

  const char* tops[8];
  uint8_t n = sensor_map_topics(tops, 8);
  for (uint8_t i = 0; i < n; i++) {
    s_mq.subscribe(tops[i]);
    char av[128];
    snprintf(av, sizeof(av), "%s/availability", tops[i]);
    s_mq.subscribe(av);
    Serial.printf("[MQTT] подписка: %s (+availability)\n", tops[i]);
  }
  if (!n) Serial.println("[MQTT] датчиков из HA не привязано (bind add ROOM HA <топик>)");
}

static bool connect_once() {
  char node[24];
  snprintf(node, sizeof(node), "esp32heat-%04X", (uint16_t)(ESP.getEfuseMac() & 0xFFFF));
  char lwt[80];
  snprintf(lwt, sizeof(lwt), "%s/status", s_cfg.prefix);

  bool ok;
  if (s_cfg.user[0])
    ok = s_mq.connect(node, s_cfg.user, s_cfg.pass, lwt, 1, true, "offline");
  else
    ok = s_mq.connect(node, nullptr, nullptr, lwt, 1, true, "offline");
  if (!ok) { set_err("connect failed"); return false; }

  s_mq.publish(lwt, "online", true);
  subscribe_all();
  publish_state();
  s_last_pub = millis();
  s_disc_pending = s_cfg.discovery;
  portENTER_CRITICAL(&m_mux);
  s_st.connected = true;
  s_st.last_error[0] = 0;
  portEXIT_CRITICAL(&m_mux);
  Serial.printf("[MQTT] подключен к %s:%u, префикс %s\n", s_cfg.host, s_cfg.port, s_cfg.prefix);
  return true;
}

void mqtt_init() {
  mqtt_load_cfg();
  s_mq.setBufferSize(2048);
  s_mq.setCallback(on_msg);
  s_mq.setKeepAlive(30);
  s_mq.setSocketTimeout(5);
  if (s_cfg.enabled && s_cfg.host[0])
    s_mq.setServer(s_cfg.host, s_cfg.port);
}

struct DiscEnt { const char* comp; const char* oid; const char* name; const char* body; };

// %s в body — префикс (может повторяться, лишних аргументов не бывает).
static const DiscEnt DISC[] = {
 {"number","room_sp","Уставка комнаты",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.room_sp}}\","
   "\"command_topic\":\"%s/cmd/room_sp\",\"min\":10,\"max\":30,\"step\":0.5,"
   "\"unit_of_measurement\":\"°C\",\"device_class\":\"temperature\",\"mode\":\"slider\","
   "\"optimistic\":true"},
 {"number","cool_sp","Уставка теплоносителя",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.cool_sp}}\","
   "\"command_topic\":\"%s/cmd/cool_sp\",\"min\":33,\"max\":80,\"step\":1,"
   "\"unit_of_measurement\":\"°C\",\"device_class\":\"temperature\",\"mode\":\"slider\","
   "\"optimistic\":true"},
 {"select","mode","Режим",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.mode}}\","
   "\"command_topic\":\"%s/cmd/mode\",\"options\":[\"AUTO\",\"MANUAL\",\"OFF\",\"SUMMER\"]"},
 {"select","source","Источник управления",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.source}}\","
   "\"command_topic\":\"%s/cmd/source\",\"options\":[\"ROOM\",\"COOLANT\"]"},
 {"button","ack","Квитировать аварии",
   "\"command_topic\":\"%s/cmd/ack\",\"payload_press\":\"1\",\"entity_category\":\"config\""},
 {"sensor","boiler","Котёл",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.tb}}\","
   "\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\",\"state_class\":\"measurement\""},
 {"sensor","supply","Подача",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.ts}}\","
   "\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\",\"state_class\":\"measurement\""},
 {"sensor","return","Обратка",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.tr}}\","
   "\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\",\"state_class\":\"measurement\""},
 {"sensor","room","Комната",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.room}}\","
   "\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\",\"state_class\":\"measurement\""},
 {"sensor","out","Улица",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.out}}\","
   "\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\",\"state_class\":\"measurement\""},
 {"sensor","target","Цель теплоносителя",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.target}}\","
   "\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\""},
 {"sensor","emf","ЭДС реле",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.emf}}\","
   "\"unit_of_measurement\":\"мВ\",\"entity_category\":\"diagnostic\",\"state_class\":\"measurement\""},
 {"sensor","rssi","RSSI",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.rssi}}\","
   "\"device_class\":\"signal_strength\",\"unit_of_measurement\":\"dBm\",\"entity_category\":\"diagnostic\""},
 {"sensor","heap","Свободная память",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.heap}}\","
   "\"unit_of_measurement\":\"B\",\"entity_category\":\"diagnostic\""},
 {"sensor","uptime","Аптайм",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.uptime}}\","
   "\"device_class\":\"duration\",\"unit_of_measurement\":\"s\",\"entity_category\":\"diagnostic\""},
 {"binary_sensor","flame","Пламя",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.flame}}\","
   "\"device_class\":\"heat\",\"payload_on\":\"1\",\"payload_off\":\"0\""},
 {"binary_sensor","problem","Авария",
   "\"state_topic\":\"%s/state\",\"value_template\":\"{{value_json.problem}}\","
   "\"device_class\":\"problem\",\"payload_on\":\"1\",\"payload_off\":\"0\""},
};
static const uint8_t DISC_N = sizeof(DISC) / sizeof(DISC[0]);

static void publish_disc_one(uint8_t i) {
  if (i >= DISC_N) return;
  char node[24];
  snprintf(node, sizeof(node), "esp32heat-%04X", (uint16_t)(ESP.getEfuseMac() & 0xFFFF));
  char topic[110];
  snprintf(topic, sizeof(topic), "homeassistant/%s/%s/%s/config", DISC[i].comp, node, DISC[i].oid);
  char body[512];
  snprintf(body, sizeof(body), DISC[i].body, s_cfg.prefix, s_cfg.prefix, s_cfg.prefix, s_cfg.prefix);
  char payload[900];
  snprintf(payload, sizeof(payload),
    "{\"name\":\"%s\",\"unique_id\":\"%s_%s\",\"availability_topic\":\"%s/status\","
    "\"payload_available\":\"online\",\"payload_not_available\":\"offline\","
    "\"device\":{\"identifiers\":[\"%s\"],\"name\":\"ESP32Heat\",\"model\":\"ESP32-S3 DevKit\","
    "\"manufacturer\":\"ESP32Heat\",\"sw_version\":\"%s\"},%s}",
    DISC[i].name, node, DISC[i].oid, s_cfg.prefix, node, net_fw_version(), body);
  if (!s_mq.publish(topic, payload, true)) set_err("discovery publish failed");
}

void mqtt_task(void*) {
  esp_task_wdt_add(nullptr);
  for (;;) {
    uint32_t now = millis();

    if (hal_io_paused() || !s_cfg.enabled || !s_cfg.host[0]) {
      if (s_mq.connected()) s_mq.disconnect();
      portENTER_CRITICAL(&m_mux); s_st.connected = false; portEXIT_CRITICAL(&m_mux);
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    bool sta = (WiFi.status() == WL_CONNECTED);
    if (!sta) {
      if (s_mq.connected()) s_mq.disconnect();
      portENTER_CRITICAL(&m_mux); s_st.connected = false; portEXIT_CRITICAL(&m_mux);
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    if (!s_mq.connected()) {
      if (now - s_last_attempt >= s_backoff) {
        s_last_attempt = now;
        s_mq.setServer(s_cfg.host, s_cfg.port);
        if (!connect_once()) {
          s_backoff = s_backoff * 2; if (s_backoff > 60000) s_backoff = 60000;
          portENTER_CRITICAL(&m_mux); s_st.reconnects++; portEXIT_CRITICAL(&m_mux);
        } else {
          s_backoff = 5000;
        }
      }
    } else {
      s_mq.loop();
      if (now - s_last_pub >= s_cfg.interval_s * 1000UL) {
        s_last_pub = now;
        publish_state();
      }
      // Быстрая публикация после команды из Ха: стейт контроллера
      // обновляется ~раз в секунду, поэтому публикуем с задержкой.
      if (s_force_pub_ms && (now - s_force_pub_ms) >= 1200) {
        publish_state();
        s_last_pub = now;
        s_force_pub_ms = 0;
      }
      if (s_disc_pending && s_cfg.discovery) {
        if (now - s_last_disc >= 60) {
          s_last_disc = now;
          publish_disc_one(s_disc_idx);
          s_disc_idx++;
          if (s_disc_idx >= DISC_N) {
            s_disc_idx = 0;
            s_disc_pending = false;
            Serial.println("[MQTT] discovery: сущности опубликованы");
          }
        }
      }
    }

    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void mqtt_dump() {
  auto s = mqtt_status();
  Serial.printf("enabled=%d host=%s:%u user=%s prefix=%s interval=%lus discovery=%d\n",
                s_cfg.enabled, s_cfg.host, s_cfg.port, s_cfg.user, s_cfg.prefix,
                (unsigned long)s_cfg.interval_s, s_cfg.discovery);
  Serial.printf("connected=%d reconnects=%lu rx=%lu tx=%lu last_rx=%lus\n",
                s.connected, (unsigned long)s.reconnects,
                (unsigned long)s.rx, (unsigned long)s.tx,
                (unsigned long)s.last_rx_age_s);
  if (s.last_error[0]) Serial.printf("ошибка: %s\n", s.last_error);
}