#!/usr/bin/env python3
"""Exercise ESP32-S3 ROM boot, deep calls and failures without a board."""
import hashlib
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from build_rt import CC, compile_inputs, link, run
from verify_rt import verify

TEST = ROOT / "tests/rt"


def self_test(elf, image):
    def reject(program, binary, label):
        try:
            verify(program, binary)
        except (ValueError, struct.error):
            return
        raise ValueError(f"accepted incorrect {label}")

    # Exercise the header, section and checksum tests with fresh digests.
    for offset, label in ((0, "magic"), (1, "count"), (2, "mode"), (4, "entry"),
                          (12, "chip"), (23, "digest flag"), (24, "load address"),
                          (28, "length"), (32, "payload"), (-33, "checksum")):
        bad = bytearray(image)
        bad[offset] ^= 1
        if offset == 32:
            # The altered payload must fail even with a valid checksum.
            bad[-33] ^= 1
        bad[-32:] = hashlib.sha256(bad[:-32]).digest()
        reject(elf, bad, label)
    reject(elf, image[:-1] + bytes([image[-1] ^ 1]), "digest")
    reject(elf, image[:-1], "truncation")
    reject(elf, image + b"\0", "trailing byte")
    reject(elf[:24], image, "ELF length")
    for offset, label in ((18, "ELF machine"), (24, "ELF entry")):
        bad = bytearray(elf)
        bad[offset] ^= 1
        reject(bytes(bad), image, label)
    ph = struct.unpack_from("<I", elf, 28)[0]
    bad = bytearray(elf)
    struct.pack_into("<I", bad, ph, 7)  # PT_TLS
    reject(bytes(bad), image, "ELF TLS program header")
    print("ROM image and ELF rejection checks passed")


def test(work):
    run(ROOT / "tests/check-rt-layout.sh")
    inputs = compile_inputs("hello", TEST / "hello", work)
    for wrapped in (False, True):
        options = []
        if wrapped:
            run(CC, "-c", TEST / "windows.S", "-o", work / "windows.o")
            options = ["-Wl,--wrap=blood_main", work / "windows.o"]
        output = work / ("windows" if wrapped else "hello")
        output.mkdir()
        elf, image = link(inputs, output, *options)
        nm = subprocess.check_output(["xtensa-esp-elf-nm", elf], text=True)
        names = {line.split()[-1] for line in nm.splitlines() if line.strip()}
        for name in ("blood_main", "esp32s3_uart_write", "esp32s3_uart_flush",
                     "esp_blood_load32", "esp_blood_store32"):
            if name not in names:
                sys.exit(f"missing {name}")
        if ("__wrap_blood_main" in names) != wrapped or names & {"hello_anchor", "entry_roots"}:
            sys.exit("incorrect test entry or retained compiler anchor")
        run(sys.executable, ROOT / "tools/verify_rt.py", elf, image)
        self_test(elf.read_bytes(), image.read_bytes())
        run(sys.executable, TEST / "qemu.py", elf, image)
    run(sys.executable, "-B", TEST / "faults.py")


if __name__ == "__main__":
    try:
        with TemporaryDirectory() as temp:
            test(Path(temp))
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as error:
        sys.exit(f"check-rt: {error}")
