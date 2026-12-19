# ESP32Heat Pin Map (ESP32-S3-WROOM-1-N16R8, DevKitC-1)

## Запрещено использовать
GPIO19,20 (USB), GPIO26–32 (flash), GPIO33–37 (octal PSRAM),
GPIO43,44 (UART0), GPIO45,46 (strapping). GPIO0/3 — strapping, с оговорками.

## Карта
| GPIO | Функция | Напр. | Pull | Arduino init | Примечание |
|---|---|---|---|---|---|
| 4 | OW_BOILER | OD | ext 4.7k | OneWire(4) | отдельная шина, основной датчик |
| 5 | OW_LOOP (SUPPLY+RETURN) | OD | ext 4.7k | OneWire(5) | вторая шина |
| 6 | OW_OUTDOOR | OD | ext 4.7k | OneWire(6) | TVS+GDT, либо wireless |
| 7 | OW_PWR_EN | OUT | pull-down | pinMode(7,OUTPUT) | power-cycle шин |
| 8 | I2C_SDA (изолир.) | OD | ext 4.7k | Wire.begin(8,9) | ADuM1250 → ADS1115 |
| 9 | I2C_SCL (изолир.) | OD | ext 4.7k | — | изолированная сторона |
| 10 | SD_CS | OUT | pull-up | SPI.begin(12,13,11,10) | |
| 11 | SD_MOSI | OUT | — | — | |
| 12 | SD_SCLK | OUT | — | — | ≤4 МГц для 5 В модулей |
| 13 | SD_MISO | IN | — | — | 3.3 В-нативный слот предпочтительнее |
| 14 | SD_CD | IN | pull-up | pinMode(14,INPUT_PULLUP) | детект карты |
| 15 | RELAY_GAS | OUT | **ext pull-down 10k** | pinMode(15,OUTPUT) | NO, замкнут=нагрев |
| 16 | RELAY_PUMP | OUT | ext pull-down 10k | pinMode(16,OUTPUT) | снаббер обязателен |
| 17 | GAS_HEARTBEAT | OUT | — | hw_timer ISR 10 кГц | **НЕ LEDC**; зарядовая помпа |
| 18 | BUZZER | OUT | — | ledcAttach(18,2000,10) | пассивный, LEDC только для звука |
| 21 | SIM_STATUS/NET | IN | — | pinMode(21,INPUT) | |
| 38 | RGB_LED (board v1.1) | OUT | — | NeoPixel | v1.0 → GPIO48 |
| 39 | SIM_PWRKEY | OUT | pull-up | pinMode(39,OUTPUT) | |
| 40 | SIM_RESET | OUT | pull-up | pinMode(40,OUTPUT) | |
| 41 | ESP_TX → SIM_RX | OUT | — | Serial1 | level shifter 1k/2k |
| 42 | SIM_TX → ESP_RX | IN | — | Serial1.begin(9600,SERIAL_8N1,42,41) | 2.8 В логика |
| 47 | SIM_RI / резерв | IN | — | — | |
| 48 | резерв / LED v1.0 | OUT | — | — | |
| 0 | BUTTON | IN | pull-up | pinMode(0,INPUT_PULLUP) | не нажимать при сбросе |
| 1 | VBAT_SENSE | ADC1_CH0 | — | analogReadMilliVolts(1) | делитель |
| 2 | MAINS_PRESENT | ADC1_CH1 | — | analogReadMilliVolts(2) | делитель шины 5 В до диода |
| 3 | PUMP_CURRENT (резерв) | ADC1_CH2 | — | не устанавливать | strapping-оговорка |

## Инициализация (порядок важен для безопасности)
```cpp
// 1) Реле в безопасное состояние ДО любой периферии
pinMode(15, OUTPUT); digitalWrite(15, LOW);
pinMode(16, OUTPUT); digitalWrite(16, LOW);
pinMode(7, OUTPUT);  digitalWrite(7, LOW);   // питание шин 1-Wire off
// 2) heartbeat-таймер (gated по живости control)
// 3) сенсоры, конфиг, сеть, UI