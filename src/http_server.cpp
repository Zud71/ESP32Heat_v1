#include "http_server.h"
#include "tasks.h"
#include "net_mgr.h"
#include "storage_sd.h"
#include "hal.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_system.h>
#include <string.h>
#include <stdio.h>
#include "../lib/crypto_util/crypto_util.h"
#include "../lib/control_core/core_cfg_map.h"
#include "../lib/control_core/core_cfg_meta.h"

static AsyncWebServer s_srv(80);
static AsyncWebSocket s_ws("/api/v1/ws");

static const uint32_t SESSION_TTL_MS = 24UL * 3600UL * 1000UL;
static const uint32_t PBKDF2_ITER = 20000;

struct Session { char sid[33]; char csrf[33]; uint32_t ip; uint32_t expires; bool used; };
static Session s_sess[4];
static portMUX_TYPE h_mux = portMUX_INITIALIZER_UNLOCKED;

struct LoginRate { uint32_t ip; uint32_t win_start; uint8_t n; };
static LoginRate s_rate[8];

static char s_user[32] = "admin";
static bool s_must_change = false;
static uint32_t s_last_ws = 0;
static uint32_t s_last_faults = 0;

// ---------------- утилиты ----------------
static void hex_of(const uint8_t* p, size_t n, char* out) {
  static const char* H = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[2*i] = H[p[i] >> 4]; out[2*i+1] = H[p[i] & 15]; }
  out[2*n] = 0;
}
static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
static bool hex_to(const char* s, uint8_t* out, size_t n) {
  if (strlen(s) != 2*n) return false;
  for (size_t i = 0; i < n; i++) {
    int a = hex_val(s[2*i]), b = hex_val(s[2*i+1]);
    if (a < 0 || b < 0) return false;
    out[i] = (uint8_t)((a << 4) | b);
  }
  return true;
}
static void rand_hex(char* out, size_t bytes) {
  uint8_t b[32];
  if (bytes > 32) bytes = 32;
  for (size_t i = 0; i < bytes; i++) b[i] = (uint8_t)(esp_random() & 0xFF);
  hex_of(b, bytes, out);
}

static void make_hash(const char* pass, char* out, size_t outn) {
  uint8_t salt[16], dk[32];
  for (int i = 0; i < 16; i++) salt[i] = (uint8_t)(esp_random() & 0xFF);
  cryptoutil::pbkdf2_hmac_sha256(pass, salt, 16, PBKDF2_ITER, dk, 32);
  char sh[33], dh[65];
  hex_of(salt, 16, sh); hex_of(dk, 32, dh);
  snprintf(out, outn, "pbkdf2$%lu$%s$%s", (unsigned long)PBKDF2_ITER, sh, dh);
}

static bool verify_hash(const char* pass, const char* stored) {
  if (strncmp(stored, "pbkdf2$", 7) != 0) return false;
  char buf[160]; strncpy(buf, stored, sizeof(buf)-1); buf[sizeof(buf)-1] = 0;
  char* p = buf + 7;
  char* it = strtok(p, "$"); if (!it) return false;
  char* sh = strtok(nullptr, "$"); if (!sh) return false;
  char* dh = strtok(nullptr, "$"); if (!dh) return false;
  uint8_t salt[16], want[32], got[32];
  if (!hex_to(sh, salt, 16) || !hex_to(dh, want, 32)) return false;
  uint32_t iter = (uint32_t)strtoul(it, nullptr, 10);
  if (iter == 0 || iter > 1000000) return false;
  cryptoutil::pbkdf2_hmac_sha256(pass, salt, 16, iter, got, 32);
  return cryptoutil::ct_equal(got, want, 32);
}

static void ensure_admin() {
  Preferences p; p.begin("sys", false);
  char stored[160] = {0};

  bool have_hash = p.isKey("phash");
  if (have_hash) p.getString("phash", stored, sizeof(stored));
  if (p.isKey("user")) p.getString("user", s_user, sizeof(s_user));
  if (s_user[0] == 0) strcpy(s_user, "admin");
  s_must_change = p.isKey("pinit") ? p.getBool("pinit", false) : false;

  if (!have_hash) {
    const char* alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    size_t alen = strlen(alphabet);
    char pass[16];
    for (int i = 0; i < 12; i++) pass[i] = alphabet[esp_random() % alen];
    pass[12] = 0;
    char h[160]; make_hash(pass, h, sizeof(h));
    p.putString("phash", h);
    p.putString("user", s_user);
    p.putBool("pinit", true);
    s_must_change = true;
    Serial.printf("[HTTP] сгенерирован пароль admin: %s  (смените после входа)\n", pass);
  }
  p.end();
}

