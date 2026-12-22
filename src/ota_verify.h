#pragma once
#include <stdint.h>
#include "../lib/ota_guard/ota_sig.h"

// Криптографическая проверка манифеста. Возвращает false, если ключей нет
// или подпись не совпала. Медленная (~сотни мс на ESP32), вызывается один раз.
bool ota_verify_signature(const ota::SigInfo& si);

uint8_t ota_pubkey_count();