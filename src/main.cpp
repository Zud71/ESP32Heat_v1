#include <Arduino.h>
#include "hal.h"
#include "sensors.h"
#include "diag.h"
#include "tasks.h"
#include "storage_sd.h"
#include "net_mgr.h"
#include "http_server.h"

static TaskHandle_t s_net_handle = nullptr;

void setup() {
  hal_safe_gpio_first();
  Serial.begin(115200); delay(100);
  Serial.println("\n[ESP32Heat] P1-c boot");

  Serial.printf("[HW] flash=%lu MB psram=%lu KB heap=%lu KB fw=%s\n",
    (unsigned long)(ESP.getFlashChipSize()/1048576),
    (unsigned long)(ESP.getPsramSize()/1024),
    (unsigned long)(ESP.getHeapSize()/1024),
    net_fw_version());

  hal_init();
  cfg_load();
  res_load();

  StorageCfg sc;
  sc.interval_s = 60;
  sc.raw_days = 90;
  sc.event_cap = 4096;
  storage_sd_configure(sc);
  storage_sd_init();

  sensors_init();
  diag_init();
  net_init();
  http_init();

  xTaskCreatePinnedToCore(control_task,   "ctrl",  6144, nullptr, 20, &g_ctrl_handle, 1);
  xTaskCreatePinnedToCore(safety_task,    "safe",  4096, nullptr, 24, &g_safe_handle, 1);
  xTaskCreatePinnedToCore(sensors_task,   "sens",  6144, nullptr, 15, &g_sens_handle, 1);
  xTaskCreatePinnedToCore(diag_task,      "diag",  4096, nullptr, 12, &g_diag_handle, 1);
  xTaskCreatePinnedToCore(storage_sd_task,"sd",    6144, nullptr,  5, &g_sd_handle,   0);
  xTaskCreatePinnedToCore(net_task,       "net",   4096, nullptr,  6, &s_net_handle,  0);

  Serial.println("[ESP32Heat] tasks started");
}

void loop() {
  BtnEvent e = hal_button_poll();
  if (e == BtnEvent::SHORT) {
    faults_ack();
    hal_buzzer(true); delay(80); hal_buzzer(false);
  } else if (e == BtnEvent::AP_HOLD) {
    net_toggle_ap();
    net_print_ap_pass();
  } else if (e == BtnEvent::FACTORY_RESET) {
    hal_flash_lock();
    cfg_factory_reset();
    hal_flash_unlock();
    hal_buzzer(true); delay(600); hal_buzzer(false);
  }

  if (cfg_take_dirty()) { hal_flash_lock(); cfg_save(); hal_flash_unlock(); }
  http_ws_poll();

  static uint32_t res_last = 0;
  if (millis() - res_last >= 900000UL) { res_last = millis(); res_save(); }

  static uint32_t last = 0;
  if (millis() - last >= 5000) {
    last = millis();
    auto s = state_get();
    auto sd = storage_sd_status();
    auto n = net_status();
    Serial.printf("fsm=%u Tb=%.2f tgt=%.1f gas=%d pump=%d permit=%d faults=0x%08lX "
                  "cyc=%lu/%lu sd=%d rec=%lu | sta=%d ip=%s ap=%d(%u) heap=%lu\n",
      (unsigned)s.fsm, s.t_boiler, s.cool_target, s.gas, s.pump, s.permit,
      (unsigned long)s.faults,
      (unsigned long)s.gas_cycles, (unsigned long)s.pump_cycles,
      sd.history_enabled, (unsigned long)sd.raw_count,
      n.sta_connected, n.ip, n.ap_active, n.ap_clients,
      (unsigned long)ESP.getFreeHeap());
    if (sd.last_error[0]) Serial.printf("[SD] %s\n", sd.last_error);
  }
  vTaskDelay(pdMS_TO_TICKS(50));
}