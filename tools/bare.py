"""Lower the generated 32-bit Blood ABI to checked, allocation-free entries."""
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GCC = "xtensa-esp32s3-elf-gcc"
MMIO = ("esp_blood_load32", "esp_blood_store32")


def require(ok, message):
    if not ok:
        sys.exit(f"native ABI: {message}")


def stage(source, src, header, dest, package, prefix, imports):
    # mutatrum/blood 8521d2d, compiler/llvm/signal_safe_tests.blood and
    # compiler/drive/build/targets.blood. Bare callbacks keep checked faults
    # as llvm.trap. Hidden entries must be rooted via typed @c_symbol imports.
    types = {"int32_t": "i32", "uint32_t": "u32"}
    roots, refs, prototypes = [], [], {}
    for line in header.read_text().splitlines():
        if not line.startswith("extern ") or f" {prefix}" not in line:
            continue
        decl = re.fullmatch(r"extern (u?int32_t) (\w+)\(([^()]*)\);", line)
        require(decl, f"unsupported declaration {line}")
        ret, name, params = decl.groups()
        args = []
        for param in [] if params == "void" else params.split(", "):
            arg = re.fullmatch(r"(u?int32_t) \w+", param)
            require(arg, f"unsupported parameter {param}")
            args.append(types[arg[1]])
        signature = f"fn({', '.join(args)}) -> {types[ret]}"
        roots.append(f'    @c_symbol("{name}") fn {name}() -> std.ffi.CFn<{signature}>')
        refs.append(f"EntryRoots.{name}().raw()")
        require(name not in prototypes, f"duplicate declaration {name}")
        prototypes[name] = line
    require(prototypes, "no matching entries")
    dest.write_text('#pragma once\n#include <stdint.h>\n#ifdef __cplusplus\nextern "C" {\n#endif\n'
                    + "\n".join(prototypes.values()) + "\n#ifdef __cplusplus\n}\n#endif\n")
    src.mkdir()
    seen = []
    for path in source.glob("*.blood"):
        body = path.read_text()
        if path.name == "package.blood":
            symbols = re.findall(r'"(\w+)"', body)
            expected = [package, *prototypes, *imports]
            require(sorted(symbols) == sorted(expected), "manifest and ABI differ")
            body = body.replace("symbols: [", 'symbols: ["entry_roots",', 1)
        else:
            seen.extend(re.findall(r'@export\("(\w+)"\)', body))
            body = re.sub(r'@export\("(\w+)"\)', r'@c_fn("\1", signal_safe: true)', body)
            require("@export" not in body, f"unsupported export in {path.name}")
        (src / path.name).write_text(body)
    require(sorted(seen) == sorted(prototypes), "exports differ from generated ABI")
    require(not (src / "roots.blood").exists(), "reserved roots.blood in input")
    (src / "roots.blood").write_text(
        f"namespace {package}\nextern service EntryRoots {{\n" + "\n".join(roots)
        + '\n}\n@export("entry_roots") pub fn roots() -> u64 needs { EntryRoots } {\n    '
        + " | ".join(refs) + "\n}\n")
    return list(prototypes)


def run(*cmd):
    subprocess.run(cmd, check=True)


def inspect(*cmd):
    return subprocess.check_output(cmd, text=True)


def compile_bare(source, package, prefix, imports, work, *, localize_constants=False):
    # Both compiler passes see the same source snapshot and use fresh state.
    builder = ROOT / "tools/build-library.sh"
    original = work / "source"
    original.mkdir(parents=True)
    for path in source.glob("*.blood"):
        shutil.copyfile(path, original / path.name)
    header = f"{package}.h"
    run(builder, "esp32s3", package, original, work / "regular")
    exports = stage(original, work / "src", work / "regular" / header, work / header,
                    package, prefix, imports)
    run(builder, "esp32s3", package, work / "src", work / "bare")
    roots = [f"-Wl,-u,{name}" for name in exports]
    artifact = work / f"{package}.o"
    run(GCC, "-nostdlib", "-r", "-Wl,--gc-sections", *roots,
        work / "bare" / f"lib{package}.a", "-o", work / "live.o")
    # With large packages LLVM keeps some non-inlined functions global.
    # Restrict localization to generated private names within this package.
    # Runtime symbols (including __blood_*), TLS and imports must stay visible.
    live = work / "live.o"
    local = [f"--localize-symbol=blood${package}_{package}.*"]
    if localize_constants:
        # Localize only read-only data with a compiler-generated constant name.
        symbols = inspect("xtensa-esp-elf-nm", "-g", "--defined-only", live)
        for name in re.findall(r"^[0-9a-f]+ R (qconst_val_[0-9a-f]{32})$", symbols, re.M):
            local.append(f"--localize-symbol={name}")
    run("xtensa-esp-elf-objcopy", "--strip-unneeded", "--wildcard", *local, live, artifact)
    unmapped = inspect("xtensa-esp-elf-nm", "-u", artifact).splitlines()
    actual = {row.split()[-1] for row in unmapped}
    require(actual == set(imports), f"{package} import mismatch {sorted(actual ^ set(imports))}")
    symbols = inspect("xtensa-esp-elf-nm", "-g", "--defined-only", artifact)
    defined = {row.split()[-1] for row in symbols.splitlines() if row.strip()}
    require(defined == set(exports), f"{package} export mismatch {sorted(defined ^ set(exports))}")
    sections = inspect("xtensa-esp-elf-readelf", "-SW", artifact)
    require(not re.search(r"\s[A-Z]*T[A-Z]*\s+\d+\s+\d+\s+\d+\s*$", sections, re.M),
            f"TLS in {package}")
    return artifact, exports
