#include "ota_mgr.h"
#include "hal.h"
#include "tasks.h"
#include "ota_verify.h"
#include "../lib/ota_guard/ota_guard.h"
#include "../lib/ota_guard/ota_sig.h"
#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <string.h>
#include <stdio.h>

static ota::BootState s_boot;
static ota::HealthGate s_gate;
static bool s_gate_started = false;
static bool s_confirmed = false;
static bool s_rolled_back = false;
static uint32_t s_last_count_ms = 0;
static char s_err[48] = {0};
static portMUX_TYPE o_mux = portMUX_INITIALIZER_UNLOCKED;

static ota::Session s_sess;
static ota::SigInfo s_si;
static uint8_t s_phase = 0;
static uint32_t s_restart_at = 0;
static char s_code[24] = {0};

static void set_err(const char* e) {
  portENTER_CRITICAL(&o_mux);
  strncpy(s_err, e, sizeof(s_err) - 1);
  s_err[sizeof(s_err) - 1] = 0;
  portEXIT_CRITICAL(&o_mux);
}

static void set_code(const char* c) {
  strncpy(s_code, c ? c : "", sizeof(s_code) - 1);
  s_code[sizeof(s_code) - 1] = 0;
}

static ota::BootState load_state() {
  ota::BootState st;
  Preferences p; p.begin("ota", true);
  st.magic        = p.getUInt("magic", ota::BOOT_MAGIC);
  st.version      = p.getUInt("ver", 1);
  st.pending      = p.getUInt("pending", 0);
  st.attempts     = p.getUInt("attempts", 0);
  st.max_attempts = p.getUInt("maxatt", 3);
  p.end();
  return st;
}

static void save_state(const ota::BootState& st) {
  Preferences p; p.begin("ota", false);
  p.putUInt("magic", st.magic);
  p.putUInt("ver", st.version);
  p.putUInt("pending", st.pending);
  p.putUInt("attempts", st.attempts);
  p.putUInt("maxatt", st.max_attempts);
  p.end();
}

void ota_boot_early() {
  s_boot = load_state();
  ota::BootResult r = ota::boot_evaluate(s_boot);
  s_boot = r.next;
  save_state(s_boot);

  if (r.action == ota::BootAction::ROLLBACK) {
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
    Serial.printf("[OTA] попытки исчерпаны -> откат (running=%s other=%s)\n",
                  running ? running->label : "?", other ? other->label : "?");
    set_err("E_ROLLBACK");
    s_rolled_back = true;
    if (other && running && other->address != running->address) {
      esp_ota_set_boot_partition(other);
    }
    delay(50);
    esp_restart();
  }

  if (r.action == ota::BootAction::CONTINUE_PENDING) {
    Serial.printf("[OTA] образ не подтверждён, попытка %lu/%lu\n",
                  (unsigned long)s_boot.attempts, (unsigned long)s_boot.max_attempts);
  }
}

void ota_health_tick(uint32_t now_ms, bool config_ok) {
  if (!s_boot.pending || s_confirmed) return;
  if (s_phase == 1 || s_phase == 2) return;    // во время загрузки не подтверждаем

  if (!s_gate_started) {
    s_gate.begin(now_ms, 60000, 10);
    s_gate_started = true;
  }
  if (now_ms - s_last_count_ms < 1000) return;
  s_last_count_ms = now_ms;
  bool control_alive = hal_beat_age_ms() < 500;
  s_gate.tick(now_ms, config_ok && control_alive);

  if (s_gate.confirmed()) {
    s_confirmed = true;
    s_boot = ota::confirmed_state();
    hal_flash_lock();
    save_state(s_boot);
    hal_flash_unlock();
    Serial.println("[OTA] образ подтверждён, откат больше не сработает");
  }
}

uint32_t ota_max_image_size() {
  const esp_partition_t* p = esp_ota_get_next_update_partition(nullptr);
  return p ? p->size : 0;
}

static void io_resume() { hal_io_pause(false); }

