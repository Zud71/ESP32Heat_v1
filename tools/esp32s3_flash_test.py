#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Блочная проверка флеш памяти на ESP32-S3 через esptool v5.6.0.

Проверка идет крупными блоками. Если блок плохой, он дробится на более
мелкие куски до сектора 4KB. Дополнительно можно локализовать плохие
страницы по 256 байт внутри битого сектора.

Без восстановления данных.
Проверяемая область стирается и перезаписывается.
"""

import ctypes
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from typing import List, Tuple


# ============================================================
# НАСТРОЙКИ
# ============================================================

ESPTOOL_PATH = os.path.expanduser(
    r"~\.platformio\packages\tool-esptoolpy\esptool"
)

PORT = "COM12"
BAUD = 460800
CHIP = "esp32s3"

BIG_BLOCK_SIZE = 256 * 1024      # 256KB
SECTOR_SIZE = 4096               # минимальный блок стирания
PAGE_SIZE = 256                  # страница SPI flash

PAGE_DETAIL = True

TEST_OFFSET: int | None = None
TEST_SIZE: int | None = None
FLASH_SIZE: int | None = None

DEBUG = False
PAUSE_AFTER_COMMAND = 0.1
EXTRA_ARGS: List[str] = []

CMD_FLASH_ID = "flash-id"
CMD_READ_FLASH = "read-flash"
CMD_WRITE_FLASH = "write-flash"
CMD_ERASE_REGION = "erase-region"

# Глобальное временное хранилище
TMP_DIR: str = ""


def find_esptool() -> str:
    base = os.path.abspath(os.path.expanduser(ESPTOOL_PATH))
    d = os.path.dirname(base)

    candidates = [
        base,
        base + ".py",
        base + ".exe",
        base + ".EXE",
        os.path.join(d, "esptool.py"),
        os.path.join(d, "esptool.exe"),
        os.path.join(d, "esptool.EXE"),
    ]

    for c in candidates:
        if os.path.isfile(c):
            return c

    for name in ("esptool", "esptool.py", "esptool.exe"):
        p = shutil.which(name)
        if p:
            return p

    raise FileNotFoundError(
        "Не найден esptool. Ожидался один из файлов:\n"
        + "\n".join(candidates)
    )


try:
    TOOL = find_esptool()
except FileNotFoundError as e:
    sys.exit(str(e))


def build_base_cmd() -> List[str]:
    if TOOL.lower().endswith((".exe", ".bat", ".cmd")):
        return [TOOL]
    return [sys.executable, TOOL]


def force_utf8_console() -> None:
    if os.name != "nt":
        return
    try:
        kernel32 = ctypes.windll.kernel32
        kernel32.SetConsoleCP(65001)
        kernel32.SetConsoleOutputCP(65001)
    except Exception:
        pass


def make_esptool_env() -> dict:
    env = os.environ.copy()
    env["PYTHONUTF8"] = "1"
    env["PYTHONIOENCODING"] = "utf-8"
    env["PYTHONLEGACYWINDOWSSTDIO"] = "0"
    env["NO_COLOR"] = "1"
    env["TERM"] = "dumb"
    return env


def run_esptool(command: str, args: List[str], silent: bool = True, timeout: int = 1800) -> Tuple[bool, str]:
    cmd = (
        build_base_cmd()
        + ["--chip", CHIP, "--port", PORT, "--baud", str(BAUD)]
        + EXTRA_ARGS
    )

    if silent:
        cmd.append("--silent")

    cmd.append(command)
    cmd.extend(args)

    if DEBUG:
        print("CMD:", " ".join(cmd))

    env = make_esptool_env()

    try:
        p = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            env=env,
            timeout=timeout,
            text=False,
        )
    except subprocess.TimeoutExpired:
        return False, "timeout"

    out = p.stdout.decode("utf-8", "replace") if p.stdout else ""

    if DEBUG and out.strip():
        print(out.strip())

    if PAUSE_AFTER_COMMAND:
        time.sleep(PAUSE_AFTER_COMMAND)

    return p.returncode == 0, out


def show_error_tail(out: str, max_lines: int = 8) -> None:
    lines = [ln.rstrip() for ln in (out or "").splitlines() if ln.strip()]
    if not lines:
        return
    print("      esptool error tail:")
    for ln in lines[-max_lines:]:
        print("       ", ln)


def parse_size_text(text: str) -> int | None:
    m = re.search(
        r"(?:detected\s+)?flash size:\s*([\d.]+)\s*([KM])B",
        text,
        re.IGNORECASE,
    )
    if not m:
        return None

    value = float(m.group(1))
    unit = m.group(2).upper()

    if unit == "K":
        return int(value * 1024)
    if unit == "M":
        return int(value * 1024 * 1024)
    return None


def parse_flash_device_size(text: str) -> int | None:
    m = re.search(r"Device:\s*(?:0x)?([0-9A-Fa-f]{4})", text, re.IGNORECASE)
    if m:
        dev = int(m.group(1), 16)
        low = dev & 0xFF
        if 12 <= low <= 26:
            return 1 << low
    return None


def get_flash_size() -> int:
    if FLASH_SIZE:
        return FLASH_SIZE

    ok, out = run_esptool(CMD_FLASH_ID, [], silent=False)
    if ok:
        size = parse_size_text(out)
        if not size:
            size = parse_flash_device_size(out)
        if size:
            return size

    sys.exit(
        "Не удалось автоматически определить размер flash.\n"
        "Задайте FLASH_SIZE вручную в начале скрипта.\n"
        "Например: FLASH_SIZE = 16 * 1024 * 1024\n\n"
        "Последний вывод esptool:\n\n" + out
    )


def parse_size_cli(value: str) -> int:
    value = value.strip().lower()
    if value.startswith("0x"):
        return int(value, 16)

    m = re.fullmatch(r"(\d+(?:\.\d+)?)\s*([km]?)b?", value)
    if not m:
        raise ValueError(f"Не удалось разобрать размер: {value!r}")

    num = float(m.group(1))
    unit = m.group(2)
    mult = 1
    if unit == "k":
        mult = 1024
    elif unit == "m":
        mult = 1024 * 1024
    return int(num * mult)


def human_size(size: int) -> str:
    if size >= 1024 * 1024 and size % (1024 * 1024) == 0:
        return f"{size // (1024 * 1024)}MB"
    if size >= 1024 and size % 1024 == 0:
        return f"{size // 1024}KB"
    return f"{size}B"


def make_pattern(offset: int, size: int) -> bytes:
    base = (offset ^ (offset >> 8) ^ (offset >> 16) ^ (offset >> 24)) & 0xFF
    return bytes(((base + i) & 0xFF) for i in range(size))


def load_file(path: str) -> bytes:
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError:
        return b""


def tmp_file(name: str) -> str:
    return os.path.join(TMP_DIR, name)


def compare_data(expected: bytes, actual: bytes, offset: int) -> Tuple[bool, str]:
    if len(actual) != len(expected):
        return False, f"прочитано {len(actual)} байт, ожидалось {len(expected)}"

    if expected == actual:
        return True, "ok"

    first = -1
    bad_bytes = 0
    bad_bits = 0

    for i in range(len(expected)):
        e = expected[i]
        a = actual[i]
        if e != a:
            if first == -1:
                first = offset + i
            bad_bytes += 1
            bad_bits += bin(e ^ a).count("1")

    return False, (
        f"первая ошибка {hex(first)}, "
        f"битых байт {bad_bytes}, битых бит {bad_bits}"
    )


def erase_region(offset: int, size: int) -> Tuple[bool, str]:
    return run_esptool(CMD_ERASE_REGION, [hex(offset), hex(size)])


def write_pattern_to_flash(offset: int, size: int) -> Tuple[bool, str, bytes]:
    pattern = make_pattern(offset, size)
    path = tmp_file(f"w_{offset:#x}_{size:#x}.bin")

    try:
        with open(path, "wb") as f:
            f.write(pattern)
    except OSError as e:
        return False, f"cannot create pattern file: {e}", pattern

    ok, out = run_esptool(CMD_WRITE_FLASH, [hex(offset), path])
    if not ok:
        return False, out, pattern
    return True, "ok", pattern


def read_flash_region(offset: int, size: int) -> Tuple[bool, str, bytes]:
    path = tmp_file(f"r_{offset:#x}_{size:#x}.bin")
    ok, out = run_esptool(CMD_READ_FLASH, [hex(offset), hex(size), path])

    if not ok:
        return False, out, b""
    if not os.path.isfile(path):
        return False, "read file not created", b""
    if os.path.getsize(path) != size:
        return False, f"read file size {os.path.getsize(path)} != requested {size}", b""
    return True, "ok", load_file(path)


def test_block(offset: int, size: int, depth: int = 0) -> Tuple[bool, str]:
    ok, out = erase_region(offset, size)
    if not ok:
        return False, f"erase failed: {out}"

    ok, out, pattern = write_pattern_to_flash(offset, size)
    if not ok:
        return False, f"write failed: {out}"

    ok, out, data = read_flash_region(offset, size)
    if not ok:
        return False, f"read failed: {out}"

    ok_cmp, reason = compare_data(pattern, data, offset)
    if ok_cmp:
        return True, "ok"
    return False, reason


def check_pages_in_sector(offset: int, depth: int = 0) -> List[Tuple[int, int, str]]:
    bad: List[Tuple[int, int, str]] = []
    indent = "  " * depth
    print(f"{indent}sector {hex(offset)}: checking pages ...")

    ok, out = erase_region(offset, SECTOR_SIZE)
    if not ok:
        bad.append((offset, SECTOR_SIZE, f"page mode erase failed: {out}"))
        return bad

    pages = SECTOR_SIZE // PAGE_SIZE
    for p in range(pages):
        page_offset = offset + p * PAGE_SIZE
        ok_w, out_w, pattern = write_pattern_to_flash(page_offset, PAGE_SIZE)
        if not ok_w:
            bad.append((page_offset, PAGE_SIZE, f"page write failed: {out_w}"))
            continue

        ok_r, out_r, data = read_flash_region(page_offset, PAGE_SIZE)
        if not ok_r:
            bad.append((page_offset, PAGE_SIZE, f"page read failed: {out_r}"))
            continue

        ok_cmp, reason = compare_data(pattern, data, page_offset)
        if not ok_cmp:
            bad.append((page_offset, PAGE_SIZE, reason))
            print(f"{indent}  page {hex(page_offset)}: BAD ({reason})")
        elif DEBUG:
            print(f"{indent}  page {hex(page_offset)}: OK")

    if not bad:
        print(f"{indent}sector {hex(offset)}: page check found no bad pages, but sector test failed earlier")
    return bad


def check_block_recursive(offset: int, size: int, depth: int = 0) -> List[Tuple[int, int, str]]:
    indent = "  " * depth
    ok, reason = test_block(offset, size, depth)

    if ok:
        print(f"{indent}{hex(offset)} [{human_size(size)}] OK")
        return []

    print(f"{indent}{hex(offset)} [{human_size(size)}] BAD ({reason})")

    if size == SECTOR_SIZE:
        if PAGE_DETAIL:
            return check_pages_in_sector(offset, depth + 1)
        return [(offset, size, reason)]

    parts: List[Tuple[int, int]] = []
    if size % (4 * SECTOR_SIZE) == 0:
        sub = size // 4
        for i in range(4):
            parts.append((offset + i * sub, sub))
    else:
        sectors = size // SECTOR_SIZE
        for i in range(sectors):
            parts.append((offset + i * SECTOR_SIZE, SECTOR_SIZE))

    print(f"{indent}split {hex(offset)} [{human_size(size)}] -> {len(parts)} parts")
    bad: List[Tuple[int, int, str]] = []
    for sub_offset, sub_size in parts:
        bad.extend(check_block_recursive(sub_offset, sub_size, depth + 1))
    return bad


def scan_region(offset: int, size: int) -> List[Tuple[int, int, str]]:
    bad: List[Tuple[int, int, str]] = []
    pos = offset
    end = offset + size

    while pos < end:
        block_size = min(BIG_BLOCK_SIZE, end - pos)
        block_size = (block_size // SECTOR_SIZE) * SECTOR_SIZE
        if block_size <= 0:
            break
        bad.extend(check_block_recursive(pos, block_size, 0))
        pos += block_size
    return bad


def main() -> None:
    global TMP_DIR, TEST_OFFSET, TEST_SIZE, FLASH_SIZE

    force_utf8_console()

    flash_size = get_flash_size()
    flash_size = (flash_size // SECTOR_SIZE) * SECTOR_SIZE
    print(f"Flash size: {flash_size} bytes, {hex(flash_size)}, {human_size(flash_size)}")

    start = 0 if TEST_OFFSET is None else TEST_OFFSET
    size = (flash_size - start) if TEST_SIZE is None else TEST_SIZE

    if start < 0:
        sys.exit("TEST_OFFSET не может быть отрицательным.")
    if start % SECTOR_SIZE != 0:
        sys.exit(f"TEST_OFFSET должен быть кратен {SECTOR_SIZE}. Получено: {hex(start)}")

    size = (size // SECTOR_SIZE) * SECTOR_SIZE
    if size <= 0:
        sys.exit("Область проверки пустая.")
    if start + size > flash_size:
        sys.exit(f"Область проверки выходит за пределы flash: start={hex(start)}, size={hex(size)}, flash_size={hex(flash_size)}")

    print(f"Проверяемая область: start={hex(start)}, size={hex(size)}, {human_size(size)}")
    print("ВНИМАНИЕ: проверяемая область будет стёрта и перезаписана.")

    with tempfile.TemporaryDirectory(prefix="esp32s3_flash_test_") as tmp:
        TMP_DIR = tmp
        t0 = time.time()
        bad = scan_region(start, size)
        dt = time.time() - t0

    print()
    print("=== RESULT ===")
    print(f"Время проверки: {dt:.1f} s")

    if bad:
        print(f"Найдено проблемных участков: {len(bad)}\n")
        for off, sz, reason in bad:
            print(f"{hex(off)} [{human_size(sz)}]: {reason}")

        bad_sectors = sorted({(off // SECTOR_SIZE) * SECTOR_SIZE for off, _, _ in bad})
        print(f"\nЗатронуто секторов: {len(bad_sectors)}")
        for s in bad_sectors:
            print(f"  sector {hex(s)}")
        sys.exit(1)

    print("OK: битые участки в проверенной области не найдены.")


if __name__ == "__main__":
    if len(sys.argv) > 1:
        PORT = sys.argv[1]
    if len(sys.argv) > 2:
        BAUD = int(sys.argv[2])
    if len(sys.argv) > 3:
        TEST_OFFSET = parse_size_cli(sys.argv[3])
    if len(sys.argv) > 4:
        TEST_SIZE = parse_size_cli(sys.argv[4])

    main()