// ---------------- сессии ----------------
static Session* sess_find(const char* sid) {
  uint32_t now = millis();
  for (auto& s : s_sess)
    if (s.used && strcmp(s.sid, sid) == 0 && (int32_t)(now - s.expires) < 0) return &s;
  return nullptr;
}
static void sess_kill_all() {
  portENTER_CRITICAL(&h_mux);
  for (auto& s : s_sess) s.used = false;
  portEXIT_CRITICAL(&h_mux);
}
static Session* sess_new(uint32_t ip) {
  portENTER_CRITICAL(&h_mux);
  Session* slot = nullptr;
  for (auto& s : s_sess) if (!s.used) { slot = &s; break; }
  if (!slot) slot = &s_sess[0];
  portEXIT_CRITICAL(&h_mux);
  rand_hex(slot->sid, 16);
  rand_hex(slot->csrf, 16);
  slot->ip = ip;
  slot->expires = millis() + SESSION_TTL_MS;
  slot->used = true;
  return slot;
}
uint32_t http_sessions() {
  uint32_t n = 0;
  for (auto& s : s_sess) if (s.used) n++;
  return n;
}

static bool cookie_sid(AsyncWebServerRequest* req, char* out, size_t n) {
  if (!req->hasHeader("Cookie")) return false;
  String c = req->getHeader("Cookie")->value();
  int i = c.indexOf("sid=");
  if (i < 0) return false;
  i += 4;
  int e = c.indexOf(';', i);
  String v = (e < 0) ? c.substring(i) : c.substring(i, e);
  v.trim();
  if (v.length() != 32) return false;
  strncpy(out, v.c_str(), n - 1); out[n - 1] = 0;
  return true;
}

static Session* auth(AsyncWebServerRequest* req, bool need_csrf) {
  char sid[33];
  if (!cookie_sid(req, sid, sizeof(sid))) return nullptr;
  Session* s = sess_find(sid);
  if (!s) return nullptr;
  if (need_csrf) {
    if (!req->hasHeader("X-CSRF-Token")) return nullptr;
    if (strcmp(req->getHeader("X-CSRF-Token")->value().c_str(), s->csrf) != 0) return nullptr;
  }
  s->expires = millis() + SESSION_TTL_MS;
  return s;
}

static bool rate_ok(uint32_t ip) {
  uint32_t now = millis();
  LoginRate* slot = nullptr;
  for (auto& r : s_rate) {
    if (r.ip == ip && now - r.win_start < 60000) {
      if (r.n >= 5) return false;
      r.n++; return true;
    }
    if (r.ip == 0 || now - r.win_start >= 60000) slot = &r;
  }
  if (slot) { slot->ip = ip; slot->win_start = now; slot->n = 1; }
  return true;
}

// ---------------- ответы ----------------
static void send_err(AsyncWebServerRequest* req, int code, const char* err, const char* msg) {
  JsonDocument doc;
  doc["code"] = err;
  doc["message"] = msg;
  auto* r = req->beginResponseStream("application/json");
  r->setCode(code);
  serializeJson(doc, *r);
  req->send(r);
}
static void send_doc(AsyncWebServerRequest* req, JsonDocument& doc, int code = 200) {
  auto* r = req->beginResponseStream("application/json");
  r->setCode(code);
  serializeJson(doc, *r);
  req->send(r);
}

