#!/usr/bin/env python3
"""Verify three terminal startup failures using the ESP32-S3 ROM in QEMU."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

from qemu import run

RT = Path(__file__).resolve().parents[2] / "esp-rt/esp32s3"


def probe(tmp, label, instruction, expected):
    tmp.mkdir()
    elf = tmp / "test.elf"
    image = tmp / "test.bin"
    fixture = tmp / "fixture.S"
    fixture.write_text(f"""
.text
.balign 4
.global blood_main, probe_site
blood_main:
    entry a1, 32
probe_site:
    {instruction}
    retw.n
.section .note.GNU-stack,"",@progbits
""")
    subprocess.run(["xtensa-esp32s3-elf-gcc", "-nostdlib", "-static",
                    "-Wl,--gc-sections", "-T", RT / "ram.ld", RT / "start.S",
                    fixture, "-o", elf], check=True)
    table = subprocess.check_output(["xtensa-esp-elf-nm", "-g", "--defined-only", elf],
                                    text=True)
    addr = {name: int(value, 16) for value, _, name in
            (line.split() for line in table.splitlines())}
    if label == "__bad_ram":
        # Change the startup cookie before packing so the ROM sees a valid image.
        data = tmp / "cookie"
        subprocess.run(["xtensa-esp-elf-objcopy", "--dump-section", f".data={data}", elf],
                       check=True)
        data.write_bytes(bytes(4) + data.read_bytes()[4:])
        subprocess.run(["xtensa-esp-elf-objcopy", "--update-section", f".data={data}", elf],
                       check=True)
    subprocess.run(["esptool", "--chip", "esp32s3", "elf2image", "--flash-size", "4MB",
                    "--flash-mode", "dio", "--flash-freq", "40m", "-o", image, elf],
                   check=True)

    base = addr["__rt_state"]
    log, pc, monitor = run(image, tmp, base)
    if pc != addr[label] or log.count(b"entry 0x%08x" % addr["_start"]) != 1:
        sys.exit(f"Expected {label}, got PC={pc:#x}, UART={log[:512]!r}")
    found = re.search(rb"^0*%x:((?:\s+0x[0-9a-fA-F]+){3})" % base, monitor, re.M)
    if not found:
        sys.exit("Missing startup status in QEMU monitor")
    words = {base + 4 * i: int(x, 16) for i, x in enumerate(found[1].split())}
    for name, value in expected.items():
        want = addr[value] if isinstance(value, str) else value
        if addr[name] not in words:
            sys.exit(f"Status word {name} outside probe")
        got = words[addr[name]]
        if want != got:
            sys.exit(f"{label} expected {name}={want:#x}, got {got:#x}")
    print(f"QEMU {label} parked with state {words[base]:#x}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        probe(root / "error", "__failed", "movi a2, -13",
              {"__rt_state": 3, "__rt_result": 0xfffffff3})
        # ESP-IDF v6.0.2, xtensa/esp32s3/include/xtensa/config/core-isa.h
        # XCHAL_DEBUG_VECOFS is level 6 at offset 0x280.
        probe(root / "trap", "__faulted", "break 1, 15",
              {"__rt_state": 0x280, "__rt_pc": "probe_site"})
        probe(root / "data", "__bad_ram", "movi a2, 0", {"__rt_state": 4})
