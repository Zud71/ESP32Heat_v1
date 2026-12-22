#pragma once
#include <stdint.h>
#include <stddef.h>

// phase: 0 IDLE, 1 RECEIVING, 2 VERIFYING, 3 ACTIVATED, 4 FAILED
struct OtaStatus {
  bool pending = false;
  uint32_t attempts = 0;
  uint32_t max_attempts = 3;
  bool health_confirmed = false;
  uint32_t health_ticks = 0;
  uint8_t pubkey_count = 0;
  bool rolled_back = false;
  char last_error[48] = {0};
  uint8_t phase = 0;
  uint32_t received = 0;
  uint32_t expected = 0;
  char error_code[24] = {0};
  bool restart_pending = false;
};

void ota_boot_early();
void ota_health_tick(uint32_t now_ms, bool config_ok);
OtaStatus ota_status();
uint32_t ota_max_image_size();

// Загрузка образа. err — статическая строка кода ошибки, не освобождать.
bool ota_upload_begin(uint32_t total, const uint8_t* env, size_t env_len, const char** err);
bool ota_upload_feed(const uint8_t* data, size_t len, const char** err);
bool ota_upload_finish(const char** err);
void ota_upload_abort(const char* code);

// Отложенный рестарт: вызывать из loop(), чтобы HTTP-ответ успел уйти.
void ota_mgr_poll(uint32_t now_ms);