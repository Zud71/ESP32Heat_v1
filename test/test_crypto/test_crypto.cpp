#include <unity.h>
#include "crypto_util.h"
#include <string.h>
#include <stdio.h>

void setUp(void) {}
void tearDown(void) {}

static void hex32(const uint8_t* d, char* out) {
  for (int i = 0; i < 32; i++) sprintf(out + 2*i, "%02x", d[i]);
  out[64] = 0;
}

void test_sha256_abc() {
  uint8_t h[32]; char s[65];
  cryptoutil::sha256((const uint8_t*)"abc", 3, h); hex32(h, s);
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", s);
}

void test_sha256_empty() {
  uint8_t h[32]; char s[65];
  cryptoutil::sha256((const uint8_t*)"", 0, h); hex32(h, s);
  TEST_ASSERT_EQUAL_STRING("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", s);
}

void test_sha256_multiblock() {
  // 1 000 000 символов 'a' — классический вектор FIPS
  const size_t N = 1000000;
  char* buf = (char*)malloc(N);
  memset(buf, 'a', N);
  uint8_t h[32]; char s[65];
  cryptoutil::sha256((const uint8_t*)buf, N, h); hex32(h, s);
  free(buf);
  TEST_ASSERT_EQUAL_STRING("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", s);
}

void test_hmac_rfc4231_case1() {
  uint8_t key[20]; memset(key, 0x0b, 20);
  uint8_t h[32]; char s[65];
  cryptoutil::hmac_sha256(key, 20, (const uint8_t*)"Hi There", 8, h); hex32(h, s);
  TEST_ASSERT_EQUAL_STRING("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", s);
}

void test_pbkdf2_c1() {
  uint8_t dk[32]; char s[65];
  cryptoutil::pbkdf2_hmac_sha256("password", (const uint8_t*)"salt", 4, 1, dk, 32); hex32(dk, s);
  TEST_ASSERT_EQUAL_STRING("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b", s);
}

void test_pbkdf2_c2() {
  uint8_t dk[32]; char s[65];
  cryptoutil::pbkdf2_hmac_sha256("password", (const uint8_t*)"salt", 4, 2, dk, 32); hex32(dk, s);
  TEST_ASSERT_EQUAL_STRING("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43", s);
}

void test_pbkdf2_c4096() {
  uint8_t dk[32]; char s[65];
  cryptoutil::pbkdf2_hmac_sha256("password", (const uint8_t*)"salt", 4, 4096, dk, 32); hex32(dk, s);
  TEST_ASSERT_EQUAL_STRING("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a", s);
}

void test_ct_equal() {
  uint8_t a[4] = {1,2,3,4}, b[4] = {1,2,3,4}, c[4] = {1,2,3,5};
  TEST_ASSERT_TRUE(cryptoutil::ct_equal(a, b, 4));
  TEST_ASSERT_FALSE(cryptoutil::ct_equal(a, c, 4));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha256_abc);
  RUN_TEST(test_sha256_empty);
  RUN_TEST(test_sha256_multiblock);
  RUN_TEST(test_hmac_rfc4231_case1);
  RUN_TEST(test_pbkdf2_c1);
  RUN_TEST(test_pbkdf2_c2);
  RUN_TEST(test_pbkdf2_c4096);
  RUN_TEST(test_ct_equal);
  return UNITY_END();
}