#!/usr/bin/env python3
"""Check the standalone S3 image against its ELF without using esptool."""
import argparse
import hashlib
import struct
from pathlib import Path
from typing import NamedTuple

# ESP-IDF v6.0.2 components/soc/esp32s3/include/soc/soc.h, SOC_DIRAM_*,
# and components/bootloader/subproject/main/ld/esp32s3/bootloader.memory.ld.in.
# Reserve download buffers, ROM stacks, data and cache. The two buses alias.
DRAM = 0x3FC88000
LIMIT = 0x3FCD7E00
ALIAS = 0x6F0000


class ImageProfile(NamedTuple):
    """DIO header constraints and an optional exact esp-rt memory layout."""
    size_freq: int
    minimum_revision: int
    maximum_revision: int
    max_bytes: int | None = None
    require_rt_layout: bool = False


# Espressif QEMU S3 fixture with 4 MiB flash at 40 MHz.
QEMU = ImageProfile(0x20, 0, 65535)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def physical(address, size):
    base = address - ALIAS if address >= DRAM + ALIAS else address
    require(DRAM <= base < base + size <= LIMIT, f"outside usable SRAM at {address:#x}")
    return base, base + size


def records(fmt, data, offset, size):
    require(offset + size <= len(data), "truncated ELF table")
    return struct.iter_unpack(fmt, data[offset:offset + size])


def read_symbols(elf, sections):
    symbols = {}
    for _, kind, _, _, off, size, link, _, _, width in sections:
        if kind != 2:  # SHT_SYMTAB
            continue
        require(width == 16 and link < len(sections), "bad symbol table")
        _, table_type, _, _, start, length, *_ = sections[link]
        require(table_type == 3 and start + length <= len(elf), "bad string table")
        names = elf[start:start + length]
        for index, value, _, _, _, section in records("<IIIBBH", elf, off, size):
            if not index:
                continue
            name = names[index:names.index(b"\0", index)]
            require(section != 0, f"unresolved symbol {name!r}")
            if name in (b"_start", b"__stack_bottom", b"__stack_top", b"__bss_start", b"__bss_end"):
                require(name not in symbols, f"duplicate symbol {name!r}")
                symbols[name] = value
    require(len(symbols) == 5, "missing startup or memory boundary symbols")
    return symbols


def read_elf(elf, *, require_rt_layout=False):
    # ELF32 little-endian ET_EXEC, EM_XTENSA. See System V ABI, chapters 4 and 5.
    hdr = struct.unpack_from("<16sHHIIIII6H", elf)
    ident, etype, machine, version, entry, ph, sh, _, eh, pw, pn, sw, sn, _ = hdr
    require(ident[:7] == b"\x7fELF\1\1\1" and (etype, machine, version) == (2, 94, 1),
            "expected a little-endian Xtensa executable")
    require((eh, pw, sw) == (52, 32, 40), "bad ELF header widths")
    loads = []
    for kind, off, va, pa, size, mem, flags, _ in records("<8I", elf, ph, pn * pw):
        require(kind not in (2, 3, 7), "dynamic loading and TLS are unsupported")
        if kind == 1 and mem:  # PT_LOAD
            require(va == pa and size <= mem and off + size <= len(elf), "bad PT_LOAD")
            physical(va, mem)
            loads.append((va, va + size, off, flags))

    sections = list(records("<10I", elf, sh, sn * sw))
    symbols = read_symbols(elf, sections)
    require(entry == symbols[b"_start"], "ELF entry differs from _start")
    lo, hi = symbols[b"__stack_bottom"], symbols[b"__stack_top"]
    bss, end = symbols[b"__bss_start"], symbols[b"__bss_end"]
    require(DRAM <= lo < hi <= LIMIT and (lo | hi) % 16 == 0, "invalid stack")
    require(DRAM <= bss <= end <= LIMIT and (bss | end) % 4 == 0, "invalid BSS")
    spans = [(lo, hi)]
    if bss != end:
        spans.append((bss, end))
    chunks = {}
    entry_loaded = False
    for _, kind, flags, addr, off, size, *_ in sections:
        require(not flags & 0x400, "TLS section present")
        if not flags & 2 or not size:  # SHF_ALLOC
            continue
        if kind == 8:  # SHT_NOBITS
            require(bss <= addr < addr + size <= end or lo <= addr < addr + size <= hi,
                    "unaccounted zero-fill memory")
            continue
        require(kind == 1 and addr % 4 == 0, "unsupported loadable section")
        require(any(start <= addr < addr + size <= stop and off == pos + addr - start
                    and (not flags & 4 or mode & 1) for start, stop, pos, mode in loads),
                "section outside PT_LOAD")
        if flags & 4:  # SHF_EXECINSTR
            require(addr >= DRAM + ALIAS, "code outside IRAM")
            entry_loaded |= addr <= entry < addr + size
        # esptool v5.7.0 bin_image.py pads each ELFSection to a word and may
        # merge adjacent sections. Only these exact zero tails may be added.
        data = elf[off:off + size] + bytes(-size % 4)
        spans.append(physical(addr, len(data)))
        chunks[addr] = data

    require(entry_loaded, "entry outside executable code")
    spans.sort()
    for left, right in zip(spans, spans[1:]):
        require(left[1] <= right[0], "overlap in physical SRAM")
    if require_rt_layout:
        # Exact on-chip layout from esp-rt/esp32s3/{ram.ld,start.S}.
        iram, dram = 0x40378000, 0x3FCA8000
        require(set(chunks) == {iram, dram} and entry >= iram + 0x400,
                "expected esp-rt vector, code and data layout")
        segments = sorted((start, stop - start, mode) for start, stop, _, mode in loads)
        require(pn == 2 and segments == [(dram, len(chunks[dram]), 6),
                                         (iram, len(chunks[iram]), 5)],
                "expected esp-rt read-write data and read-execute code")
        require((lo, hi) == (0x3FCC4000, 0x3FCC8000) and dram <= bss < end <= lo,
                "expected esp-rt stack and BSS")
        require(chunks[dram][:4] == struct.pack("<I", 0x424C4F44),
                "missing esp-rt data marker")
    return entry, chunks