static const char* fault_name(uint32_t bit) {
  switch (bit) {
    case heat::F_OVERTEMP: return "E_BOILER_OVERTEMP";
    case heat::F_SENSOR_BOILER: return "E_SENSOR_BOILER";
    case heat::F_CROSSCHECK: return "E_CROSSCHECK";
    case heat::F_NO_FLOW: return "E_NO_FLOW";
    case heat::F_HEARTBEAT: return "E_HEARTBEAT_LOST";
    case heat::F_CONFIG: return "E_CONFIG_CORRUPT";
    case heat::F_RELAY_NO_EFFECT: return "E_RELAY_NO_EFFECT";
    case heat::F_RELAY_WELDED: return "E_RELAY_WELDED";
    case heat::F_NO_FLAME: return "E_NO_FLAME";
    case heat::F_DIAG_ABSENT: return "E_DIAG_ABSENT";
    case heat::F_SAFETY_MISMATCH: return "E_SAFETY_MISMATCH";
    case heat::F_ROOM_ALL_LOST: return "E_ROOM_ALL_LOST";
    case heat::F_RETURN_LOW: return "E_RETURN_LOW";
    case heat::F_CONTACT_DEGRADED: return "E_CONTACT_DEGRADED";
    default: return "E_UNKNOWN";
  }
}

static void fill_state(JsonObject o, const StateSnapshot& s) {
  o["ts"] = millis() / 1000;
  o["fsm"] = (uint8_t)s.fsm;
  o["t_boiler"] = s.t_boiler;
  o["t_supply"] = s.t_supply;
  o["t_return"] = s.t_return;
  o["t_out"] = s.t_out;
  o["t_room"] = s.t_room;
  o["cool_target"] = s.cool_target;
  o["pi_trim"] = s.pi_trim;
  o["gas"] = s.gas;
  o["pump"] = s.pump;
  o["mains"] = s.mains;
  o["permit"] = s.permit;
  o["permit_mask"] = s.permit_mask;
  o["diag_available"] = s.diag_available;
  o["flame"] = s.flame;
  o["emf_mv"] = s.emf_mv;
  o["v_contact_mv"] = s.v_contact_mv;
  o["gas_cycles"] = s.gas_cycles;
  o["pump_cycles"] = s.pump_cycles;
  o["gas_hours"] = s.gas_hours;
  o["pump_hours"] = s.pump_hours;
  o["maint_left_s"] = s.maint_left_s;
  JsonArray f = o["faults"].to<JsonArray>();
  for (uint8_t b = 0; b < 32; b++) {
    uint32_t bit = 1u << b;
    if (s.faults & bit) f.add(fault_name(bit));
  }
}

// ---------------- WS ----------------
static void on_ws_event(AsyncWebSocket* server, AsyncWebSocketClient* client,
                        AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    AsyncWebServerRequest* req = (AsyncWebServerRequest*)arg;
    char sid[33];
    if (!cookie_sid(req, sid, sizeof(sid)) || !sess_find(sid)) { client->close(); return; }
    Serial.printf("[WS] client %lu connected\n", (unsigned long)client->id());
  } else if (type == WS_EVT_DISCONNECT) {
    Serial.printf("[WS] client %lu disconnected\n", (unsigned long)client->id());
  }
}

void http_ws_poll() {
  uint32_t now = millis();
  if (now - s_last_ws < 1000) return;
  s_last_ws = now;
  s_ws.cleanupClients();
  if (s_ws.count() == 0) return;

  StateSnapshot s = state_get();
  JsonDocument doc;
  doc["type"] = "state";
  fill_state(doc["data"].to<JsonObject>(), s);
  String out; serializeJson(doc, out);
  s_ws.textAll(out);

  if (s.faults != s_last_faults) {
    uint32_t changed = s.faults ^ s_last_faults;
    for (uint8_t b = 0; b < 32; b++) {
      uint32_t bit = 1u << b;
      if (!(changed & bit)) continue;
      JsonDocument ev;
      ev["type"] = "event";
      ev["data"]["code"] = fault_name(bit);
      ev["data"]["state"] = (s.faults & bit) ? "active" : "cleared";
      String e; serializeJson(ev, e);
      s_ws.textAll(e);
    }
    s_last_faults = s.faults;
  }
}

