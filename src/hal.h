#pragma once
#include <stdint.h>

namespace pins {
constexpr int OW_BOILER = 4, OW_LOOP = 5, OW_OUT = 6, OW_PWR_EN = 7;
constexpr int EMF_SENSE = 8;                    // ADC1_CH7
constexpr int I2C_SDA = 9, I2C_SCL = 47;        // резерв под DS3231
constexpr int SD_CS = 10, SD_MOSI = 11, SD_SCLK = 12, SD_MISO = 13;
constexpr int RELAY_GAS = 15, RELAY_PUMP = 16, BUZZER = 18;
constexpr int SIM_STATUS = 21, SIM_PWRKEY = 39, SIM_RESET = 40, SIM_TX = 41, SIM_RX = 42;
constexpr int RGB_LED = 48;                     // WS2812 на плате rev 1.4
constexpr int BUTTON = 0, VBAT = 1, MAINS = 2;
// OW_PWR_EN: верхний PNP-ключ. LOW = питание датчиков подано, HIGH/Z = снято.
// GPIO14 свободен: на модуле microSD нет концевика Card Detect.
// GPIO17 свободен: зарядовая помпа удалена из проекта.
// GPIO38 свободен: на rev 1.4 светодиод на 48.
}

enum class BtnEvent : uint8_t { NONE, SHORT, DOUBLE, AP_HOLD, FACTORY_RESET };

void hal_safe_gpio_first();
void hal_init();
void hal_tick_100ms();
void hal_gas(bool on);
void hal_pump(bool on);
bool hal_gas_read();
void hal_beat();
uint32_t hal_beat_age_ms();
bool hal_mains_present();
float hal_vbat();
float hal_emf_mv();
void hal_buzzer(bool on);
BtnEvent hal_button_poll();
void hal_wdt_reset();
void hal_flash_lock();
void hal_flash_unlock();
void hal_io_pause(bool paused);
bool hal_io_paused();