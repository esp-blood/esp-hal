#!/usr/bin/env python3
"""Symbolize a stopped ESP32-S3 CPU0 from an esp-rt QEMU monitor capture."""
import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from verify_rt import read_elf, require


def tool(name, *args):
    return subprocess.check_output([f"xtensa-esp32s3-elf-{name}", *args],
                                   text=True, timeout=5)


def snapshot(raw):
    # Espressif QEMU esp-develop-9.2.2-20250817, target/xtensa/translate.c.
    require(raw.count(b"CPU#0") == 1 and b"CPU#1" not in raw, "expected one CPU0 snapshot")
    regs, memory = {}, {}
    for name, value in re.findall(rb"\b([A-Z][A-Z0-9_]*)=([0-9a-fA-F]{8})\b", raw):
        key = name.decode("ascii")
        require(key not in regs, f"duplicate register {key}")
        regs[key] = int(value, 16)
    for address, words in re.findall(rb"^([0-9a-f]{8,16}):((?: 0x[0-9a-f]{8})+)\r?$", raw, re.M):
        base = int(address, 16)
        for index, value in enumerate(words.split()):
            ptr = base + index * 4
            require(ptr not in memory, "duplicate memory word")
            memory[ptr] = int(value, 16)
    return regs, memory


def trace(elf, raw):
    _, chunks = read_elf(elf.read_bytes())
    table = tool("nm", "-g", "--defined-only", elf)
    sym = {name: int(word, 16) for word, _, name in (line.split() for line in table.splitlines())}
    lower, upper = sym["__stack_bottom"], sym["__stack_top"]
    code_end = sym["__vectors"] + len(chunks[sym["__vectors"]])
    regs, memory = snapshot(raw)
    require(regs["PC"] == sym["__faulted"] and regs["VECBASE"] == sym["__vectors"],
            "CPU0 not at the ELF fault handler")
    vector = memory[sym["__rt_state"]]
    pc = memory[sym["__rt_pc"]]
    # ESP-IDF v6.0.2 xtensa/esp32s3/include/xtensa/config/core-isa.h:
    # level 2..7 vectors start at 0x180. EPSn holds the interrupted PS.
    # PS.WOE and PS.EXCM are defined in xtensa/include/xtensa/corebits.h.
    require(vector in range(0x180, 0x300, 0x40), "unsupported exception vector")
    level = 2 + (vector - 0x180) // 0x40
    require(regs[f"EPC{level}"] == pc, "inconsistent fault PC")
    require(regs[f"EPS{level}"] & 0x40010 == 0x40000, "nested exception or inactive windows")
    require(regs["EXCSAVE1"] == regs["A00"], "return register not preserved")

    # S3 has 64 physical registers in 16 groups. Each CALLn rotates by
    # n/4 groups at ENTRY. Do not read stale stack slots for live windows.
    base, live = regs["WINDOWBASE"], regs["WINDOWSTART"]
    require(0 <= base < 16 and live < 1 << 16 and live & (1 << base), "invalid register window")
    sp = regs["A01"]
    require(regs[f"AR{base * 4:02d}"] == regs["A00"] and regs[f"AR{base * 4 + 1:02d}"] == sp,
            "register window mismatch")
    frames = []
    previous = lower - 1
    calls = {}
    while len(frames) < 64:
        require(sym["__vectors_end"] <= pc < code_end, "PC outside executable code")
        if live:
            require(live & (1 << base), "broken window chain")
            ra = regs[f"AR{base * 4:02d}"]
            sp = regs[f"AR{base * 4 + 1:02d}"]
            where = "live"
            live ^= 1 << base
        else:
            # esp-rt/esp32s3/start.S saves caller a0 and a1 under child sp.
            require(sp - 16 >= lower and sp - 16 in memory and sp - 12 in memory,
                    "missing stack save area")
            ra, sp = memory[sp - 16], memory[sp - 12]
            where = "spill"
        require(previous < sp < upper and sp % 16 == 0, "invalid stack pointer")
        frames.append((pc, sp, where))
        if not ra:
            # The startup root has a synthetic 48-byte frame and a0=0.
            require(not live and sp == upper - 48 and sym["_start"] <= pc < sym["__returned"],
                    "unexpected end of call chain")
            return frames
        previous = sp
        # esp-rs/esp-hal 2332dba esp-backtrace/src/xtensa.rs and ESP-IDF
        # xtensa/include/esp_cpu_utils.h. Recover the calling instruction.
        step = ra >> 30
        require(step, "call0 frame unsupported")
        base = (base - step) % 16
        pc = ((ra & 0x3fffffff) | 0x40000000) - 3
        require(sym["__vectors_end"] <= pc <= code_end - 3, "call PC outside code")
        if pc not in calls:
            asm = tool("objdump", "-d", f"--start-address={pc}", f"--stop-address={pc+3}", elf)
            call = re.search(rf"^\s*{pc:x}:\s+\w+\s+callx?(4|8|12)\b", asm, re.M)
            require(call, f"no windowed call at {pc:#x}")
            calls[pc] = int(call[1])
        require(calls[pc] == step * 4, "window increment differs from call")
    raise ValueError("trace exceeds 64 frames")


def decode(elf, raw):
    frames = trace(elf, raw)
    lines = tool("addr2line", "-f", "-e", elf, *(hex(pc) for pc, _, _ in frames)).splitlines()
    require(len(lines) == len(frames) * 2, "incomplete symbolization")
    for index, (pc, sp, where) in enumerate(frames):
        name, location = lines[2 * index:2 * index + 2]
        print(f"#{index} {pc:08x} {sp:08x} {where} {name} at {Path(location).name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("monitor", type=Path)
    args = parser.parse_args()
    try:
        with args.monitor.open("rb") as stream:
            data = stream.read(1048577)
        require(len(data) <= 1048576, "monitor capture exceeds 1 MiB")
        decode(args.elf.resolve(), data)
    except KeyError as exc:
        sys.exit(f"backtrace: missing register, symbol or address {exc}")
    except (ValueError, OSError, struct.error, subprocess.SubprocessError) as exc:
        sys.exit(f"backtrace: {exc}")