// ---------------- auth handlers ----------------
static void h_login(AsyncWebServerRequest* req, JsonVariant& json) {
  uint32_t ip = (uint32_t)req->client()->remoteIP();
  if (!rate_ok(ip)) { send_err(req, 429, "E_RATE", "too many login attempts"); return; }
  JsonObject o = json.as<JsonObject>();
  const char* user = o["user"] | "";
  const char* pass = o["pass"] | "";
  Preferences p; p.begin("sys", true);
  char stored[160]; p.getString("phash", stored, sizeof(stored));
  char u[32]; p.getString("user", u, sizeof(u));
  bool must = p.getBool("pinit", false);
  p.end();
  if (strcmp(user, u) != 0 || !verify_hash(pass, stored)) {
    send_err(req, 401, "E_AUTH", "invalid credentials"); return;
  }
  Session* s = sess_new(ip);
  JsonDocument doc;
  doc["csrf"] = s->csrf;
  doc["expires_in"] = SESSION_TTL_MS / 1000;
  doc["must_change_password"] = must;
  auto* r = req->beginResponseStream("application/json");
  char cookie[96];
  snprintf(cookie, sizeof(cookie), "sid=%s; HttpOnly; SameSite=Strict; Path=/", s->sid);
  r->addHeader("Set-Cookie", cookie);
  serializeJson(doc, *r);
  req->send(r);
}

static void h_logout(AsyncWebServerRequest* req) {
  Session* s = auth(req, true);
  if (!s) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  s->used = false;
  req->send(204);
}

static void h_password(AsyncWebServerRequest* req, JsonVariant& json) {
  Session* s = auth(req, true);
  if (!s) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  JsonObject o = json.as<JsonObject>();
  const char* oldp = o["old"] | "";
  const char* newp = o["new"] | "";
  if (strlen(newp) < 8) { send_err(req, 400, "E_BAD", "password too short"); return; }
  Preferences p; p.begin("sys", false);
  char stored[160]; p.getString("phash", stored, sizeof(stored));
  if (!verify_hash(oldp, stored)) { p.end(); send_err(req, 401, "E_AUTH", "invalid old password"); return; }
  char h[160]; make_hash(newp, h, sizeof(h));
  p.putString("phash", h);
  p.putBool("pinit", false);
  p.end();
  sess_kill_all();
  req->send(204);
}

// ---------------- state / system ----------------
static void h_state(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  JsonDocument doc;
  fill_state(doc.to<JsonObject>(), state_get());
  send_doc(req, doc);
}

static void h_info(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  JsonDocument doc;
  char id[16]; snprintf(id, sizeof(id), "%04X", (uint16_t)(ESP.getEfuseMac() & 0xFFFF));
  doc["device_id"] = id;
  doc["name"] = "ESP32Heat";
  doc["fw_version"] = net_fw_version();
  doc["api_version"] = "v1";
  doc["chip"] = ESP.getChipModel();
  doc["cores"] = ESP.getChipCores();
  doc["freq_mhz"] = ESP.getCpuFreqMHz();
  doc["flash_mb"] = ESP.getFlashChipSize() / 1048576;
  doc["psram_mb"] = ESP.getPsramSize() / 1048576;
  doc["reset_reason"] = (uint8_t)esp_reset_reason();
  doc["uptime_s"] = millis() / 1000;
  doc["build_date"] = __DATE__ " " __TIME__;
  send_doc(req, doc);
}

static void h_health(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  StateSnapshot s = state_get();
  StorageStatus sd = storage_sd_status();
  JsonDocument doc;
  doc["ok"] = (s.faults == 0);
  JsonArray f = doc["faults"].to<JsonArray>();
  for (uint8_t b = 0; b < 32; b++) { uint32_t bit = 1u<<b; if (s.faults & bit) f.add(fault_name(bit)); }
  doc["sd"] = sd.history_enabled ? "ok" : (sd.card_present ? "error" : "absent");
  doc["heap_free"] = ESP.getFreeHeap();
  doc["heap_min"] = ESP.getMinFreeHeap();
  send_doc(req, doc);
}

static void h_metrics(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  StateSnapshot s = state_get();
  NetStatus n = net_status();
  StorageStatus sd = storage_sd_status();
  JsonDocument doc;
  doc["heap_free"] = ESP.getFreeHeap();
  doc["heap_min"] = ESP.getMinFreeHeap();
  doc["psram_free"] = ESP.getFreePsram();
  doc["wifi_rssi"] = n.rssi;
  doc["wifi_reconnects"] = n.reconnects;
  doc["sd_errors"] = sd.write_errors;
  doc["relay_gas_cycles"] = s.gas_cycles;
  doc["relay_pump_cycles"] = s.pump_cycles;
  doc["relay_gas_hours"] = s.gas_hours;
  doc["relay_pump_hours"] = s.pump_hours;
  doc["sessions"] = http_sessions();
  send_doc(req, doc);
}

