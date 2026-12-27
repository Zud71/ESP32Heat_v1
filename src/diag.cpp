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
void diag_set_gas_cmd(bool on) { s_gas_cmd = on; }

DiagSnapshot diag_get() {
  DiagSnapshot d;
  portENTER_CRITICAL(&d_mux); d = s_d; portEXIT_CRITICAL(&d_mux);
  return d;
}

void diag_init() {
  // Аттенюация и настройка канала — в hal_init.
  // Здесь ADC не читаем: все чтения сосредоточены в hal_tick_100ms.
}

void diag_task(void*) {
  esp_task_wdt_add(nullptr);
  for (;;) {
    if (hal_io_paused()) {
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    DiagSnapshot d;
    d.available = true;
    d.emf_mv = hal_emf_mv();
    // Термогенератор даёт ~0..900 мВ. Всё выше — плавающий/оборванный вход,
    // а не пламя. Это не даёт ложного flame=1 на стенде без термопары.
    d.flame = (d.emf_mv > s_cfg.emf_min) && (d.emf_mv < 1000.0f);

    d.v_contact_mv = NAN;
    d.welded = false;
    d.closed_ok = false;
    d.degraded = false;
    d.no_current = false;

    portENTER_CRITICAL(&d_mux); s_d = d; portEXIT_CRITICAL(&d_mux);
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}