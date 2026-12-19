// src/diag.cpp
#include "diag.h"
#include "hal.h"
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <esp_task_wdt.h>

static Adafruit_ADS1115 s_ads;
static bool s_ok = false, s_gas_cmd = false;
static portMUX_TYPE d_mux = portMUX_INITIALIZER_UNLOCKED;
static DiagSnapshot s_d;
static const float V_CLOSED_MAX = 20, V_OPEN_MIN = 150, EMF_MIN = 250, CNT_BASE = 8, CNT_WARN_X = 2.0f;

void diag_set_gas_cmd(bool on) { s_gas_cmd = on; }
DiagSnapshot diag_get() { DiagSnapshot d; portENTER_CRITICAL(&d_mux); d = s_d; portEXIT_CRITICAL(&d_mux); return d; }

void diag_init() {
  Wire.begin(pins::I2C_SDA, pins::I2C_SCL);
  Wire.setClock(100000);            // изолятор ADuM1250 + bit-bang 1-Wire: не разгонять
  s_ok = s_ads.begin(0x48, &Wire);
  if (s_ok) s_ads.setDataRate(RATE_ADS1115_128SPS);
}

void diag_task(void*) {
  esp_task_wdt_add(nullptr);
  for (;;) {
    DiagSnapshot d; d.available = s_ok;
    if (s_ok) {
      // AIN2-AIN3: ЭДС термогенератора (до ~0.9 В)
      s_ads.setGain(GAIN_FOUR);                       // ±1.024 В, 31.25 мкВ/LSB
      d.emf_mv = s_ads.computeVolts(s_ads.readADC_Differential_2_3()) * 1000.0f;
      // AIN0-AIN1: напряжение на контакте газового реле
      s_ads.setGain(s_gas_cmd ? GAIN_SIXTEEN : GAIN_FOUR);
      d.v_contact_mv = s_ads.computeVolts(s_ads.readADC_Differential_0_1()) * 1000.0f;
      d.flame = d.emf_mv > EMF_MIN;
      if (s_gas_cmd) {
        d.closed_ok  = (d.v_contact_mv <= V_CLOSED_MAX) && (d.v_contact_mv > 0.5f);
        d.no_current = (d.v_contact_mv <= 0.5f);
        d.degraded   = (d.v_contact_mv > CNT_BASE * CNT_WARN_X);
      } else {
        // разомкнуто: при наличии ЭДС напряжение должно быть полным; мало -> ток обходит контакт
        d.welded = d.flame && (d.v_contact_mv < V_OPEN_MIN);
      }
    }
    portENTER_CRITICAL(&d_mux); s_d = d; portEXIT_CRITICAL(&d_mux);
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}