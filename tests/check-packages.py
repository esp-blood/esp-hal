#!/usr/bin/env python3
"""Test the standalone services without any devices."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests/rt")]
from build_rt import compile_inputs, hal_imports, link, run
from qemu import check

SERVICES = ("esp-alloc", "esp-rtos", "esp-println")
BUILD = ROOT / "tools/build-library.sh"
FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=undefined", "-fno-sanitize-recover=undefined")


def host(work):
    for name in SERVICES:
        package = name.replace("-", "_")
        out = work / name
        run(BUILD, "host", package, ROOT / name, out)
        run("cc", *FLAGS, "-I", out, ROOT / "tests" / name / "host.c",
            out / f"lib{package}.a", "-o", out / "host")
        run(out / "host")

    hal = work / "hal"
    run(BUILD, "host", "esp32s3_hal", ROOT / "esp-hal/esp32s3", hal)
    header = hal / "esp32s3_hal.h"
    hal_imports(ROOT / "esp-println", header)
    # The linker cannot detect signedness changes across the ABI.
    drifted = work / "wrong.h"
    drifted.write_text(header.read_text().replace("esp32s3_uart_write(int32_t",
                                                 "esp32s3_uart_write(uint32_t"))
    try:
        hal_imports(ROOT / "esp-println", drifted)
    except ValueError as error:
        if "esp32s3_uart_write" not in str(error):
            raise
    else:
        raise ValueError("bad console/HAL signature accepted")


def target(work):
    inputs = compile_inputs("services", ROOT / "tests/rt/services", work, SERVICES)
    # Root every service entry, including those not called by this probe.
    exports = []
    for package in SERVICES:
        stem = package.replace("-", "_")
        header = work / stem / f"{stem}.h"
        names = re.findall(r"^extern \w+ (\w+)\(", header.read_text(), re.M)
        if not names:
            raise ValueError(f"no exports for {stem}")
        exports.extend(names)
    elf, image = link(inputs, work, *(f"-Wl,-u,{name}" for name in exports))
    symbols = subprocess.check_output(["xtensa-esp-elf-nm", "-g", elf], text=True)
    live = {line.split()[-1] for line in symbols.splitlines() if line.strip()}
    if not set(exports) <= live or live & {"entry_roots", "services_anchor"}:
        raise ValueError("incorrect service entries")
    if "esp_alloc_region" not in live:
        raise ValueError("missing heap region")
    run(sys.executable, ROOT / "tools/verify_rt.py", elf, image)
    check(elf, image, work, b"TASK 2 WAKE 00000001 OK\r\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=("host", "esp32s3"))
    args = parser.parse_args()
    with TemporaryDirectory() as temp:
        action = host if args.profile == "host" else target
        action(Path(temp))
