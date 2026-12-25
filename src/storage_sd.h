#pragma once
#include <stdint.h>

struct StorageCfg {
  uint32_t interval_s = 60;      // период записи raw
  uint32_t raw_days   = 90;      // глубина raw-истории
  uint32_t event_cap  = 4096;    // ёмкость журнала событий
};

// Концевика Card Detect на модуле нет, поэтому присутствие карты определяется
// по факту успешного монтирования. card_present == mounted.
// Неудачная попытка монтирования (карты нет) ошибкой НЕ считается.
struct StorageStatus {
  bool card_present = false;
  bool mounted = false;
  bool history_enabled = false;
  uint32_t raw_capacity = 0;
  uint32_t raw_count = 0;
  uint32_t event_count = 0;
  uint32_t write_errors = 0;
  uint32_t mount_attempts = 0;
  uint64_t total_bytes = 0;
  uint64_t used_bytes = 0;
  char last_error[48] = {0};
};

struct __attribute__((packed)) RawRec {
  uint32_t ts;
  uint32_t uptime_s;
  float t[5];                 // boiler, supply, return, out, room; NaN = нет значения
  float target;
  float trim;
  uint32_t faults;
  uint32_t permit_mask;
  uint8_t fsm, gas, pump, mains;
  uint8_t flags;              // bit0 permit, bit1 diag_available, bit2 flame
  uint8_t rsv[3];
  uint32_t gas_cyc, pump_cyc;
  uint32_t crc;
};
static_assert(sizeof(RawRec) == 64, "RawRec must be 64 bytes");

struct __attribute__((packed)) EventRec {
  uint32_t ts;
  uint32_t uptime_s;
  uint32_t bit;
  uint8_t state;              // 1=active, 0=cleared
  uint8_t sev;
  uint8_t rsv[2];
  uint32_t crc;
};
static_assert(sizeof(EventRec) == 20, "EventRec must be 20 bytes");

void storage_sd_configure(const StorageCfg& c);
void storage_sd_init();
void storage_sd_task(void*);
StorageStatus storage_sd_status();
void storage_sd_set_time(uint32_t epoch_s);

uint32_t storage_sd_read_raw_latest(RawRec* out, uint32_t max);
uint32_t storage_sd_read_events_latest(EventRec* out, uint32_t max);