// ---------------- net ----------------
static void h_net_status(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  NetStatus n = net_status();
  JsonDocument doc;
  doc["sta"] = n.sta_connected ? "connected" : "disconnected";
  doc["ip"] = n.ip;
  doc["rssi"] = n.rssi;
  doc["ap"] = n.ap_active;
  doc["ap_ssid"] = n.ap_ssid;
  doc["ap_ip"] = n.ap_ip;
  doc["ap_clients"] = n.ap_clients;
  doc["mdns"] = n.mdns;
  send_doc(req, doc);
}

static void h_wifi_get(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  NetCfg c = net_get_cfg();
  JsonDocument doc;
  doc["ssid"] = c.ssid;
  doc["pass"] = "***";
  doc["dhcp"] = c.dhcp;
  doc["ip"] = c.ip;
  doc["mask"] = c.mask;
  doc["gw"] = c.gw;
  doc["hostname"] = c.hostname;
  send_doc(req, doc);
}

static void h_wifi_put(AsyncWebServerRequest* req, JsonVariant& json) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  NetCfg c = net_get_cfg();
  JsonObject o = json.as<JsonObject>();
  if (o["ssid"].is<const char*>()) strncpy(c.ssid, o["ssid"], sizeof(c.ssid)-1);
  if (o["pass"].is<const char*>() && strcmp(o["pass"], "***") != 0) strncpy(c.pass, o["pass"], sizeof(c.pass)-1);
  if (o["dhcp"].is<bool>()) c.dhcp = o["dhcp"];
  if (o["ip"].is<const char*>()) strncpy(c.ip, o["ip"], sizeof(c.ip)-1);
  if (o["mask"].is<const char*>()) strncpy(c.mask, o["mask"], sizeof(c.mask)-1);
  if (o["gw"].is<const char*>()) strncpy(c.gw, o["gw"], sizeof(c.gw)-1);
  if (o["hostname"].is<const char*>()) strncpy(c.hostname, o["hostname"], sizeof(c.hostname)-1);
  net_save_cfg(c);
  req->send(200, "application/json", "{\"ok\":true}");
}

static void h_scan_post(AsyncWebServerRequest* req) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  if (!net_scan_start()) { send_err(req, 409, "E_BUSY", "scan already running"); return; }
  req->send(202, "application/json", "{\"started\":true}");
}

static void h_scan_get(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  NetScanAp list[20];
  uint32_t n = net_scan_get(list, 20);
  JsonDocument doc;
  doc["busy"] = net_scan_busy();
  JsonArray a = doc["results"].to<JsonArray>();
  for (uint32_t i = 0; i < n; i++) {
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = list[i].ssid;
    o["rssi"] = list[i].rssi;
    o["secure"] = list[i].secure;
  }
  send_doc(req, doc);
}

// ---------------- control ----------------
static const char* mode_name(heat::Mode m) {
  switch (m) {
    case heat::Mode::AUTO:   return "AUTO";
    case heat::Mode::MANUAL: return "MANUAL";
    case heat::Mode::OFF:    return "OFF";
    case heat::Mode::SUMMER: return "SUMMER";
    case heat::Mode::MAINT:  return "MAINT";
    default: return "AUTO";
  }
}

static bool mode_from_name(const char* s, heat::Mode& out) {
  if (strcmp(s, "AUTO") == 0)   { out = heat::Mode::AUTO;   return true; }
  if (strcmp(s, "MANUAL") == 0) { out = heat::Mode::MANUAL; return true; }
  if (strcmp(s, "OFF") == 0)    { out = heat::Mode::OFF;    return true; }
  if (strcmp(s, "SUMMER") == 0) { out = heat::Mode::SUMMER; return true; }
  return false;
}

