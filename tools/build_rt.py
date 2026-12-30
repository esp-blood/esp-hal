#!/usr/bin/env python3
"""Build a single-stage ESP32-S3 image with a windowed Blood entry."""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
from bare import MMIO, compile_bare

ROOT = Path(__file__).resolve().parents[1]
RT = ROOT / "esp-rt/esp32s3"
CC = "xtensa-esp32s3-elf-gcc"


def run(*args):
    subprocess.run(args, check=True)


SERVICES = {
    "esp-println": ("esp_println", None),
    "esp-alloc": ("esp_alloc", MMIO),
    "esp-rtos": ("esp_rtos", MMIO),
}


def hal_imports(src, header):
    """Check the Blood service declarations against the actual native HAL header."""
    types = {"int32_t": "i32", "uint32_t": "u32"}
    exported = {}
    for ret, name, args in re.findall(
            r"^extern (u?int32_t) (esp32s3_\w+)\(([^()]*)\);$", header.read_text(), re.M):
        params = [] if args == "void" else [types[a.split()[0]] for a in args.split(", ")]
        exported[name] = (params, types[ret])
    required = set()
    pattern = r'fn \w+\(([^()]*)\) -> (\w+) = "(esp32s3_\w+)"'
    for path in src.glob("*.blood"):
        for args, ret, name in re.findall(pattern, path.read_text()):
            params = [a.split(":")[-1].strip() for a in args.split(",")] if args else []
            if exported.get(name) != (params, ret):
                raise ValueError(f"HAL signature mismatch for {name} in {path.name}")
            required.add(name)
    if not required:
        raise ValueError("expected HAL calls")
    return sorted(required)


def service_inputs(services, work):
    objects = []
    for name in dict.fromkeys(services):
        package, imports = SERVICES[name]
        src = ROOT / name
        if imports is None:
            imports = hal_imports(src, work / "hal/esp32s3_hal.h")
        module, exports = compile_bare(src, package, package + "_", imports, work / package)
        objects.append(module)
        if name == "esp-alloc":
            region = work / "region.o"
            run(CC, "-c", src / "region.S", "-o", region)
            objects.append(region)
        print(f"{name}: {len(exports)} checked Blood entries")
    return objects


def compile_inputs(package, source, work, services=()):
    if not re.fullmatch(r"[a-zA-Z_]\w*", package, re.ASCII):
        raise ValueError("invalid Blood package")
    version = subprocess.check_output(["esptool", "version"], text=True).splitlines()
    if not version or version[-1] != "5.7.0":
        raise ValueError("expected standalone esptool 5.7.0")
    run(sys.executable, ROOT / "tests/check-pac.py")
    run(ROOT / "tools/build-library.sh", "esp32s3", package, source, work / "app")
    run(ROOT / "tools/build-hal.sh", "esp32s3", work / "hal", "--native")
    run(CC, "-c", RT / "start.S", "-o", work / "start.o")
    return (work / "start.o", work / f"app/lib{package}.a",
            *service_inputs(services, work), work / "hal/libesp32s3_hal.a")


def link(inputs, work, *extra):
    start, application, *libraries = inputs
    elf, image = work / "image.elf", work / "image.bin"
    run(CC, "-nostdlib", "-static", "-Wl,--gc-sections,--fatal-warnings",
        "-T", RT / "ram.ld", start, *extra, application, *libraries, "-o", elf)
    run("xtensa-esp-elf-size", elf)
    # Espressif esptool v5.7.0. Match the disposable QEMU flash, independent of board settings.
    run("esptool", "--chip", "esp32s3", "elf2image", "--flash-mode", "dio",
        "--flash-freq", "40m", "--flash-size", "4MB", "-o", image, elf)
    return elf, image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=["esp32s3"])
    parser.add_argument("package")
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--with", dest="services", choices=SERVICES, action="append", default=[],
                        help="link a native service, repeat for more than one")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    if any(args.output.iterdir()):
        parser.error("expected an empty output directory")
    with TemporaryDirectory() as directory:
        work = Path(directory)
        inputs = compile_inputs(args.package, args.source, work, args.services)
        elf, image = link(inputs, work)
        run(sys.executable, ROOT / "tools/verify_rt.py", elf, image)
        for path in (elf, image):
            shutil.copyfile(path, args.output / path.name)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(f"build-rt: {error}")
