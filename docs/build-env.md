# ESP32Heat — зафиксированное окружение сборки

Обновлять при каждом изменении `platformio.ini` или версий библиотек.
Получено командой: `pio pkg list -e esp32s3`

## Платформа и тулчейн

| Пакет | Версия | Источник |
|---|---|---|
| espressif32 (pioarduino) | 61.4.0+sha.23ebbeb | git tag `61.04.00` |
| framework-arduinoespressif32 | 4.0.0 | esp32-core-4.0.0.tar.xz |
| framework-arduinoespressif32-libs | 6.1.1+sha.051e4c4eb20 | esp32-core-4.0.0-libs.tar.xz |
| toolchain-xtensa-esp-elf | 15.2.0+20251204 | GCC 15.2 |
| tool-esptoolpy | 5.6.0 | |
| tool-xtensa-esp-elf-gdb | 17.1.0+20260402 | |
| tool-esp-rom-elfs | 2026.5.28 | |
| contrib-piohome | 3.4.4 | |

## Библиотеки

| Библиотека | Версия | Требование |
|---|---|---|
| OneWire | 2.3.8 | ^2.3.8 |
| DallasTemperature | 3.11.0 | ^3.11.0 |
| Adafruit ADS1X15 | 2.6.2 | ^2.5.0 |
| Adafruit BusIO | 1.17.4 | транзитивно |
| ArduinoJson | 7.4.3 | ^7.2.0 |
| AsyncTCP (mathieucarbou) | 3.3.2 | ^3.3.2 |
| ESPAsyncWebServer (mathieucarbou) | 3.6.0 | ^3.6.0 |

## Целевая плата

ESP32-S3-DevKitC-1, модуль N16R8 (16 МБ flash QIO, 8 МБ PSRAM OPI).
Партиции: `partitions.csv` (ota_0/ota_1 по 4 МБ, spiffs 2 МБ, nvs 24 КБ, coredump 64 КБ).

## Правила

1. Платформа пинуется **тегом**, не веткой. CI проверяет наличие `#<tag>` и отсутствие `#develop`.
2. Короткий SHA в `platform=` не работает: PlatformIO делает `git fetch --depth=1 origin <ref>`,
   а GitHub отдаёт только имя ветки, тег или полный 40-символьный SHA.
3. При смене версии ядра — прогнать `pio test -e native` и `pio run -e esp32s3`,
   обновить эту таблицу.

## Известные особенности ядра 4.0.0 / IDF 6.1.1

- Arduino определяет макрос `PI` → наш регулятор называется `PiController`.
- Arduino определяет макрос `F(x)` → в коде не использовать `F` как имя функции/лямбды.
- `ESPmDNS::addServiceTxt` имеет перегрузки `char*` / `const char*` / `String`;
  все аргументы передавать как `const char*`, иначе ambiguous.
- `uint32_t` на Xtensa = `unsigned long` → в printf использовать `%08lX` + каст.
- Инкремент `volatile`-переменных deprecated в C++20 → читать/писать явно.