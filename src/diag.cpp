#include "diag.h"
#include "hal.h"
#include <Arduino.h>
#include <esp_task_wdt.h>
#include <math.h>

static DiagCfg s_cfg;
static bool s_gas_cmd = false;
static portMUX_TYPE d_mux = portMUX_INITIALIZER_UNLOCKED;
static DiagSnapshot s_d;

void diag_configure(const DiagCfg& c) { s_cfg = c; }
void diag_set_gas_cmd(bool on) { s_gas_cmd = on; }   // сохраняется для будущих диагностик

DiagSnapshot diag_get() {
  DiagSnapshot d;
  portENTER_CRITICAL(&d_mux); d = s_d; portEXIT_CRITICAL(&d_mux);
  return d;
}

void diag_init() {
  pinMode(pins::EMF_SENSE, INPUT);
  // 0 dB: диапазон ~0..950 мВ. ЭДС 250..750 мВ попадает целиком, делитель не нужен.
  analogSetPinAttenuation(pins::EMF_SENSE, ADC_0db);
}

void diag_task(void*) {
  esp_task_wdt_add(nullptr);
  const int N = 64;
  for (;;) {
    if (hal_io_paused()) {
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    DiagSnapshot d;
    d.available = true;                 // внутренний ADC доступен всегда

    uint32_t acc = 0;
    for (int i = 0; i < N; i++) {
      acc += analogReadMilliVolts(pins::EMF_SENSE);
      delayMicroseconds(200);
    }
    d.emf_mv = (float)acc / (float)N;
    d.flame = d.emf_mv > s_cfg.emf_min;

    d.v_contact_mv = NAN;               // не измеряется -> в JSON null, в UI «—»
    d.welded = false;
    d.closed_ok = false;
    d.degraded = false;
    d.no_current = false;

    portENTER_CRITICAL(&d_mux); s_d = d; portEXIT_CRITICAL(&d_mux);
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}