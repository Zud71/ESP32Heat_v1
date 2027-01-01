#include "net_mgr.h"
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <esp_system.h>
#include <string.h>
#include <stdio.h>

static const char* FW_VER = "0.4.0";
const char* net_fw_version() { return FW_VER; }

static NetCfg s_cfg;
static NetStatus s_st;
static portMUX_TYPE n_mux = portMUX_INITIALIZER_UNLOCKED;

static char s_ap_pass[24] = {0};
static char s_ap_ssid[33] = {0};

static uint32_t s_last_attempt = 0;
static uint32_t s_backoff = 5000;
static uint32_t s_lost_since = 0;
static uint32_t s_ap_started = 0;
static uint32_t s_ap_block_until = 0;
static bool s_mdns_up = false;

static NetScanAp s_scan[20];
static uint32_t s_scan_n = 0;
static bool s_scan_busy = false;

static void ip_str(const IPAddress& a, char* out, size_t n) {
  snprintf(out, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
}

static void cfg_defaults(NetCfg& c) {
  memset(&c, 0, sizeof(c));
  strcpy(c.hostname, "esp32heat");
  c.dhcp = true;
  strcpy(c.ip, "192.168.1.50");
  strcpy(c.mask, "255.255.255.0");
  strcpy(c.gw, "192.168.1.1");
  c.ap_fallback_min = 10;
  c.ap_timeout_s = 600;
}

static void get_str(Preferences& p, const char* k, char* dst, size_t n, const char* def) {
  size_t l = p.getString(k, dst, n);
  if (l == 0) { strncpy(dst, def, n - 1); dst[n - 1] = 0; }
}

void net_load_cfg() {
  NetCfg d; cfg_defaults(d);
  Preferences p; p.begin("net", false);   // read-write создаёт namespace

  if (!p.isKey("host")) {
    p.putString("ssid", "");
    p.putString("pass", "");
    p.putString("host", d.hostname);
    p.putString("ip", d.ip);
    p.putString("mask", d.mask);
    p.putString("gw", d.gw);
    p.putBool("dhcp", true);
    p.putUInt("ap_fb_min", d.ap_fallback_min);
    p.putUInt("ap_to", d.ap_timeout_s);
  }

  get_str(p, "ssid", s_cfg.ssid, sizeof(s_cfg.ssid), "");
  get_str(p, "pass", s_cfg.pass, sizeof(s_cfg.pass), "");
  get_str(p, "host", s_cfg.hostname, sizeof(s_cfg.hostname), d.hostname);
  get_str(p, "ip", s_cfg.ip, sizeof(s_cfg.ip), d.ip);
  get_str(p, "mask", s_cfg.mask, sizeof(s_cfg.mask), d.mask);
  get_str(p, "gw", s_cfg.gw, sizeof(s_cfg.gw), d.gw);
  s_cfg.dhcp = p.getBool("dhcp", true);
  s_cfg.ap_fallback_min = p.getUInt("ap_fb_min", 10);
  s_cfg.ap_timeout_s = p.getUInt("ap_to", 600);
  p.end();
}

void net_save_cfg(const NetCfg& c) {
  Preferences p; p.begin("net", false);
  p.putString("ssid", c.ssid);
  p.putString("pass", c.pass);
  p.putString("host", c.hostname);
  p.putString("ip", c.ip);
  p.putString("mask", c.mask);
  p.putString("gw", c.gw);
  p.putBool("dhcp", c.dhcp);
  p.putUInt("ap_fb_min", c.ap_fallback_min);
  p.putUInt("ap_to", c.ap_timeout_s);
  p.end();
  s_cfg = c;
  WiFi.disconnect(false, false);
  s_last_attempt = 0; s_backoff = 5000; s_lost_since = 0;
}

NetCfg net_get_cfg() { return s_cfg; }

static void ensure_ap_credentials() {
  uint64_t mac = ESP.getEfuseMac();
  snprintf(s_ap_ssid, sizeof(s_ap_ssid), "ESP32Heat-%04X", (uint16_t)(mac & 0xFFFF));

  Preferences p; p.begin("sys", false);
  size_t l = p.getString("ap_pass", s_ap_pass, sizeof(s_ap_pass));
  if (l < 8) {
    const char* alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    const uint32_t alen = strlen(alphabet);
    char buf[24];
    memcpy(buf, "heat", 4);
    for (int i = 4; i < 12; i++) buf[i] = alphabet[esp_random() % alen];
    buf[12] = 0;
    p.putString("ap_pass", buf);
    strncpy(s_ap_pass, buf, sizeof(s_ap_pass) - 1);
    Serial.printf("[NET] сгенерирован пароль AP: %s  (запишите его)\n", s_ap_pass);
  }
  p.end();
}

void net_print_ap_pass() {
  Serial.printf("[NET] AP SSID: %s   пароль: %s\n", s_ap_ssid, s_ap_pass);
}

static void mdns_start() {
  if (s_mdns_up) return;
  if (!MDNS.begin(s_cfg.hostname)) return;

  // Все аргументы — const char*: иначе перегрузки
  // addServiceTxt(char*,...) / (const char*,...) / (String,...) неоднозначны.
  const char* svc   = "esp32heat";
  const char* proto = "tcp";
  const char* k_id  = "id";
  const char* k_ver = "ver";
  const char* k_api = "api";
  const char* v_api = "v1";

  char id[16];
  snprintf(id, sizeof(id), "%04X", (uint16_t)(ESP.getEfuseMac() & 0xFFFF));
  const char* v_id = id;

  MDNS.addService(svc, proto, 80);
  MDNS.addServiceTxt(svc, proto, k_id,  v_id);
  MDNS.addServiceTxt(svc, proto, k_ver, FW_VER);
  MDNS.addServiceTxt(svc, proto, k_api, v_api);

  s_mdns_up = true;
  Serial.printf("[NET] mDNS: %s.local\n", s_cfg.hostname);
}

static void mdns_stop() {
  if (!s_mdns_up) return;
  MDNS.end();
  s_mdns_up = false;
}

static void ap_start(bool setup_mode) {
  if (s_st.ap_active) return;
  IPAddress ip(192,168,4,1), gw(192,168,4,1), mask(255,255,255,0);
  WiFi.softAPConfig(ip, gw, mask);
  if (!WiFi.softAP(s_ap_ssid, s_ap_pass, 1, 0, 4)) {
    Serial.println("[NET] softAP failed");
    return;
  }
  s_ap_started = millis();

  // softAPIP() уходит в tcpip-поток: только ВНЕ критической секции.
  char ipbuf[16];
  ip_str(WiFi.softAPIP(), ipbuf, sizeof(ipbuf));

  portENTER_CRITICAL(&n_mux);
  s_st.ap_active = true;
  s_st.ap_setup_mode = setup_mode;
  strncpy(s_st.ap_ip, ipbuf, sizeof(s_st.ap_ip) - 1);
  s_st.ap_ip[sizeof(s_st.ap_ip) - 1] = 0;
  strncpy(s_st.ap_ssid, s_ap_ssid, sizeof(s_st.ap_ssid) - 1);
  s_st.ap_ssid[sizeof(s_st.ap_ssid) - 1] = 0;
  portEXIT_CRITICAL(&n_mux);

  mdns_start();
  Serial.printf("[NET] AP поднят: %s  IP 192.168.4.1  (%s)\n",
                s_ap_ssid, setup_mode ? "режим настройки" : "fallback");
  net_print_ap_pass();
}

static void ap_stop() {
  if (!s_st.ap_active) return;
  WiFi.softAPdisconnect(true);
  portENTER_CRITICAL(&n_mux);
  s_st.ap_active = false;
  s_st.ap_setup_mode = false;
  s_st.ap_clients = 0;
  s_st.ap_ip[0] = 0;
  s_st.ap_ssid[0] = 0;
  portEXIT_CRITICAL(&n_mux);
  if (!s_st.sta_connected) mdns_stop();
  Serial.println("[NET] AP выключен");
}

void net_toggle_ap() {
  if (s_st.ap_active) { ap_stop(); s_ap_block_until = millis() + 60000UL; }
  else ap_start(s_cfg.ssid[0] == 0);
}

static void sta_try_connect() {
  if (s_cfg.ssid[0] == 0) return;
  if (!s_cfg.dhcp) {
    IPAddress ip, gw, mask;
    ip.fromString(s_cfg.ip); gw.fromString(s_cfg.gw); mask.fromString(s_cfg.mask);
    WiFi.config(ip, gw, mask);
  } else {
    WiFi.config(IPAddress(0,0,0,0), IPAddress(0,0,0,0), IPAddress(0,0,0,0));
  }
  WiFi.begin(s_cfg.ssid, s_cfg.pass);
  s_last_attempt = millis();
  Serial.printf("[NET] STA connect -> %s\n", s_cfg.ssid);
}

void net_init() {
  net_load_cfg();
  ensure_ap_credentials();
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);              // детерминизм управления важнее экономии
  memset(&s_st, 0, sizeof(s_st));
  if (s_cfg.ssid[0] == 0) {
    ap_start(true);                  // первичная настройка: AP без таймаута
  } else {
    sta_try_connect();
  }
}

