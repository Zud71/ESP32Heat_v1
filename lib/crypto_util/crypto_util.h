#pragma once
#include <stdint.h>
#include <stddef.h>

namespace cryptoutil {

// Потоковый SHA-256 (FIPS 180-4). Нужен для хеширования образа прошивки по кускам.
class Sha256 {
public:
  Sha256() { begin(); }
  void begin();
  void update(const uint8_t* data, size_t len);
  void finish(uint8_t out[32]);
private:
  uint32_t h_[8];
  uint64_t total_;
  uint8_t buf_[64];
  size_t n_;
};

void sha256(const uint8_t* data, size_t len, uint8_t out[32]);

void hmac_sha256(const uint8_t* key, size_t key_len,
                 const uint8_t* msg, size_t msg_len, uint8_t out[32]);

void pbkdf2_hmac_sha256(const char* password,
                        const uint8_t* salt, size_t salt_len,
                        uint32_t iterations,
                        uint8_t* out, size_t out_len);

bool ct_equal(const uint8_t* a, const uint8_t* b, size_t n);

} // namespace cryptoutil