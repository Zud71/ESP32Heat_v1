#include "storage_sd.h"
#include "hal.h"
#include "tasks.h"
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <string.h>

static StorageCfg s_cfg;
static StorageStatus s_st;
static portMUX_TYPE st_mux = portMUX_INITIALIZER_UNLOCKED;

static SPIClass s_spi(FSPI);
static bool s_time_valid = false;
static uint32_t s_epoch_base = 0;
static uint32_t s_epoch_ms = 0;
static uint32_t s_last_faults = 0;
static uint32_t s_last_raw_ms = 0;
static uint32_t s_last_mount_ms = 0;
static uint8_t s_write_fails = 0;

static const uint32_t MOUNT_RETRY_MS = 60000;   // было 10000: убираем спам при отсутствии карты
static const uint8_t MAX_WRITE_FAILS = 3;

static const char* RAW_PATH = "/hist/raw.bin";
static const char* EVT_PATH = "/hist/events.bin";

struct __attribute__((packed)) RingHeader {
  uint32_t magic;
  uint32_t version;
  uint32_t rec_size;
  uint32_t capacity;
  uint32_t head;
  uint32_t count;
  uint32_t crc;
};
static_assert(sizeof(RingHeader) == 28, "RingHeader must be 28 bytes");

static const uint32_t RAW_MAGIC = 0x48524157;  // 'HRAW'
static const uint32_t EVT_MAGIC = 0x45565431;  // 'EVT1'

