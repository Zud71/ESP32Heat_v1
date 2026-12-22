#include "ota_verify.h"
#include "ota_keys.h"
#include <Crypto.h>
#include <Ed25519.h>

uint8_t ota_pubkey_count() { return OTA_PUBKEY_N; }

bool ota_verify_signature(const ota::SigInfo& si) {
  if (OTA_PUBKEY_N == 0) return false;
  if (si.key_id >= OTA_PUBKEY_N) return false;
  return Ed25519::verify(si.sig, OTA_PUBKEYS[si.key_id],
                         si.payload, ota::SIG_PAYLOAD_SIZE);
}