bool ota_upload_begin(uint32_t total, const uint8_t* env, size_t env_len, const char** err) {
  *err = nullptr;
  if (s_phase == 1 || s_phase == 2) { *err = "E_BUSY"; set_code(*err); return false; }

  // 1) Формат конверта и наличие ключа
  ota::SigInfo si;
  ota::SigError se = ota::sig_parse(env, env_len, ota_pubkey_count(), si);
  if (se != ota::SigError::OK) {
    *err = ota::sig_error_name(se); set_code(*err); s_phase = 4; return false;
  }
  if (si.image_size != total) { *err = "E_SIZE_MISMATCH"; set_code(*err); s_phase = 4; return false; }

  // 2) Подлинность манифеста — ДО любой записи во flash
  if (!ota_verify_signature(si)) {
    *err = "E_SIG_VERIFY"; set_code(*err); s_phase = 4; return false;
  }

  // 3) Политика допуска
  StateSnapshot st = state_get();
  ota::Policy pol;
  pol.maint_mode = (st.mode == heat::Mode::MAINT);
  pol.gas_on = st.gas;
  pol.faults = st.faults;
  pol.image_size = total;
  pol.max_size = ota_max_image_size();
  pol.sig_present = true;
  const char* why = nullptr;
  if (!ota::policy_allows(pol, &why)) { *err = why; set_code(*err); s_phase = 4; return false; }

  // 4) Только теперь пауза I/O и начало записи
  hal_io_pause(true);
  s_si = si;
  s_sess.begin(total);
  hal_flash_lock();
  bool ok = Update.begin(total, U_FLASH);
  hal_flash_unlock();
  if (!ok) {
    io_resume();
    *err = "E_UPDATE_BEGIN"; set_code(*err); s_phase = 4;
    Serial.printf("[OTA] Update.begin failed: %s\n", Update.errorString());
    return false;
  }
  s_phase = 1;
  set_code("");
  Serial.printf("[OTA] приём образа %lu байт\n", (unsigned long)total);
  return true;
}

bool ota_upload_feed(const uint8_t* data, size_t len, const char** err) {
  *err = nullptr;
  if (s_phase != 1) { *err = "E_NOT_RECEIVING"; return false; }
  if (!s_sess.feed(data, len)) {
    ota_upload_abort("E_STREAM");
    *err = "E_STREAM";
    return false;
  }
  hal_flash_lock();
  size_t written = Update.write((uint8_t*)data, len);
  hal_flash_unlock();
  if (written != len) {
    ota_upload_abort("E_FLASH_WRITE");
    *err = "E_FLASH_WRITE";
    Serial.printf("[OTA] write %u/%u: %s\n",
                  (unsigned)written, (unsigned)len, Update.errorString());
    return false;
  }
  return true;
}

bool ota_upload_finish(const char** err) {
  *err = nullptr;
  if (s_phase != 1) { *err = "E_NOT_RECEIVING"; return false; }
  s_phase = 2;

  // Целостность: фактический дайджест против подписанного
  if (!s_sess.finish(s_si.sha256)) {
    ota_upload_abort("E_SHA_MISMATCH");
    *err = "E_SHA_MISMATCH";
    return false;
  }

  hal_flash_lock();
  bool ok = Update.end(true);
  hal_flash_unlock();
  if (!ok) {
    io_resume();
    *err = "E_UPDATE_END"; set_code(*err); s_phase = 4;
    Serial.printf("[OTA] Update.end failed: %s\n", Update.errorString());
    return false;
  }

  // Ставим метку неподтверждённого образа ДО рестарта
  s_boot = ota::pending_start(3);
  s_gate_started = false;
  s_confirmed = false;
  hal_flash_lock();
  save_state(s_boot);
  hal_flash_unlock();

  s_phase = 3;
  set_code("");
  s_restart_at = millis() + 2000;   // дать HTTP-ответу уйти
  Serial.println("[OTA] образ активирован, рестарт через 2 с");
  return true;
}

void ota_upload_abort(const char* code) {
  if (s_phase == 1 || s_phase == 2) {
    hal_flash_lock();
    Update.abort();
    hal_flash_unlock();
  }
  io_resume();
  s_phase = 4;
  set_code(code);
  set_err(code ? code : "E_ABORT");
  Serial.printf("[OTA] прервано: %s\n", code ? code : "E_ABORT");
}

void ota_mgr_poll(uint32_t now_ms) {
  if (s_restart_at && (int32_t)(now_ms - s_restart_at) >= 0) {
    s_restart_at = 0;
    Serial.println("[OTA] рестарт в новый образ");
    Serial.flush();
    delay(50);
    esp_restart();
  }
}

OtaStatus ota_status() {
  OtaStatus s;
  s.pending = s_boot.pending != 0;
  s.attempts = s_boot.attempts;
  s.max_attempts = s_boot.max_attempts;
  s.health_confirmed = s_confirmed;
  s.health_ticks = s_gate.ticks();
  s.pubkey_count = ota_pubkey_count();
  s.rolled_back = s_rolled_back;
  s.phase = s_phase;
  s.received = s_sess.received();
  s.expected = s_sess.expected();
  s.restart_pending = s_restart_at != 0;
  strncpy(s.error_code, s_code, sizeof(s.error_code));
  portENTER_CRITICAL(&o_mux);
  strncpy(s.last_error, s_err, sizeof(s.last_error));
  portEXIT_CRITICAL(&o_mux);
  return s;
}