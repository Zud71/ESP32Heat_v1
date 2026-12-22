#include <unity.h>
#include "ota_sig.h"
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

using namespace ota;

static void make_env(uint8_t* env, uint32_t size, uint8_t key_id) {
  memset(env, 0, SIG_ENV_SIZE);
  memcpy(env, "OTAS", 4);
  env[4] = SIG_VERSION;
  env[5] = key_id;
  env[6] = 0; env[7] = 0;
  env[8]  = (uint8_t)(size);
  env[9]  = (uint8_t)(size >> 8);
  env[10] = (uint8_t)(size >> 16);
  env[11] = (uint8_t)(size >> 24);
  for (int i = 0; i < 32; i++) env[12 + i] = (uint8_t)(i + 1);
  for (int i = 0; i < 64; i++) env[44 + i] = (uint8_t)(0xA0 + i);
}

void test_valid_envelope_parses() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 1234567, 0);
  SigInfo si;
  TEST_ASSERT_EQUAL((int)SigError::OK, (int)sig_parse(env, sizeof(env), 1, si));
  TEST_ASSERT_EQUAL_UINT32(1234567, si.image_size);
  TEST_ASSERT_EQUAL_UINT8(0, si.key_id);
  TEST_ASSERT_EQUAL_UINT8(SIG_VERSION, si.version);
}

void test_payload_is_first_44_bytes() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  SigInfo si;
  sig_parse(env, sizeof(env), 1, si);
  TEST_ASSERT_EQUAL_MEMORY(env, si.payload, SIG_PAYLOAD_SIZE);
}

void test_digest_and_sig_extracted() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  SigInfo si;
  sig_parse(env, sizeof(env), 1, si);
  TEST_ASSERT_EQUAL_MEMORY(env + 12, si.sha256, 32);
  TEST_ASSERT_EQUAL_MEMORY(env + 44, si.sig, 64);
}

void test_size_little_endian() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 0x11223344u, 0);
  SigInfo si;
  sig_parse(env, sizeof(env), 1, si);
  TEST_ASSERT_EQUAL_UINT32(0x11223344u, si.image_size);
}

void test_bad_magic_rejected() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  env[0] = 'X';
  SigInfo si;
  TEST_ASSERT_EQUAL((int)SigError::MAGIC, (int)sig_parse(env, sizeof(env), 1, si));
}

void test_bad_version_rejected() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  env[4] = 2;
  SigInfo si;
  TEST_ASSERT_EQUAL((int)SigError::VERSION, (int)sig_parse(env, sizeof(env), 1, si));
}

void test_key_id_out_of_range_rejected() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 3);
  SigInfo si;
  TEST_ASSERT_EQUAL((int)SigError::KEY_ID, (int)sig_parse(env, sizeof(env), 1, si));
}

void test_zero_keys_rejects_everything() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  SigInfo si;
  // Безопасное состояние по умолчанию: ключей нет -> OTA выключен.
  TEST_ASSERT_EQUAL((int)SigError::KEY_ID, (int)sig_parse(env, sizeof(env), 0, si));
}

void test_reserved_must_be_zero() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  env[6] = 1;
  SigInfo si;
  TEST_ASSERT_EQUAL((int)SigError::RESERVED, (int)sig_parse(env, sizeof(env), 1, si));
}

void test_zero_image_size_rejected() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 0, 0);
  SigInfo si;
  TEST_ASSERT_EQUAL((int)SigError::IMAGE_SIZE, (int)sig_parse(env, sizeof(env), 1, si));
}

void test_wrong_length_rejected() {
  uint8_t env[SIG_ENV_SIZE];
  make_env(env, 4096, 0);
  SigInfo si;

  // Контроль: корректная длина принимается, иначе тест не про длину.
  TEST_ASSERT_EQUAL((int)SigError::OK, (int)sig_parse(env, sizeof(env), 1, si));

  // Короче на байт
  TEST_ASSERT_EQUAL((int)SigError::SIZE, (int)sig_parse(env, sizeof(env) - 1, 1, si));

  // Длиннее на байт
  uint8_t big[SIG_ENV_SIZE + 1];
  memcpy(big, env, SIG_ENV_SIZE);
  big[SIG_ENV_SIZE] = 0;
  TEST_ASSERT_EQUAL((int)SigError::SIZE, (int)sig_parse(big, sizeof(big), 1, si));

  // Нулевой указатель
  TEST_ASSERT_EQUAL((int)SigError::SIZE, (int)sig_parse(nullptr, sizeof(env), 1, si));
}

// Изменение дайджеста меняет подписываемый payload — привязка целостности.
void test_digest_change_alters_payload() {
  uint8_t a[SIG_ENV_SIZE], b[SIG_ENV_SIZE];
  make_env(a, 4096, 0);
  make_env(b, 4096, 0);
  b[20] ^= 0xFF;
  SigInfo sa, sb;
  sig_parse(a, sizeof(a), 1, sa);
  sig_parse(b, sizeof(b), 1, sb);
  TEST_ASSERT_FALSE(memcmp(sa.payload, sb.payload, SIG_PAYLOAD_SIZE) == 0);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_valid_envelope_parses);
  RUN_TEST(test_payload_is_first_44_bytes);
  RUN_TEST(test_digest_and_sig_extracted);
  RUN_TEST(test_size_little_endian);
  RUN_TEST(test_bad_magic_rejected);
  RUN_TEST(test_bad_version_rejected);
  RUN_TEST(test_key_id_out_of_range_rejected);
  RUN_TEST(test_zero_keys_rejects_everything);
  RUN_TEST(test_reserved_must_be_zero);
  RUN_TEST(test_zero_image_size_rejected);
  RUN_TEST(test_wrong_length_rejected);
  RUN_TEST(test_digest_change_alters_payload);
  return UNITY_END();
}