static void h_control_get(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  StateSnapshot s = state_get();
  JsonDocument doc;
  doc["mode"] = mode_name(s.mode);
  doc["room_setpoint"] = s.room_setpoint;
  doc["cool_setpoint"] = s.cool_setpoint;
  doc["cool_target"] = s.cool_target;
  doc["fsm"] = (uint8_t)s.fsm;
  doc["gas"] = s.gas;
  doc["pump"] = s.pump;
  doc["permit"] = s.permit;
  doc["permit_mask"] = s.permit_mask;
  doc["override_active"] = s.override_active;
  doc["override_left_s"] = s.override_left_s;
  doc["maint_left_s"] = s.maint_left_s;
  JsonArray f = doc["faults"].to<JsonArray>();
  for (uint8_t b = 0; b < 32; b++) {
    uint32_t bit = 1u << b;
    if (s.faults & bit) f.add(fault_name(bit));
  }
  send_doc(req, doc);
}

static void h_control_put(AsyncWebServerRequest* req, JsonVariant& json) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  JsonObject o = json.as<JsonObject>();
  heat::ControlCommand cmd;
  cmd.type = heat::CmdType::SET;

  if (o["mode"].is<const char*>()) {
    const char* mn = o["mode"];
    if (strcmp(mn, "MAINT") == 0) {
      send_err(req, 403, "E_LOCAL_ONLY", "MAINT доступен только локально"); return;
    }
    heat::Mode m;
    if (!mode_from_name(mn, m)) { send_err(req, 400, "E_BAD", "unknown mode"); return; }
    cmd.ov.has_mode = true; cmd.ov.mode = m;
  }
  if (o["room_setpoint"].is<float>()) {
    float v = o["room_setpoint"].as<float>();
    if (v < 5.0f || v > 30.0f) { send_err(req, 400, "E_BAD", "room_setpoint 5..30"); return; }
    cmd.ov.has_room_sp = true; cmd.ov.room_sp = v;
  }
  if (o["cool_setpoint"].is<float>()) {
    float v = o["cool_setpoint"].as<float>();
    if (v < 33.0f || v > 85.0f) { send_err(req, 400, "E_BAD", "cool_setpoint 33..85"); return; }
    cmd.ov.has_cool_sp = true; cmd.ov.cool_sp = v;
  }
  if (o["ttl_s"].is<int>()) {
    int t = o["ttl_s"].as<int>();
    if (t < 0 || t > 86400) { send_err(req, 400, "E_BAD", "ttl_s 0..86400"); return; }
    cmd.ttl_ms = (uint32_t)t * 1000UL;
  }
  if (!cmd.ov.has_mode && !cmd.ov.has_room_sp && !cmd.ov.has_cool_sp) {
    send_err(req, 400, "E_BAD", "nothing to set"); return;
  }
  control_enqueue(cmd);
  req->send(202, "application/json", "{\"accepted\":true}");
}

static void h_control_stop(AsyncWebServerRequest* req) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  heat::ControlCommand cmd;
  cmd.type = heat::CmdType::STOP;
  control_enqueue(cmd);
  Serial.println("[CTRL] STOP: газ гасится немедленно");
  req->send(202, "application/json", "{\"accepted\":true,\"mode\":\"OFF\"}");
}

static void h_control_ack(AsyncWebServerRequest* req) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  uint32_t cleared = faults_ack();
  StateSnapshot s = state_get();
  JsonDocument doc;
  JsonArray c = doc["cleared"].to<JsonArray>();
  JsonArray r = doc["remaining"].to<JsonArray>();
  for (uint8_t b = 0; b < 32; b++) {
    uint32_t bit = 1u << b;
    if (cleared & bit) c.add(fault_name(bit));
    if (s.faults & bit) r.add(fault_name(bit));
  }
  send_doc(req, doc);
}

static void h_control_clear(AsyncWebServerRequest* req) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  heat::ControlCommand cmd;
  cmd.type = heat::CmdType::CLEAR;
  control_enqueue(cmd);
  req->send(202, "application/json", "{\"accepted\":true}");
}

// ---------------- config ----------------
static void cfg_fill_json(JsonObject o, const heat::Config& cfg) {
#define GF(j,ns,k,f,d) o[j] = cfg.f;
  HEAT_CFG_F(GF) HEAT_CFG_U(GF) HEAT_CFG_C(GF) HEAT_CFG_B(GF)
#undef GF
#define GE(j,ns,k,f,d) o[j] = heat::cfg_enum_name(j, (uint8_t)cfg.f);
  HEAT_CFG_E(GE)
#undef GE
  o["cfg.version"] = HEAT_CFG_VERSION;
}

