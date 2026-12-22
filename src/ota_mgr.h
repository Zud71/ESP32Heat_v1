#pragma once
#include <stdint.h>

struct OtaStatus {
  bool pending = false;
  uint32_t attempts = 0;
  uint32_t max_attempts = 3;
  bool health_confirmed = false;
  uint32_t health_ticks = 0;
  uint8_t pubkey_count = 0;
  bool rolled_back = false;
  char last_error[48] = {0};
};

// Вызывать в setup() ОЧЕНЬ рано: до hal_init, cfg_load, sensors, net, http.
// Если образ не подтверждён и попытки исчерпаны — переключает слот и перезагружается.
void ota_boot_early();

// Вызывать из loop(). Подтверждает работоспособность нового образа:
// конфиг валиден и задача управления жива (heartbeat свежий).
void ota_health_tick(uint32_t now_ms, bool config_ok);

OtaStatus ota_status();