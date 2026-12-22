#include "crypto_util.h"
#include <string.h>

namespace cryptoutil {

static const uint32_t K[64] = {
  0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
  0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
  0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
  0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
  0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
  0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
  0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
  0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

static void sha_block(uint32_t h[8], const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) {
    w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) |
           ((uint32_t)p[4*i+2] << 8) | (uint32_t)p[4*i+3];
  }
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15] >> 3);
    uint32_t s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2] >> 10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
    uint32_t ch = (e & f) ^ ((~e) & g);
    uint32_t t1 = hh + S1 + ch + K[i] + w[i];
    uint32_t S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
    uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + maj;
    hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
  }
  h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d;
  h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

void Sha256::begin() {
  h_[0]=0x6a09e667u; h_[1]=0xbb67ae85u; h_[2]=0x3c6ef372u; h_[3]=0xa54ff53au;
  h_[4]=0x510e527fu; h_[5]=0x9b05688cu; h_[6]=0x1f83d9abu; h_[7]=0x5be0cd19u;
  total_ = 0; n_ = 0;
}

void Sha256::update(const uint8_t* d, size_t len) {
  total_ += len;
  while (len) {
    size_t take = 64 - n_;
    if (take > len) take = len;
    memcpy(buf_ + n_, d, take);
    n_ += take; d += take; len -= take;
    if (n_ == 64) { sha_block(h_, buf_); n_ = 0; }
  }
}

void Sha256::finish(uint8_t out[32]) {
  uint64_t bits = total_ * 8;
  uint8_t pad = 0x80, zero = 0;
  update(&pad, 1);
  while (n_ != 56) update(&zero, 1);
  uint8_t lenbe[8];
  for (int i = 0; i < 8; i++) lenbe[i] = (uint8_t)(bits >> (56 - 8*i));
  update(lenbe, 8);
  for (int i = 0; i < 8; i++) {
    out[4*i]   = (uint8_t)(h_[i] >> 24);
    out[4*i+1] = (uint8_t)(h_[i] >> 16);
    out[4*i+2] = (uint8_t)(h_[i] >> 8);
    out[4*i+3] = (uint8_t)(h_[i]);
  }
}

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  Sha256 s; s.update(data, len); s.finish(out);
}

static void hmac_keys(const uint8_t* key, size_t key_len, uint8_t ipad[64], uint8_t opad[64]) {
  uint8_t k[64];
  memset(k, 0, 64);
  if (key_len > 64) sha256(key, key_len, k);
  else if (key_len) memcpy(k, key, key_len);
  for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
}

static void hmac_run(const uint8_t ipad[64], const uint8_t opad[64],
                     const uint8_t* m1, size_t l1,
                     const uint8_t* m2, size_t l2, uint8_t out[32]) {
  uint8_t inner[32], tmp[32];
  Sha256 s;
  s.begin(); s.update(ipad, 64);
  if (l1) s.update(m1, l1);
  if (l2) s.update(m2, l2);
  s.finish(inner);
  s.begin(); s.update(opad, 64); s.update(inner, 32);
  s.finish(tmp);
  memcpy(out, tmp, 32);   // tmp отдельно: out может алиасить m1
}

void hmac_sha256(const uint8_t* key, size_t key_len,
                 const uint8_t* msg, size_t msg_len, uint8_t out[32]) {
  uint8_t ipad[64], opad[64];
  hmac_keys(key, key_len, ipad, opad);
  hmac_run(ipad, opad, msg, msg_len, nullptr, 0, out);
}

void pbkdf2_hmac_sha256(const char* password,
                        const uint8_t* salt, size_t salt_len,
                        uint32_t iterations, uint8_t* out, size_t out_len) {
  if (!out_len || !iterations) return;
  uint8_t ipad[64], opad[64];
  hmac_keys((const uint8_t*)password, strlen(password), ipad, opad);

  uint32_t blocks = (uint32_t)((out_len + 31) / 32);
  for (uint32_t i = 1; i <= blocks; i++) {
    uint8_t be[4] = { (uint8_t)(i>>24), (uint8_t)(i>>16), (uint8_t)(i>>8), (uint8_t)i };
    uint8_t U[32], T[32];
    hmac_run(ipad, opad, salt, salt_len, be, 4, U);
    memcpy(T, U, 32);
    for (uint32_t j = 1; j < iterations; j++) {
      hmac_run(ipad, opad, U, 32, nullptr, 0, U);
      for (int k = 0; k < 32; k++) T[k] ^= U[k];
    }
    size_t off = (size_t)(i - 1) * 32;
    size_t take = out_len - off; if (take > 32) take = 32;
    memcpy(out + off, T, take);
  }
}

bool ct_equal(const uint8_t* a, const uint8_t* b, size_t n) {
  uint8_t diff = 0;
  for (size_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
  return diff == 0;
}

} // namespace cryptoutil