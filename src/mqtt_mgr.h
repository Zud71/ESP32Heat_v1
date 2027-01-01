#pragma once
#include <stdint.h>
#include "../lib/control_core/control_core.h"
#include "../lib/control_core/override.h"

struct MqttCfg {
  bool enabled = false;
  char host[64] = {0};
  uint16_t port = 1883;
  char user[40] = {0};
  char pass[64] = {0};
  char prefix[32] = "esp32heat";
  uint32_t interval_s = 30;
  bool discovery = true;
};

struct MqttStatus {
  bool connected = false;
  uint32_t reconnects = 0;
  uint32_t rx = 0, tx = 0;
  uint32_t last_rx_age_s = 0;
  char last_error[48] = {0};
};

void mqtt_load_cfg();
void mqtt_save_cfg(const MqttCfg& c);
MqttCfg mqtt_get_cfg();

void mqtt_init();
void mqtt_task(void*);
MqttStatus mqtt_status();
void mqtt_dump();

// Команды из HA применяются в loop(), а не в задаче MQTT:
// Controller и g_cfg трогаем только с ядра 1.
bool mqtt_take_cmd(heat::ControlCommand& out);
bool mqtt_take_source(uint8_t& out);
bool mqtt_take_ack();
void mqtt_request_discovery();
void mqtt_request_publish();