static uint32_t crc32_buf(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

static void set_err(const char* e) {
  portENTER_CRITICAL(&st_mux);
  strncpy(s_st.last_error, e, sizeof(s_st.last_error) - 1);
  s_st.last_error[sizeof(s_st.last_error) - 1] = 0;
  s_st.write_errors++;
  portEXIT_CRITICAL(&st_mux);
}

static uint32_t now_epoch() {
  if (!s_time_valid) return 0;
  return s_epoch_base + (millis() - s_epoch_ms) / 1000;
}

void storage_sd_set_time(uint32_t epoch_s) {
  s_epoch_base = epoch_s;
  s_epoch_ms = millis();
  s_time_valid = (epoch_s != 0);
}

void storage_sd_configure(const StorageCfg& c) { s_cfg = c; }

static bool ring_ensure(const char* path, uint32_t magic, uint32_t rec_size, uint32_t capacity) {
  if (SD.exists(path)) {
    File f = SD.open(path, "r+");
    if (!f) { set_err("open r+ failed"); return false; }
    RingHeader h;
    bool ok = f.read((uint8_t*)&h, sizeof(h)) == sizeof(h);
    if (ok) ok = (h.magic == magic && h.version == 1 && h.rec_size == rec_size && h.capacity == capacity);
    if (ok) ok = (crc32_buf((const uint8_t*)&h, sizeof(h) - 4) == h.crc);
    f.close();
    if (ok) return true;
  }

  File f = SD.open(path, "w+");
  if (!f) { set_err("create failed"); return false; }
  uint32_t total = sizeof(RingHeader) + rec_size * capacity;
  bool ok = f.seek(total - 1);
  if (ok) ok = f.write((uint8_t)0) == 1;
  if (!ok) { f.close(); set_err("prealloc failed"); return false; }
  f.seek(0);
  RingHeader h = {magic, 1, rec_size, capacity, 0, 0, 0};
  h.crc = crc32_buf((const uint8_t*)&h, sizeof(h) - 4);
  ok = f.write((const uint8_t*)&h, sizeof(h)) == sizeof(h);
  f.flush();
  f.close();
  if (!ok) set_err("header write failed");
  return ok;
}

// Счётчик читается из заголовка: история переживает перезагрузку.
static uint32_t ring_count(const char* path, uint32_t magic, uint32_t rec_size) {
  File f = SD.open(path, "r");
  if (!f) return 0;
  RingHeader h;
  bool ok = f.read((uint8_t*)&h, sizeof(h)) == sizeof(h);
  f.close();
  if (!ok) return 0;
  if (h.magic != magic || h.rec_size != rec_size) return 0;
  if (crc32_buf((const uint8_t*)&h, sizeof(h) - 4) != h.crc) return 0;
  return h.count;
}

static bool ring_append(const char* path, uint32_t magic, const void* rec, uint32_t rec_size,
                        uint32_t* out_count) {
  File f = SD.open(path, "r+");
  if (!f) { set_err("append open failed"); return false; }
  RingHeader h;
  if (f.read((uint8_t*)&h, sizeof(h)) != sizeof(h)) { f.close(); set_err("header read failed"); return false; }
  if (h.magic != magic || h.rec_size != rec_size || h.capacity == 0) { f.close(); set_err("header mismatch"); return false; }
  if (crc32_buf((const uint8_t*)&h, sizeof(h) - 4) != h.crc) { f.close(); set_err("header crc"); return false; }

  uint32_t off = sizeof(RingHeader) + h.head * rec_size;
  if (!f.seek(off)) { f.close(); set_err("seek rec failed"); return false; }
  if (f.write((const uint8_t*)rec, rec_size) != rec_size) { f.close(); set_err("write rec failed"); return false; }

  h.head = (h.head + 1) % h.capacity;
  if (h.count < h.capacity) h.count++;
  h.crc = crc32_buf((const uint8_t*)&h, sizeof(h) - 4);
  if (!f.seek(0)) { f.close(); set_err("seek header failed"); return false; }
  if (f.write((const uint8_t*)&h, sizeof(h)) != sizeof(h)) { f.close(); set_err("write header failed"); return false; }
  f.flush();
  f.close();
  if (out_count) *out_count = h.count;
  return true;
}

static uint32_t ring_read_latest(const char* path, uint32_t magic, uint32_t rec_size,
                                 uint8_t* out, uint32_t max) {
  File f = SD.open(path, "r");
  if (!f) return 0;
  RingHeader h;
  if (f.read((uint8_t*)&h, sizeof(h)) != sizeof(h)) { f.close(); return 0; }
  if (h.magic != magic || h.rec_size != rec_size) { f.close(); return 0; }
  if (crc32_buf((const uint8_t*)&h, sizeof(h) - 4) != h.crc) { f.close(); return 0; }

  uint32_t n = h.count < max ? h.count : max;
  uint32_t got = 0;
  for (uint32_t i = 0; i < n; i++) {
    uint32_t idx = (h.head + h.capacity - 1 - i) % h.capacity;
    uint32_t off = sizeof(RingHeader) + idx * rec_size;
    if (!f.seek(off)) break;
    if (f.read(out + got * rec_size, rec_size) != rec_size) break;
    got++;
  }
  f.close();
  return got;
}

static void unmount() {
  SD.end();
  portENTER_CRITICAL(&st_mux);
  s_st.mounted = false;
  s_st.card_present = false;
  s_st.history_enabled = false;
  s_st.raw_count = 0;
  s_st.event_count = 0;
  portEXIT_CRITICAL(&st_mux);
}

// Карты нет — это не ошибка: ошибку не пишем, счётчик write_errors не растим.
static void mount_poll() {
  if (s_st.mounted) return;
  uint32_t now = millis();
  if (s_last_mount_ms && now - s_last_mount_ms < MOUNT_RETRY_MS) return;
  s_last_mount_ms = now;

  portENTER_CRITICAL(&st_mux);
  s_st.mount_attempts++;
  portEXIT_CRITICAL(&st_mux);

  SD.end();
  if (!SD.begin(pins::SD_CS, s_spi, 4000000)) return;
  if (!SD.exists("/hist")) SD.mkdir("/hist");

  uint32_t cap = (s_cfg.raw_days * 86400UL) / s_cfg.interval_s;
  if (cap == 0) cap = 1;
  bool ok = ring_ensure(RAW_PATH, RAW_MAGIC, sizeof(RawRec), cap);
  ok = ring_ensure(EVT_PATH, EVT_MAGIC, sizeof(EventRec), s_cfg.event_cap) && ok;
  if (!ok) { SD.end(); return; }

  // Файловый I/O вне критической секции.
  uint32_t rc = ring_count(RAW_PATH, RAW_MAGIC, sizeof(RawRec));
  uint32_t ec = ring_count(EVT_PATH, EVT_MAGIC, sizeof(EventRec));
  uint64_t tb = SD.totalBytes();
  uint64_t ub = SD.usedBytes();

  portENTER_CRITICAL(&st_mux);
  s_st.mounted = true;
  s_st.card_present = true;
  s_st.history_enabled = true;
  s_st.raw_capacity = cap;
  s_st.raw_count = rc;
  s_st.event_count = ec;
  s_st.total_bytes = tb;
  s_st.used_bytes = ub;
  portEXIT_CRITICAL(&st_mux);

  s_write_fails = 0;
  Serial.printf("[SD] карта смонтирована, записей в истории: %lu\n", (unsigned long)rc);
}

static void on_write_fail() {
  if (++s_write_fails >= MAX_WRITE_FAILS) {
    unmount();
    s_last_mount_ms = millis();
    Serial.println("[SD] записи не удаются (карта вынута?), размонтировано; повтор через 10 с");
  }
}

void storage_sd_init() {
  s_spi.begin(pins::SD_SCLK, pins::SD_MISO, pins::SD_MOSI, pins::SD_CS);
  s_last_mount_ms = 0;
  mount_poll();
}

static void append_raw(const StateSnapshot& s) {
  RawRec r = {};
  r.ts = now_epoch();
  r.uptime_s = millis() / 1000;
  r.t[0] = s.t_boiler; r.t[1] = s.t_supply; r.t[2] = s.t_return;
  r.t[3] = s.t_out;    r.t[4] = s.t_room;
  r.target = s.cool_target;
  r.trim = s.pi_trim;
  r.faults = s.faults;
  r.permit_mask = s.permit_mask;
  r.fsm = (uint8_t)s.fsm;
  r.gas = s.gas; r.pump = s.pump; r.mains = s.mains;
  r.flags = (s.permit ? 1 : 0) | (s.diag_available ? 2 : 0) | (s.flame ? 4 : 0);
  r.gas_cyc = s.gas_cycles; r.pump_cyc = s.pump_cycles;
  r.crc = crc32_buf((const uint8_t*)&r, sizeof(r) - 4);

  uint32_t cnt = 0;
  if (!ring_append(RAW_PATH, RAW_MAGIC, &r, sizeof(r), &cnt)) { on_write_fail(); return; }
  s_write_fails = 0;
  uint64_t ub = SD.usedBytes();          // вне критической секции
  portENTER_CRITICAL(&st_mux);
  s_st.raw_count = cnt;
  s_st.used_bytes = ub;
  portEXIT_CRITICAL(&st_mux);
}

static void append_events(uint32_t faults) {
  uint32_t changed = faults ^ s_last_faults;
  if (!changed) return;
  for (uint8_t b = 0; b < 32; b++) {
    uint32_t bit = 1u << b;
    if (!(changed & bit)) continue;
    EventRec e = {};
    e.ts = now_epoch();
    e.uptime_s = millis() / 1000;
    e.bit = bit;
    e.state = (faults & bit) ? 1 : 0;
    e.sev = 2;
    e.crc = crc32_buf((const uint8_t*)&e, sizeof(e) - 4);
    uint32_t cnt = 0;
    if (!ring_append(EVT_PATH, EVT_MAGIC, &e, sizeof(e), &cnt)) { on_write_fail(); return; }
    portENTER_CRITICAL(&st_mux);
    s_st.event_count = cnt;
    portEXIT_CRITICAL(&st_mux);
  }
  s_last_faults = faults;
}

void storage_sd_task(void*) {
  for (;;) {
    mount_poll();
    bool enabled;
    portENTER_CRITICAL(&st_mux);
    enabled = s_st.history_enabled;
    portEXIT_CRITICAL(&st_mux);

    if (enabled) {
      uint32_t now = millis();
      if (now - s_last_raw_ms >= s_cfg.interval_s * 1000UL) {
        s_last_raw_ms = now;
        StateSnapshot s = state_get();
        append_raw(s);
        append_events(s.faults);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

StorageStatus storage_sd_status() {
  StorageStatus s;
  portENTER_CRITICAL(&st_mux);
  s = s_st;
  portEXIT_CRITICAL(&st_mux);
  return s;
}

uint32_t storage_sd_read_raw_latest(RawRec* out, uint32_t max) {
  if (!s_st.history_enabled || !out || !max) return 0;
  return ring_read_latest(RAW_PATH, RAW_MAGIC, sizeof(RawRec), (uint8_t*)out, max);
}

uint32_t storage_sd_read_events_latest(EventRec* out, uint32_t max) {
  if (!s_st.history_enabled || !out || !max) return 0;
  return ring_read_latest(EVT_PATH, EVT_MAGIC, sizeof(EventRec), (uint8_t*)out, max);
}