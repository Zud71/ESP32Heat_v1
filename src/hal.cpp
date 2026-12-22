#include "hal.h"
#include <Arduino.h>
#include <driver/gptimer.h>
#include <soc/gpio_reg.h>
#include <esp_attr.h>
#include <esp_task_wdt.h>
#include <esp_err.h>

static gptimer_handle_t s_tmr = nullptr;
static volatile uint32_t g_beat = 0, g_beat_ms = 0;
static volatile bool g_hb_on = false;
static volatile bool g_io_paused = false;
static bool s_mains = false;
static uint32_t s_mains_since = 0;
static SemaphoreHandle_t s_flash_mux = nullptr;

// Heartbeat 10 кГц, gated по живости control. НЕ LEDC (LEDC автономен от CPU).
static bool IRAM_ATTR hb_isr(gptimer_handle_t, const gptimer_alarm_event_data_t*, void*) {
  static uint32_t last_beat = 0, stale = 0; static bool level = false;
  uint32_t b = g_beat;
  if (b != last_beat) { last_beat = b; stale = 0; }
  else if (stale < 0xFFFFFFFFu) stale++;
  if (!g_hb_on || stale >= 5000) {           // 500 мс @10 кГц
    REG_WRITE(GPIO_OUT_W1TC_REG, 1u << pins::GAS_HB);
    level = false; return false;
  }
  level = !level;
  REG_WRITE(level ? GPIO_OUT_W1TS_REG : GPIO_OUT_W1TC_REG, 1u << pins::GAS_HB);
  return false;
}

void hal_safe_gpio_first() {
  pinMode(pins::RELAY_GAS, OUTPUT);  digitalWrite(pins::RELAY_GAS, LOW);
  pinMode(pins::RELAY_PUMP, OUTPUT); digitalWrite(pins::RELAY_PUMP, LOW);
  pinMode(pins::GAS_HB, OUTPUT);     digitalWrite(pins::GAS_HB, LOW);
  pinMode(pins::OW_PWR_EN, OUTPUT);  digitalWrite(pins::OW_PWR_EN, LOW);
}

void hal_init() {
  s_flash_mux = xSemaphoreCreateMutex();
  analogReadResolution(12);
  pinMode(pins::BUTTON, INPUT_PULLUP);
  pinMode(pins::MAINS, INPUT);
  pinMode(pins::VBAT, INPUT);
  ledcAttach(pins::BUZZER, 2000, 10);
  ledcWrite(pins::BUZZER, 0);

  gptimer_config_t cfg = {};
  cfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
  cfg.direction = GPTIMER_COUNT_UP;
  cfg.resolution_hz = 1000000;
  if (gptimer_new_timer(&cfg, &s_tmr) == ESP_OK) {
    gptimer_event_callbacks_t cbs = {}; cbs.on_alarm = hb_isr;
    gptimer_register_event_callbacks(s_tmr, &cbs, nullptr);
    gptimer_alarm_config_t al = {};
    al.alarm_count = 100; al.reload_count = 0; al.flags.auto_reload_on_alarm = true;
    gptimer_set_alarm_action(s_tmr, &al);
    gptimer_enable(s_tmr); gptimer_start(s_tmr);
    g_hb_on = true;
  }

  esp_task_wdt_config_t twdt = {};
  twdt.timeout_ms = 5000; twdt.idle_core_mask = 0; twdt.trigger_panic = true;
  esp_err_t e = esp_task_wdt_init(&twdt);
  if (e == ESP_ERR_INVALID_STATE) esp_task_wdt_reconfigure(&twdt);
}

void hal_tick_100ms() {
  hal_beat();
  uint32_t mv = analogReadMilliVolts(pins::MAINS);
  bool now = s_mains ? (mv > 1200) : (mv > 1800);
  uint32_t t = millis();
  if (now != s_mains) {
    if (s_mains_since == 0) s_mains_since = t;
    if (t - s_mains_since >= 2000) { s_mains = now; s_mains_since = 0; }
  } else s_mains_since = 0;
}

void hal_gas(bool on)  { digitalWrite(pins::RELAY_GAS, on ? HIGH : LOW); }
void hal_pump(bool on) { digitalWrite(pins::RELAY_PUMP, on ? HIGH : LOW); }
bool hal_gas_read()    { return digitalRead(pins::RELAY_GAS) == HIGH; }
void hal_beat()        { uint32_t v = g_beat; g_beat = v + 1; g_beat_ms = millis(); }
uint32_t hal_beat_age_ms() { return millis() - g_beat_ms; }
void hal_hb_enable(bool en) { g_hb_on = en; }
bool hal_mains_present() { return s_mains; }
float hal_vbat() { return analogReadMilliVolts(pins::VBAT) * 2.0f / 1000.0f; }
void hal_buzzer(bool on) { ledcWrite(pins::BUZZER, on ? 512 : 0); }
void hal_wdt_reset() { esp_task_wdt_reset(); }
void hal_flash_lock()   { if (s_flash_mux) xSemaphoreTake(s_flash_mux, portMAX_DELAY); }
void hal_flash_unlock() { if (s_flash_mux) xSemaphoreGive(s_flash_mux); }
void hal_io_pause(bool paused) { g_io_paused = paused; }
bool hal_io_paused() { return g_io_paused; }

BtnEvent hal_button_poll() {
  static uint32_t down_ms = 0;
  static bool reported = false;
  static uint32_t pending_short_ms = 0;
  bool pressed = digitalRead(pins::BUTTON) == LOW;
  uint32_t t = millis();

  if (pressed) {
    if (down_ms == 0) { down_ms = t; reported = false; }
    uint32_t held = t - down_ms;
    if (!reported && held >= 10000) { reported = true; pending_short_ms = 0; return BtnEvent::FACTORY_RESET; }
    if (!reported && held >= 3000)  { reported = true; pending_short_ms = 0; return BtnEvent::AP_HOLD; }
  } else {
    if (down_ms) {
      uint32_t held = t - down_ms;
      down_ms = 0;
      if (!reported && held >= 50 && held < 3000) {
        if (pending_short_ms && (t - pending_short_ms) < 400) {
          pending_short_ms = 0;
          return BtnEvent::DOUBLE;
        }
        pending_short_ms = t;
      }
    }
    // Одиночное нажатие подтверждается после окна двойного.
    if (pending_short_ms && (t - pending_short_ms) >= 400) {
      pending_short_ms = 0;
      return BtnEvent::SHORT;
    }
  }
  return BtnEvent::NONE;
}