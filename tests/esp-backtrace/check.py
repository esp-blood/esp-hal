#!/usr/bin/env python3
"""Exercise both register-resident and spilled frames with real S3 ROM boots."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
RT = ROOT / "esp-rt/esp32s3"
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tests/rt"))
from qemu import run


def capture(work, depth):
    elf, image = work / "nested.elf", work / "nested.bin"
    if depth is None:
        subprocess.run([ROOT / "tools/build-library.sh", "esp32s3", "crash",
                        HERE / "crash", work / "app"], check=True)
        args = [work / "app/libcrash.a"]
    else:
        args = [f"-DDEPTH={depth}", HERE / "nested.S"]
    subprocess.run(["xtensa-esp32s3-elf-gcc", "-g", "-nostdlib", "-static",
                    "-Wl,--gc-sections", "-T", RT / "ram.ld", RT / "start.S",
                    *args, "-o", elf], check=True)
    table = subprocess.check_output(["xtensa-esp-elf-nm", "-g", "--defined-only", elf], text=True)
    addr = {name: int(value, 16) for value, _, name in (line.split() for line in table.splitlines())}
    subprocess.run(["esptool", "--chip", "esp32s3", "elf2image", "--flash-size", "4MB",
                    "--flash-mode", "dio", "--flash-freq", "40m", "-o", image, elf], check=True)
    stack = (addr["__stack_top"] - 2048, 512) if depth else None
    log, pc, monitor = run(image, work, addr["__rt_state"], stack=stack)
    if pc != addr["__faulted"] or log.count(b"entry 0x%08x" % addr["_start"]) != 1:
        sys.exit("QEMU did not boot to the expected breakpoint")
    return elf, monitor


def check(work, depth):
    elf, monitor = capture(work, depth)
    file = work / "monitor.txt"

    def decode(raw, failure=None):
        file.write_bytes(raw)
        cmd = [sys.executable, ROOT / "esp-backtrace/decode.py", elf, file]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
        if failure is None and result.returncode == 0:
            return result.stdout
        if (failure and result.returncode != 0 and failure in result.stderr
                and not result.stdout and "Traceback" not in result.stderr):
            return
        sys.exit(f"unexpected decoder result for {failure}: {result.stdout} {result.stderr}")

    trace = decode(monitor)
    names = re.findall(r"^#\d+ \w+ \w+ \w+ (\w+) ", trace, re.M)
    expected = ["blood_main", "_start"]
    if depth is not None:
        expected = ["leaf"] + ["recurse"] * (depth + 1) + expected
        if "nested.S:" not in trace:
            sys.exit("missing assembly source lines")
    if names != expected or (" spill " in trace) != bool(depth):
        sys.exit(f"unexpected trace {trace}")
    if depth:
        lines = re.sub(rb"^0*3fcc[0-9a-f]{4}:.*$", b"", monitor, flags=re.M)
        decode(lines, "missing stack")
    else:
        print(trace.rstrip())
    decode(monitor + monitor, "CPU0")
    decode(re.sub(rb"\bPC=\w+", b"PC=00000000", monitor), "fault handler")
    decode(re.sub(rb"\bEPS6=\w+", b"EPS6=00040010", monitor), "exception")
    # Corrupt the visible SP and its corresponding physical alias together.
    group = int(re.search(rb"WINDOWBASE=(\w+)", monitor)[1], 16)
    bad_sp = re.sub(rb"\b(A01|AR%02d)=\w+" % (group * 4 + 1), rb"\1=00000011", monitor)
    decode(bad_sp, "stack")
    # A second corruption keeps the address in range but points below itself.
    if depth:
        sp = re.findall(rb"^#\d+ \w+ (\w+) ", trace.encode(), re.M)
        root_spill = monitor.replace(b" 0x00000000 0x" + sp[-1], b" 0x00000000 0x" + sp[-2])
        decode(root_spill, "stack")
    decode(re.sub(rb"\bWINDOWSTART=\w+", b"WINDOWSTART=00000000", monitor), "window")
    decode(re.sub(rb"\bEPC6=\w+", b"EPC6=11111111", monitor), "fault PC")
    decode(re.sub(rb"\bA00=\w+", b"A00=deadbeef", monitor), "register")
    print(f"ESP32-S3 backtrace passed {len(names)} frames and corrupt capture checks")


if __name__ == "__main__":
    for n in (0, 20, None):
        with tempfile.TemporaryDirectory() as tmp:
            check(Path(tmp), n)
