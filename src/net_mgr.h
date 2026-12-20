#pragma once
#include <stdint.h>
#include <stddef.h>

struct NetCfg {
  char ssid[33];
  char pass[65];
  bool dhcp;
  char ip[16];
  char mask[16];
  char gw[16];
  char hostname[33];
  uint32_t ap_fallback_min;
  uint32_t ap_timeout_s;
};

struct NetStatus {
  bool sta_connected;
  bool ap_active;
  bool ap_setup_mode;
  uint8_t ap_clients;
  int8_t rssi;
  uint8_t reconnects;
  uint32_t sta_lost_s;
  char ip[16];
  char ap_ip[16];
  char ap_ssid[33];
  char mdns[40];
};

struct NetScanAp {
  char ssid[33];
  int8_t rssi;
  bool secure;
};

void net_load_cfg();
void net_save_cfg(const NetCfg& c);
NetCfg net_get_cfg();

void net_init();
void net_task(void*);
NetStatus net_status();

void net_toggle_ap();
void net_print_ap_pass();

bool net_scan_start();
bool net_scan_busy();
uint32_t net_scan_get(NetScanAp* out, uint32_t max);

const char* net_fw_version();