static bool cfg_apply_one(heat::Config& cfg, const char* key, JsonVariantConst v,
                          char* err, size_t errn) {
  const heat::CfgMeta* m = heat::cfg_meta_find(key);
  if (!m) { snprintf(err, errn, "unknown key: %s", key); return false; }

  if (m->kind == 'F') {
    if (!v.is<float>()) { snprintf(err, errn, "%s: number expected", key); return false; }
    float x = v.as<float>();
    if (x < m->min || x > m->max) { snprintf(err, errn, "%s: out of range", key); return false; }
#define AF(j,ns,k,f,d) if (strcmp(key,j)==0) { cfg.f = x; return true; }
    HEAT_CFG_F(AF)
#undef AF
  } else if (m->kind == 'U' || m->kind == 'C') {
    if (!v.is<int>()) { snprintf(err, errn, "%s: integer expected", key); return false; }
    int64_t x = v.as<int64_t>();
    if (x < (int64_t)m->min || x > (int64_t)m->max) { snprintf(err, errn, "%s: out of range", key); return false; }
#define AU(j,ns,k,f,d) if (strcmp(key,j)==0) { cfg.f = (uint32_t)x; return true; }
    HEAT_CFG_U(AU)
#undef AU
#define AC(j,ns,k,f,d) if (strcmp(key,j)==0) { cfg.f = (uint8_t)x; return true; }
    HEAT_CFG_C(AC)
#undef AC
  } else if (m->kind == 'B') {
    if (!v.is<bool>()) { snprintf(err, errn, "%s: bool expected", key); return false; }
    bool b = v.as<bool>();
#define AB(j,ns,k,f,d) if (strcmp(key,j)==0) { cfg.f = b; return true; }
    HEAT_CFG_B(AB)
#undef AB
  } else if (m->kind == 'E') {
    if (!v.is<const char*>()) { snprintf(err, errn, "%s: string expected", key); return false; }
    int idx = heat::cfg_enum_index(key, v.as<const char*>());
    if (idx < 0) { snprintf(err, errn, "%s: bad enum value", key); return false; }
#define AE(j,ns,k,f,d) if (strcmp(key,j)==0) { cfg.f = (decltype(cfg.f))idx; return true; }
    HEAT_CFG_E(AE)
#undef AE
  }
  snprintf(err, errn, "%s: not applicable", key);
  return false;
}

static void h_config_get(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  JsonDocument doc;
  cfg_fill_json(doc.to<JsonObject>(), g_cfg);
  send_doc(req, doc);
}

static void h_config_export(AsyncWebServerRequest* req) {
  if (!auth(req, false)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  JsonDocument doc;
  cfg_fill_json(doc.to<JsonObject>(), g_cfg);
  auto* r = req->beginResponseStream("application/json");
  r->addHeader("Content-Disposition", "attachment; filename=esp32heat-config.json");
  serializeJson(doc, *r);
  req->send(r);
}

static void config_apply_request(AsyncWebServerRequest* req, JsonVariant& json) {
  JsonObject o = json.as<JsonObject>();
  heat::Config tmp = g_cfg;
  char err[96] = {0};
  bool any = false;
  for (JsonPair kv : o) {
    const char* key = kv.key().c_str();
    if (strcmp(key, "cfg.version") == 0) continue;
    if (!cfg_apply_one(tmp, key, kv.value(), err, sizeof(err))) {
      send_err(req, 400, "E_BAD", err); return;
    }
    any = true;
  }
  if (!any) { send_err(req, 400, "E_BAD", "empty config"); return; }
  if (!heat::cfg_validate(tmp)) {
    send_err(req, 400, "E_INVARIANT", "config invariants violated"); return;
  }
  g_cfg = tmp;
  cfg_reconfigure();
  cfg_request_save();     // запись NVS делает loop() под flash-lock, не блокируя async_tcp
  req->send(200, "application/json", "{\"ok\":true}");
}

static void h_config_put(AsyncWebServerRequest* req, JsonVariant& json) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  config_apply_request(req, json);
}

