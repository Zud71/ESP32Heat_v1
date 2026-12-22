#!/usr/bin/env python3
"""Подпись образа прошивки.
    python tools/ota_sign.py .pio/build/esp32s3/firmware.bin firmware.sig
"""
import hashlib, pathlib, struct, sys

try:
    from nacl.signing import SigningKey
except ImportError:
    sys.exit("Нужен PyNaCl: pip install pynacl")

ROOT = pathlib.Path(__file__).resolve().parents[1]

if len(sys.argv) != 3:
    sys.exit("Использование: ota_sign.py <firmware.bin> <out.sig>")

img_path = pathlib.Path(sys.argv[1])
sig_path = pathlib.Path(sys.argv[2])
key_path = ROOT / "secrets/ota_ed25519.key"
if not key_path.exists():
    sys.exit("Нет ключа. Сначала: python tools/ota_keys.py")

img = img_path.read_bytes()
digest = hashlib.sha256(img).digest()
sk = SigningKey(key_path.read_bytes())

header = b"OTAS" + bytes([1, 0, 0, 0]) + struct.pack("<I", len(img)) + digest
assert len(header) == 44, len(header)
signature = sk.sign(header).signature          # Ed25519 над 44 байтами манифеста
env = header + signature
assert len(env) == 108, len(env)

sig_path.write_bytes(env)
print(f"Образ: {img_path.name}  {len(img)} байт")
print(f"SHA256: {digest.hex()}")
print(f"Подпись: {sig_path}  ({len(env)} байт)")