def verify(elf, image, *, profile=QEMU):
    entry, chunks = read_elf(elf, require_rt_layout=profile.require_rt_layout)
    # ESP-IDF v6.0.2 components/bootloader_support/include/esp_app_format.h.
    # https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/firmware-image-format.html
    magic, count, mode, flash, start = struct.unpack_from("<4BI", image)
    require(magic == 0xE9 and 1 <= count <= 16, "invalid ESP header")
    if profile.max_bytes is not None:
        require(len(image) <= profile.max_bytes, "image exceeds profile size limit")
    if profile.require_rt_layout:
        require(count == 2, "expected two esp-rt RAM segments")
    require((mode, flash) == (2, profile.size_freq), "unexpected flash profile")
    minimum, maximum = profile.minimum_revision, profile.maximum_revision
    require(start == entry, "image entry differs from ELF")
    require(image[8:24] == struct.pack("<IHBHHIB", 0xEE, 9, 0, minimum, maximum, 0, 1),
            "expected S3 header, default SPI pins, revision bounds and digest")
    cursor = 24
    checksum = 0xEF
    for _ in range(count):
        addr, size = struct.unpack_from("<II", image, cursor)
        cursor += 8
        stop = cursor + size
        physical(addr, size)
        require(size % 4 == 0 and stop <= len(image), "bad ROM segment length")
        while cursor < stop:
            section = chunks.pop(addr, None)
            require(section and cursor + len(section) <= stop, f"unexpected segment at {addr:#x}")
            require(image[cursor:cursor + len(section)] == section, f"ELF mismatch at {addr:#x}")
            for byte in section:
                checksum ^= byte
            cursor += len(section)
            addr += len(section)
    require(not chunks, "missing loadable sections")
    tail = cursor | 15
    require(len(image) == tail + 33 and not any(image[cursor:tail]), "bad image padding or size")
    require(image[tail] == checksum, "invalid image checksum")
    require(hashlib.sha256(image[:-32]).digest() == image[-32:], "invalid image digest")
    return entry, count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    try:
        elf, image = args.elf.read_bytes(), args.image.read_bytes()
        entry, count = verify(elf, image)
        print(f"S3 ROM image matches ELF, entry {entry:#x}, {count} RAM segments, {len(image)} bytes")
    except (OSError, ValueError, struct.error) as error:
        raise SystemExit(f"ROM verification failed: {error}") from error


if __name__ == "__main__":
    main()
