#include <Arduino.h>
#include "hal.h"
#include "sensors.h"
#include "diag.h"
#include "tasks.h"

void setup() {
  hal_safe_gpio_first();
  Serial.begin(115200); delay(100);
  Serial.println("\n[ESP32Heat] P0-complete boot");
  Serial.printf("[HW] flash=%lu MB psram=%lu KB heap=%lu KB\n",
    (unsigned long)(ESP.getFlashChipSize()/1048576),
    (unsigned long)(ESP.getPsramSize()/1024),
    (unsigned long)(ESP.getHeapSize()/1024));
  hal_init();                 // мьютекс flash создаётся здесь
  cfg_load();                 // вызывает sensors_configure / diag_configure
  res_load();
  sensors_init();
  diag_init();
  xTaskCreatePinnedToCore(control_task, "ctrl", 6144, nullptr, 20, &g_ctrl_handle, 1);
  xTaskCreatePinnedToCore(safety_task,  "safe", 4096, nullptr, 24, &g_safe_handle, 1);
  xTaskCreatePinnedToCore(sensors_task, "sens", 6144, nullptr, 15, &g_sens_handle, 1);
  xTaskCreatePinnedToCore(diag_task,    "diag", 4096, nullptr, 12, &g_diag_handle, 1);
  Serial.println("[ESP32Heat] tasks started");
}

void loop() {
  BtnEvent e = hal_button_poll();
  if (e == BtnEvent::SHORT)              { faults_ack(); hal_buzzer(true); delay(80); hal_buzzer(false); }
  else if (e == BtnEvent::AP_HOLD)       { Serial.println("[BTN] AP hold (P1)"); }
  else if (e == BtnEvent::FACTORY_RESET) {
    hal_flash_lock(); cfg_factory_reset(); hal_flash_unlock();
    hal_buzzer(true); delay(600); hal_buzzer(false);
  }

  if (cfg_take_dirty()) { hal_flash_lock(); cfg_save(); hal_flash_unlock(); }

  static uint32_t res_last = 0;
  if (millis() - res_last >= 900000UL) { res_last = millis(); res_save(); }

  static uint32_t last = 0;
  if (millis() - last >= 5000) {
    last = millis();
    auto s = state_get();
    Serial.printf("fsm=%u Tb=%.2f Ts=%.2f Tr=%.2f room=%.2f tgt=%.1f trim=%.1f gas=%d pump=%d "
                  "permit=%d mask=0x%08lX faults=0x%08lX emf=%.0fmV vc=%.1fmV diag=%d "
                  "cyc=%lu/%lu hrs=%.2f/%.2f\n",
      (unsigned)s.fsm, s.t_boiler, s.t_supply, s.t_return, s.t_room, s.cool_target, s.pi_trim,
      s.gas, s.pump, s.permit, (unsigned long)s.permit_mask, (unsigned long)s.faults,
      s.emf_mv, s.v_contact_mv, s.diag_available,
      (unsigned long)s.gas_cycles, (unsigned long)s.pump_cycles, s.gas_hours, s.pump_hours);
  }
  vTaskDelay(pdMS_TO_TICKS(50));
}