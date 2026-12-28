#include "hal.h"
#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_err.h>

static volatile uint32_t g_beat = 0, g_beat_ms = 0;
static volatile bool g_io_paused = false;
static bool s_mains = false;
static uint32_t s_mains_since = 0;
static SemaphoreHandle_t s_flash_mux = nullptr;

static float s_emf = 0.0f;
static bool s_emf_primed = false;
static float s_vbat = 0.0f;

void hal_safe_gpio_first() {
  pinMode(pins::RELAY_GAS, OUTPUT);  digitalWrite(pins::RELAY_GAS, LOW);
  pinMode(pins::RELAY_PUMP, OUTPUT); digitalWrite(pins::RELAY_PUMP, LOW);
  // Верхний PNP-ключ датчиков: HIGH = питание снято до инициализации.
  pinMode(pins::OW_PWR_EN, OUTPUT);  digitalWrite(pins::OW_PWR_EN, HIGH);
  // Карту сразу deselect: до SD.begin она не должна слушать шум на шине.
  pinMode(pins::SD_CS, OUTPUT);      digitalWrite(pins::SD_CS, HIGH);
}

static void adc_setup(int pin, adc_attenuation_t att) {
  analogSetPinAttenuation(pin, att);   // желаемая аттенюация
  analogReadMilliVolts(pin);           // первое чтение подключает канал
  analogSetPinAttenuation(pin, att);   // повторная установка на подключённом канале
  analogReadMilliVolts(pin);           // чтение уже с новой аттенюацией
}

void hal_init() {
  s_flash_mux = xSemaphoreCreateMutex();
  analogReadResolution(12);
  pinMode(pins::BUTTON, INPUT_PULLUP);

  adc_setup(pins::EMF_SENSE, ADC_0db);    // ~0..950 мВ, ЭДС 250..750 мВ
  adc_setup(pins::MAINS, ADC_11db);       // ~0..3.1 В, делитель даёт 2.5 В
  adc_setup(pins::VBAT, ADC_11db);

  ledcAttach(pins::BUZZER, 2000, 10);
  ledcWrite(pins::BUZZER, 0);

  esp_task_wdt_config_t twdt = {};
  twdt.timeout_ms = 5000; twdt.idle_core_mask = 0; twdt.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&twdt) == ESP_ERR_INVALID_STATE) {
    esp_task_wdt_init(&twdt);
  }
}

// Единственная точка чтения ADC, вызывается только из control_task.
void hal_tick_100ms() {
  hal_beat();

  uint32_t acc = 0;
  for (int i = 0; i < 4; i++) acc += analogReadMilliVolts(pins::EMF_SENSE);
  float emf = (float)acc / 4.0f;
  if (!s_emf_primed) { s_emf = emf; s_emf_primed = true; }
  else s_emf += 0.05f * (emf - s_emf);      // EMA, постоянная ~2 с

  uint32_t mv = analogReadMilliVolts(pins::MAINS);
  s_vbat = analogReadMilliVolts(pins::VBAT) * 2.0f / 1000.0f;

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

void hal_beat() { uint32_t v = g_beat; g_beat = v + 1; g_beat_ms = millis(); }
uint32_t hal_beat_age_ms() { return millis() - g_beat_ms; }

bool hal_mains_present() { return s_mains; }
float hal_vbat() { return s_vbat; }
float hal_emf_mv() { return s_emf; }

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
    if (pending_short_ms && (t - pending_short_ms) >= 400) {
      pending_short_ms = 0;
      return BtnEvent::SHORT;
    }
  }
  return BtnEvent::NONE;
}