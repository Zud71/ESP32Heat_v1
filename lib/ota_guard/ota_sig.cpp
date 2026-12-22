#include "ota_sig.h"
#include <string.h>

namespace ota {

SigError sig_parse(const uint8_t* buf, size_t len, uint8_t key_count, SigInfo& out) {
  if (!buf || len != SIG_ENV_SIZE) return SigError::SIZE;
  if (memcmp(buf, "OTAS", 4) != 0) return SigError::MAGIC;
  if (buf[4] != SIG_VERSION)       return SigError::VERSION;
  if (key_count == 0 || buf[5] >= key_count) return SigError::KEY_ID;
  if (buf[6] != 0 || buf[7] != 0)  return SigError::RESERVED;

  uint32_t size = (uint32_t)buf[8] | ((uint32_t)buf[9] << 8) |
                  ((uint32_t)buf[10] << 16) | ((uint32_t)buf[11] << 24);
  if (size == 0) return SigError::IMAGE_SIZE;

  out.version = buf[4];
  out.key_id = buf[5];
  out.image_size = size;
  memcpy(out.sha256, buf + 12, 32);
  memcpy(out.sig, buf + 44, 64);
  memcpy(out.payload, buf, SIG_PAYLOAD_SIZE);
  return SigError::OK;
}

const char* sig_error_name(SigError e) {
  switch (e) {
    case SigError::OK:         return "OK";
    case SigError::SIZE:       return "E_SIG_SIZE";
    case SigError::MAGIC:      return "E_SIG_MAGIC";
    case SigError::VERSION:    return "E_SIG_VERSION";
    case SigError::KEY_ID:     return "E_SIG_KEY_ID";
    case SigError::RESERVED:   return "E_SIG_RESERVED";
    case SigError::IMAGE_SIZE: return "E_SIG_IMAGE_SIZE";
    default:                   return "E_SIG";
  }
}

} // namespace ota