static void h_config_import(AsyncWebServerRequest* req, JsonVariant& json) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  config_apply_request(req, json);
}

static void h_config_factory(AsyncWebServerRequest* req) {
  if (!auth(req, true)) { send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  hal_flash_lock();
  cfg_factory_reset();
  hal_flash_unlock();
  cfg_reconfigure();
  req->send(202, "application/json", "{\"accepted\":true}");
}

static void h_root(AsyncWebServerRequest* req) {
  String html =
    "<!doctype html><meta charset=utf-8><title>ESP32Heat</title>"
    "<h1>ESP32Heat</h1><p>Прошивка " + String(net_fw_version()) + "</p>"
    "<p>API: <a href='/api/v1/state'>/api/v1/state</a> (требуется вход)</p>"
    "<p>SPA появится в P1-g.</p>";
  req->send(200, "text/html; charset=utf-8", html);
}

bool http_auth(AsyncWebServerRequest* req, bool need_csrf) {
  return auth(req, need_csrf) != nullptr;
}

void http_send_err(AsyncWebServerRequest* req, int code, const char* err, const char* msg) {
  send_err(req, code, err, msg);
}

void http_init() {
  ensure_admin();
  s_ws.onEvent(on_ws_event);
  s_srv.addHandler(&s_ws);

  auto* login = new AsyncCallbackJsonWebHandler("/api/v1/auth/login", h_login);
  login->setMethod(HTTP_POST);
  s_srv.addHandler(login);

  auto* pass = new AsyncCallbackJsonWebHandler("/api/v1/auth/password", h_password);
  pass->setMethod(HTTP_POST);
  s_srv.addHandler(pass);

  auto* wput = new AsyncCallbackJsonWebHandler("/api/v1/net/wifi", h_wifi_put);
  wput->setMethod(HTTP_PUT);
  s_srv.addHandler(wput);

  auto* cput = new AsyncCallbackJsonWebHandler("/api/v1/control", h_control_put);
  cput->setMethod(HTTP_PUT);
  s_srv.addHandler(cput);

  auto* cfgput = new AsyncCallbackJsonWebHandler("/api/v1/config", h_config_put);
  cfgput->setMethod(HTTP_PUT);
  s_srv.addHandler(cfgput);

  auto* cfgimp = new AsyncCallbackJsonWebHandler("/api/v1/config/import", h_config_import);
  cfgimp->setMethod(HTTP_POST);
  s_srv.addHandler(cfgimp);

  s_srv.on("/api/v1/auth/logout", HTTP_POST, h_logout);
  s_srv.on("/api/v1/state", HTTP_GET, h_state);
  s_srv.on("/api/v1/system/info", HTTP_GET, h_info);
  s_srv.on("/api/v1/system/health", HTTP_GET, h_health);
  s_srv.on("/api/v1/system/metrics", HTTP_GET, h_metrics);
  s_srv.on("/api/v1/net/status", HTTP_GET, h_net_status);
  s_srv.on("/api/v1/net/wifi", HTTP_GET, h_wifi_get);
  s_srv.on("/api/v1/net/wifi/scan", HTTP_POST, h_scan_post);
  s_srv.on("/api/v1/net/wifi/scan", HTTP_GET, h_scan_get);
  s_srv.on("/api/v1/control", HTTP_GET, h_control_get);
  s_srv.on("/api/v1/control/stop", HTTP_POST, h_control_stop);
  s_srv.on("/api/v1/control/ack", HTTP_POST, h_control_ack);
  s_srv.on("/api/v1/control/override/clear", HTTP_POST, h_control_clear);
  s_srv.on("/api/v1/config", HTTP_GET, h_config_get);
  s_srv.on("/api/v1/config/export", HTTP_GET, h_config_export);
  s_srv.on("/api/v1/config/factory-reset", HTTP_POST, h_config_factory);
  s_srv.on("/legacy", HTTP_GET, h_root);

  void web_ui_register(AsyncWebServer& srv);
  web_ui_register(s_srv);
  http_register_ota(s_srv);

  s_srv.onNotFound([](AsyncWebServerRequest* req) {
    send_err(req, 404, "E_NOTFOUND", "not found");
  });

  s_srv.begin();
  Serial.println("[HTTP] server on :80");
}



