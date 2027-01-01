import os
import subprocess
import sys

# === НАСТРОЙКИ ===
PORT = "COM12"
BAUD = "460800"
CHIP = "esp32s3"
FLASH_SIZE_MB = 16
BLOCK_SIZE = 256 * 1024  # 256 КБ
SECTOR_SIZE = 4 * 1024   # 4 КБ

TOTAL_SIZE = FLASH_SIZE_MB * 1024 * 1024

# Используем тот же esptool, что и PlatformIO (или укажите полный путь из $esp)
ESPTOOL_PATH = os.path.expanduser(r"~\.platformio\packages\tool-esptoolpy\esptool")
ESPTOOL_CMD = [sys.executable, ESPTOOL_PATH] if os.path.exists(ESPTOOL_PATH) else ["esptool"]

TMP_ZEROS = "tmp_zeros.bin"
TMP_PATTERN = "tmp_pattern.bin"


def run_esptool(args):
    cmd = ESPTOOL_CMD + ["--chip", CHIP, "--port", PORT, "--baud", BAUD] + args
    env = os.environ.copy()
    env["PYTHONIOENCODING"] = "utf-8"
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    return res.returncode == 0, res.stdout + res.stderr



def create_test_files(size):
    with open(TMP_ZEROS, "wb") as f:
        f.write(b"\x00" * size)
    pattern = (b"\xAA\x55\xFF\x00" * (size // 4 + 1))[:size]
    with open(TMP_PATTERN, "wb") as f:
        f.write(pattern)


def test_region(offset, size):
    create_test_files(size)
    addr_hex = f"0x{offset:06X}"

    ok1, out1 = run_esptool([
        "write-flash", "-u", "--flash-mode", "dio",
        "--flash-freq", "80m", "--flash-size", f"{FLASH_SIZE_MB}MB",
        addr_hex, TMP_ZEROS
    ])
    if not ok1:
        return False, out1

    ok2, out2 = run_esptool([
        "write-flash", "-u", "--flash-mode", "dio",
        "--flash-freq", "80m", "--flash-size", f"{FLASH_SIZE_MB}MB",
        addr_hex, TMP_PATTERN
    ])
    return ok2, out2


def main():
    print(f"Команда запуска: {' '.join(ESPTOOL_CMD)}")
    print(f"Проверка флеш-памяти с 0x010000 по 0x{TOTAL_SIZE - 1:06X}...\n")

    bad_sectors = []
    first_error_shown = False

    try:
        # Начинаем с 0x040000 (256 КБ), а первые 256 КБ (с 0x008000) проверим отдельно по секторам
        for offset in range(0x040000, TOTAL_SIZE, BLOCK_SIZE):
            end_offset = offset + BLOCK_SIZE - 1
            sys.stdout.write(f"Блок 0x{offset:06X} - 0x{end_offset:06X} ... ")
            sys.stdout.flush()

            ok, err_log = test_region(offset, BLOCK_SIZE)
            if ok:
                print("OK")
            else:
                print("ОШИБКА! Сканирую по секторам (4 КБ)...")
                if not first_error_shown:
                    print("\n--- Лог первой ошибки (для проверки) ---")
                    print(err_log.strip()[-500:])
                    print("----------------------------------------\n")
                    first_error_shown = True

                for sec_offset in range(offset, offset + BLOCK_SIZE, SECTOR_SIZE):
                    sec_ok, _ = test_region(sec_offset, SECTOR_SIZE)
                    if not sec_ok:
                        print(f"  [!] Битый сектор: 0x{sec_offset:06X}")
                        bad_sectors.append(sec_offset)

    finally:
        for tmp in (TMP_ZEROS, TMP_PATTERN):
            if os.path.exists(tmp):
                os.remove(tmp)

    print("\n" + "=" * 50)
    if not bad_sectors:
        print("Битых секторов с 0x040000 по 0xFFFFFF не найдено!")
    else:
        print(f"Найдено поврежденных секторов: {len(bad_sectors)}")
        for addr in bad_sectors:
            print(f"  - 0x{addr:06X}")
    print("=" * 50)


if __name__ == "__main__":
    main()
