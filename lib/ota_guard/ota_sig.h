#pragma once
#include <stdint.h>
#include <stddef.h>

namespace ota {

// Конверт подписи. Подписываются первые 44 байта (заголовок + дайджест),
// что привязывает к подписи и размер образа, и его SHA-256.
//
//  0..3   magic "OTAS"
//  4      version = 1
//  5      key_id
//  6..7   reserved, должны быть 0
//  8..11  image_size, little-endian
// 12..43  sha256 образа
// 44..107 подпись Ed25519 над байтами 0..43
constexpr size_t SIG_ENV_SIZE     = 108;
constexpr size_t SIG_PAYLOAD_SIZE = 44;
constexpr uint8_t SIG_VERSION     = 1;

struct SigInfo {
  uint8_t  version = 0;
  uint8_t  key_id = 0;
  uint32_t image_size = 0;
  uint8_t  sha256[32] = {0};
  uint8_t  sig[64] = {0};
  uint8_t  payload[SIG_PAYLOAD_SIZE] = {0};
};

enum class SigError : uint8_t { OK, SIZE, MAGIC, VERSION, KEY_ID, RESERVED, IMAGE_SIZE };

// Чистая проверка формата. Криптографическая проверка подписи — отдельно,
// на стороне прошивки (Ed25519), чтобы этот модуль тестировался на хосте.
SigError sig_parse(const uint8_t* buf, size_t len, uint8_t key_count, SigInfo& out);

const char* sig_error_name(SigError e);

} // namespace ota