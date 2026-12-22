#include "ota_mgr.h"
#include "hal.h"
#include "ota_verify.h"
#include "../lib/ota_guard/ota_guard.h"
#include <Arduino.h>
#include <Preferences.h>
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

static void set_err(const char* e) {
  portENTER_CRITICAL(&o_mux);
  strncpy(s_err, e, sizeof(s_err) - 1);
  s_err[sizeof(s_err) - 1] = 0;
  portEXIT_CRITICAL(&o_mux);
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
  save_state(s_boot);   // пишем сразу: если образ упадёт дальше, счётчик уже учтён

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

  if (!s_gate_started) {
    s_gate.begin(now_ms, 60000, 10);   // 10 подтверждённых секунд, окно 60 с
    s_gate_started = true;
  }

  // Считаем не чаще 1 Гц и только если задача управления реально тикает.
  if (now_ms - s_last_count_ms < 1000) return;
  s_last_count_ms = now_ms;
  bool control_alive = hal_beat_age_ms() < 500;
  s_gate.tick(now_ms, config_ok && control_alive);

  if (s_gate.confirmed()) {
    s_confirmed = true;
    s_boot = ota::confirmed_state();
    save_state(s_boot);
    Serial.println("[OTA] образ подтверждён, откат больше не сработает");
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
  portENTER_CRITICAL(&o_mux);
  strncpy(s.last_error, s_err, sizeof(s.last_error));
  portEXIT_CRITICAL(&o_mux);
  return s;
}