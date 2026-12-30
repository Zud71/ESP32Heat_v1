import os
import subprocess
import sys
import time

# === НАСТРОЙКИ ===
PORT = "COM12"
BAUD = "460800"
CHIP = "esp32s3"
FLASH_SIZE_MB = 16
BLOCK_SIZE = 256 * 1024  # 256 КБ
SECTOR_SIZE = 4 * 1024   # 4 КБ

TOTAL_SIZE = FLASH_SIZE_MB * 1024 * 1024

ESPTOOL_PATH = os.path.expanduser(r"~\.platformio\packages\tool-esptoolpy\esptool.py")
ESPTOOL_CMD = [sys.executable, ESPTOOL_PATH] if os.path.exists(ESPTOOL_PATH) else ["esptool"]

TMP_ZEROS = "tmp_zeros.bin"
TMP_PATTERN = "tmp_pattern.bin"


def run_esptool(args):
    # Флаг --after no-reset не дает порту отваливаться при частых перезапусках
    cmd = ESPTOOL_CMD + ["--chip", CHIP, "--port", PORT, "--baud", BAUD, "--after", "no-reset"] + args
    env = os.environ.copy()
    env["PYTHONIOENCODING"] = "utf-8"
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    time.sleep(0.1)  # Небольшая пауза для стабилизации COM-порта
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
    print("Проверка непроверенных участков (начало и хвост)...\n")
    bad_sectors = []

    # Список непроверенных диапазонов: (начальный_адрес, конечный_адрес, размер_шага)
    ranges_to_check = [
        (0x010000, 0x040000, 0x030000),      # Начало (192 КБ: где ota_0 и бутлоадер)
        (0xF80000, TOTAL_SIZE, BLOCK_SIZE),  # Конец (последние 512 КБ)
    ]

    try:
        for start_addr, end_addr, step in ranges_to_check:
            for offset in range(start_addr, end_addr, step):
                chunk_end = offset + step - 1
                sys.stdout.write(f"Участок 0x{offset:06X} - 0x{chunk_end:06X} ... ")
                sys.stdout.flush()

                ok, err_log = test_region(offset, step)
                if ok:
                    print("OK")
                else:
                    print("ОШИБКА! Сканирую по секторам (4 КБ)...")
                    print(err_log.strip()[-300:])
                    for sec_offset in range(offset, offset + step, SECTOR_SIZE):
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
        print("Оба участка полностью исправны! Весь чип 16 МБ чист.")
    else:
        print(f"Найдено поврежденных секторов: {len(bad_sectors)}")
        for addr in bad_sectors:
            print(f"  - 0x{addr:06X}")
    print("=" * 50)


if __name__ == "__main__":
    main()
