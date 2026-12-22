#pragma once
#include <stdint.h>

// ЗАГЛУШКА. Заменяется генератором: python tools/ota_keys.py
// Пока OTA_PUBKEY_N == 0, проверка подписи всегда отклоняет образ,
// то есть OTA фактически выключен. Это безопасное состояние по умолчанию.
static const uint8_t OTA_PUBKEYS[1][32] = { {0} };
static const uint8_t OTA_PUBKEY_N = 0;