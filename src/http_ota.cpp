#include "http_server.h"
#include "ota_mgr.h"
#include "../lib/ota_guard/ota_sig.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <string.h>

// Подпись передаётся заголовком X-OTA-Sig в base64 (108 байт -> 144 символа).
// Тело запроса — сырой образ прошивки, Content-Type: application/octet-stream.
// Это отклонение от openapi.yaml (там multipart); контракт обновим.

static bool s_auth_ok = false;
static bool s_started = false;
static const char* s_err = nullptr;

static int b64val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static bool b64decode(const char* in, size_t inlen, uint8_t* out, size_t cap, size_t& outlen) {
  outlen = 0;
  uint32_t acc = 0; int bits = 0;
  for (size_t i = 0; i < inlen; i++) {
    char c = in[i];
    if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
    int v = b64val(c);
    if (v < 0) return false;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (outlen >= cap) return false;
      out[outlen++] = (uint8_t)((acc >> bits) & 0xFF);
    }
  }
  return true;
}

static void ota_on_body(AsyncWebServerRequest* req, uint8_t* data, size_t len,
                        size_t index, size_t total) {
  if (index == 0) {
    s_auth_ok = http_auth(req, true);
    s_started = false;
    s_err = nullptr;
    if (!s_auth_ok) return;

    if (!req->hasHeader("X-OTA-Sig")) { s_err = "E_NO_SIG"; return; }
    String sig = req->getHeader("X-OTA-Sig")->value();
    sig.trim();
    uint8_t env[ota::SIG_ENV_SIZE];
    size_t envlen = 0;
    if (!b64decode(sig.c_str(), sig.length(), env, sizeof(env), envlen) ||
        envlen != ota::SIG_ENV_SIZE) {
      s_err = "E_SIG_ENCODING";
      return;
    }
    if (!ota_upload_begin((uint32_t)total, env, envlen, &s_err)) return;
    s_started = true;
  }

  if (!s_auth_ok || !s_started || s_err) return;
  if (len && !ota_upload_feed(data, len, &s_err)) return;
}

static void ota_on_request(AsyncWebServerRequest* req) {
  if (!s_auth_ok) { http_send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  if (s_err) {
    int code = 400;
    if (strcmp(s_err, "E_NOT_MAINT") == 0 || strcmp(s_err, "E_HEAT_ACTIVE") == 0 ||
        strcmp(s_err, "E_FAULT_ACTIVE") == 0 || strcmp(s_err, "E_BUSY") == 0) code = 409;
    if (strcmp(s_err, "E_SIG_VERIFY") == 0 || strcmp(s_err, "E_SIG_KEY_ID") == 0) code = 403;
    http_send_err(req, code, s_err, "ota upload rejected");
    return;
  }
  const char* ferr = nullptr;
  if (!ota_upload_finish(&ferr)) {
    http_send_err(req, 400, ferr ? ferr : "E_FINISH", "ota finish failed");
    return;
  }
  OtaStatus st = ota_status();
  JsonDocument doc;
  doc["accepted"] = true;
  doc["size"] = st.expected;
  doc["restart_in_ms"] = 2000;
  auto* r = req->beginResponseStream("application/json");
  serializeJson(doc, *r);
  req->send(r);
}

static void ota_on_status(AsyncWebServerRequest* req) {
  if (!http_auth(req, false)) { http_send_err(req, 401, "E_AUTH", "unauthorized"); return; }
  OtaStatus s = ota_status();
  JsonDocument doc;
  doc["phase"] = s.phase;
  doc["received"] = s.received;
  doc["expected"] = s.expected;
  doc["pending"] = s.pending;
  doc["attempts"] = s.attempts;
  doc["max_attempts"] = s.max_attempts;
  doc["health_confirmed"] = s.health_confirmed;
  doc["health_ticks"] = s.health_ticks;
  doc["pubkeys"] = s.pubkey_count;
  doc["max_image_size"] = ota_max_image_size();
  doc["restart_pending"] = s.restart_pending;
  doc["rolled_back"] = s.rolled_back;
  if (s.error_code[0]) doc["error"] = s.error_code;
  auto* r = req->beginResponseStream("application/json");
  serializeJson(doc, *r);
  req->send(r);
}

void http_register_ota(AsyncWebServer& srv) {
  srv.on("/api/v1/ota/upload", HTTP_POST, ota_on_request, nullptr, ota_on_body);
  srv.on("/api/v1/ota/status", HTTP_GET, ota_on_status);
}