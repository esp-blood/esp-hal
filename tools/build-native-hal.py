#!/usr/bin/env python3
"""Build only the ESP32-S3 HAL's scalar, allocation-free entry points."""
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
from bare import GCC, MMIO, compile_bare, inspect, require, run

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "esp-hal/esp32s3"
PACKAGE = "esp32s3_hal"


def build(tmp, out):
    name = f"lib{PACKAGE}.a"
    h = f"{PACKAGE}.h"
    artifact, exports = compile_bare(SOURCE, PACKAGE, "esp32s3_", MMIO, tmp)
    roots = [f"-Wl,-u,{n}" for n in exports]
    run(GCC, "-c", SOURCE / "mmio.S", "-o", tmp / "mmio.o")
    run("xtensa-esp-elf-ar", "rcs", tmp / name, artifact, tmp / "mmio.o")
    run(GCC, "-nostdlib", "-r", *roots, tmp / name, "-o", tmp / "check.o")
    symbols = inspect("xtensa-esp-elf-nm", "-g", tmp / "check.o")
    actual = set(re.findall(r"^\w+ T (\w+)$", symbols, re.M))
    require(actual == set(exports) | {"esp_blood_load32", "esp_blood_store32"},
            "missing or unexpected HAL code symbols")
    imports = inspect("xtensa-esp-elf-nm", "-u", tmp / "check.o").strip()
    require(not imports, f"runtime import\n{imports}")
    sections = inspect("xtensa-esp-elf-readelf", "-SW", tmp / "check.o")
    require(not re.search(r"\s[A-Z]*T[A-Z]*\s+\d+\s+\d+\s+\d+\s*$", sections, re.M), "TLS dependency")
    # A relocatable object alone cannot demonstrate a closed link.
    run(GCC, "-nostdlib", f"-Wl,-e,{exports[0]}", *roots, tmp / name, "-o", tmp / "check.elf")
    require(not inspect("xtensa-esp-elf-nm", "-u", tmp / "check.elf").strip(), "unresolved ELF symbol")
    segments = inspect("xtensa-esp-elf-readelf", "-lW", tmp / "check.elf")
    require(not re.search(r"^\s*TLS\s", segments, re.M), "unexpected TLS segment")
    for filename in (name, h):
        (out / filename).write_bytes((tmp / filename).read_bytes())
    print(f"Native HAL: {len(exports)} entries, no TLS or runtime imports")


if __name__ == "__main__":
    require(len(sys.argv) == 2, "expected an empty output directory")
    output = Path(sys.argv[1]).resolve()
    output.mkdir(parents=True, exist_ok=True)
    require(not any(output.iterdir()), "expected an empty output directory")
    try:
        with TemporaryDirectory() as temp:
            build(Path(temp), output)
    except (OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"native HAL: {error}")
