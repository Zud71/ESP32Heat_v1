#pragma once
#include <stdint.h>
#include <stddef.h>

namespace cryptoutil {

void sha256(const uint8_t* data, size_t len, uint8_t out[32]);

void hmac_sha256(const uint8_t* key, size_t key_len,
                 const uint8_t* msg, size_t msg_len, uint8_t out[32]);

void pbkdf2_hmac_sha256(const char* password,
                        const uint8_t* salt, size_t salt_len,
                        uint32_t iterations,
                        uint8_t* out, size_t out_len);

// Сравнение за постоянное время (не зависит от позиции первого различия).
bool ct_equal(const uint8_t* a, const uint8_t* b, size_t n);

} // namespace cryptoutil