static void poll_scan() {
  if (!s_scan_busy) return;
  int16_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  s_scan_busy = false;
  if (n < 0) { s_scan_n = 0; return; }
  uint32_t k = 0;
  for (int16_t i = 0; i < n && k < 20; i++) {
    strncpy(s_scan[k].ssid, WiFi.SSID(i).c_str(), sizeof(s_scan[k].ssid) - 1);
    s_scan[k].ssid[sizeof(s_scan[k].ssid) - 1] = 0;
    s_scan[k].rssi = (int8_t)WiFi.RSSI(i);
    s_scan[k].secure = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    k++;
  }
  s_scan_n = k;
  WiFi.scanDelete();
}

bool net_scan_start() {
  if (s_scan_busy) return false;
  s_scan_busy = true;
  s_scan_n = 0;
  WiFi.scanNetworks(true);
  return true;
}

bool net_scan_busy() { return s_scan_busy; }

uint32_t net_scan_get(NetScanAp* out, uint32_t max) {
  if (!out || !max) return 0;
  uint32_t n = s_scan_n < max ? s_scan_n : max;
  memcpy(out, s_scan, n * sizeof(NetScanAp));
  return n;
}

void net_task(void*) {
  for (;;) {
    uint32_t now = millis();
    bool connected = (WiFi.status() == WL_CONNECTED);

    if (connected) {
      if (!s_st.sta_connected) {
        // localIP()/RSSI() берут мьютексы WiFi-драйвера и lwIP.
        // Под спинлоком с выключенными прерываниями это deadlock -> Interrupt WDT.
        char ipbuf[16];
        ip_str(WiFi.localIP(), ipbuf, sizeof(ipbuf));

        portENTER_CRITICAL(&n_mux);
        s_st.sta_connected = true;
        strncpy(s_st.ip, ipbuf, sizeof(s_st.ip) - 1);
        s_st.ip[sizeof(s_st.ip) - 1] = 0;
        portEXIT_CRITICAL(&n_mux);

        s_backoff = 5000;
        s_lost_since = 0;
        mdns_start();
        Serial.printf("[NET] STA connected, IP %s\n", ipbuf);
        // Закрываем AP и в режиме настройки: сеть задана, точка больше не нужна.
        if (s_st.ap_active) ap_stop();
      }
      int8_t rssi = (int8_t)WiFi.RSSI();
      portENTER_CRITICAL(&n_mux);
      s_st.rssi = rssi;
      portEXIT_CRITICAL(&n_mux);
    } else {
      if (s_st.sta_connected) {
        portENTER_CRITICAL(&n_mux);
        s_st.sta_connected = false;
        s_st.ip[0] = 0;
        s_st.reconnects++;
        portEXIT_CRITICAL(&n_mux);
        if (!s_st.ap_active) mdns_stop();
        Serial.println("[NET] STA lost");
      }
      if (!s_lost_since) s_lost_since = now;
      uint32_t lost_s = (now - s_lost_since) / 1000;
      portENTER_CRITICAL(&n_mux);
      s_st.sta_lost_s = lost_s;
      portEXIT_CRITICAL(&n_mux);

      if (s_cfg.ssid[0] && now - s_last_attempt >= s_backoff) {
        sta_try_connect();
        s_backoff = s_backoff * 2; if (s_backoff > 60000) s_backoff = 60000;
      }

      bool fallback_due = s_cfg.ssid[0] &&
                          (now - s_lost_since >= s_cfg.ap_fallback_min * 60000UL) &&
                          (int32_t)(now - s_ap_block_until) >= 0;
      if (fallback_due && !s_st.ap_active) ap_start(false);
    }

    if (s_st.ap_active) {
      uint8_t c = WiFi.softAPgetStationNum();
      portENTER_CRITICAL(&n_mux);
      s_st.ap_clients = c;
      portEXIT_CRITICAL(&n_mux);
      if (!s_st.ap_setup_mode && s_cfg.ap_timeout_s &&
          now - s_ap_started >= s_cfg.ap_timeout_s * 1000UL) {
        ap_stop();
        s_ap_block_until = now + 60000UL;
      }
    }

    poll_scan();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

NetStatus net_status() {
  NetStatus s;
  portENTER_CRITICAL(&n_mux);
  s = s_st;
  portEXIT_CRITICAL(&n_mux);
  snprintf(s.mdns, sizeof(s.mdns), "%s.local", s_cfg.hostname);
  return s;
}