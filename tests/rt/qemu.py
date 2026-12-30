#!/usr/bin/env python3
"""Check S3 ROM flash boot, the Blood UART marker and CPU0's return loop."""
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

# Espressif QEMU esp-develop-9.2.2-20250817, hw/xtensa/esp32s3.c
# esp32s3_init_spi_flash selects gd25q32. With no kernel, load esp32s3_rev0_rom.bin.
FLASH_SIZE = 4 * 1024 * 1024
MARKER = b"ESP-BLOOD S3 OK\r\n"


def read_uart(uart):
    with uart.open("rb") as stream:
        log = stream.read(4097)
    if len(log) > 4096:
        sys.exit("Unexpected serial output volume")
    return log


def run(image, tmp, address=None, ready=b"entry 0x", *, stack=None):
    """Boot in an empty directory. Return UART bytes, CPU0 PC and raw monitor output."""
    commands = b"stop\ninfo registers\n"
    if address is not None:
        commands += b"xp /3wx 0x%08x\n" % address
    if stack is not None:
        base, words = stack
        # esp-rt/esp32s3/ram.ld reserves 16 KiB at the top of DRAM.
        if not (1 <= words <= 4096 and base % 4 == 0
                and 0x3fcc4000 <= base < base + words * 4 <= 0x3fcc8000):
            raise ValueError("outside CPU0 stack")
        commands += b"xp /%dwx 0x%08x\n" % (words, base)
    if not 0 < image.stat().st_size <= FLASH_SIZE:
        sys.exit("Image must fit the 4 MiB emulated flash")
    (tmp / "flash.bin").write_bytes(image.read_bytes().ljust(FLASH_SIZE, b"\xff"))
    uart = tmp / "uart.log"
    uart.touch()
    cmd = ["qemu-system-xtensa", "-machine", "esp32s3", "-no-user-config",
           "-nodefaults", "-display", "none", "-nic", "none", "-no-reboot",
           "-drive", "file=flash.bin,if=mtd,format=raw", "-serial", "file:uart.log",
           "-monitor", "stdio"]
    with subprocess.Popen(cmd, cwd=tmp, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            deadline = time.monotonic() + 8
            while vm.poll() is None and time.monotonic() < deadline:
                if ready in read_uart(uart):
                    # Let the final byte drain and the windowed call return before sampling PC.
                    time.sleep(0.2)
                    break
                time.sleep(0.02)
            monitor, _ = vm.communicate(commands + b"quit\n", timeout=3)
        finally:
            if vm.poll() is None:
                vm.kill()

    match = re.search(rb"CPU#0\s+PC=([0-9a-fA-F]+)", monitor)
    if vm.returncode or not match:
        sys.exit(f"Cannot read QEMU CPU0 PC (exit {vm.returncode}), UART={read_uart(uart)[:512]!r}")
    return read_uart(uart), int(match[1], 16), monitor


def check(elf, image, tmp, marker=MARKER):
    symbols = subprocess.check_output(
        ["xtensa-esp-elf-nm", "-g", "--defined-only", elf.resolve()], text=True, timeout=5)
    addresses = {name: int(value, 16) for value, name in
                 re.findall(r"^([0-9a-f]+) T (_start|__returned)$", symbols, re.M)}
    if len(addresses) != 2:
        sys.exit("QEMU test requires global text symbols _start and __returned")
    log, pc, _ = run(image, tmp, ready=marker)
    entry = b"entry 0x%08x\r\n" % addresses["_start"]
    if (not log.startswith(b"ESP-ROM:esp32s3-")
            or log.count(b"ESP-ROM:") != 1 or b"(SPI_FLASH_BOOT)" not in log
            or log.count(entry) != 1 or log.count(marker) != 1
            or not log.endswith(entry + marker)):
        sys.exit(f"Expected one ROM flash boot and Blood marker, CPU0 PC={pc:08x}, "
                 f"UART={log[:512]!r}")
    if pc != addresses["__returned"]:
        sys.exit(f"CPU0 PC={pc:08x}, expected __returned at 0x{addresses['__returned']:08x}")
    print(f"QEMU SPI_FLASH_BOOT -> _start 0x{addresses['_start']:08x}"
          f" -> {marker.strip().decode()} -> __returned 0x{addresses['__returned']:08x}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: python3 tests/rt/qemu.py <image.elf> <image.bin>")
    try:
        with tempfile.TemporaryDirectory() as directory:
            check(Path(sys.argv[1]), Path(sys.argv[2]), Path(directory))
    except (OSError, subprocess.SubprocessError) as error:
        sys.exit(f"QEMU test failed: {error}")
