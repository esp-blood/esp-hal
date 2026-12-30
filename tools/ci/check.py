#!/usr/bin/env python3
"""Run the same offline checks as the pull request job."""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
for folder in ("tools", "tests"):
    for path in sorted((ROOT / folder).rglob("*.py")):
        compile(path.read_bytes(), str(path), "exec")
    for path in sorted((ROOT / folder).rglob("*.sh")):
        subprocess.run(["bash", "-n", path], check=True)

# Match the FFI allowlist with literal imports and exports in each package.
for manifest in sorted(ROOT.glob("esp-*/**/package.blood")):
    symbols = re.search(r"symbols:\s*\[([^\]]*)\]", manifest.read_text())
    declared = re.findall(r'"(\w+)"', symbols.group(1)) if symbols else []
    actual = set()
    for source in manifest.parent.glob("*.blood"):
        pattern = r'(?:@export\(|\bfn [^\n]*=\s*)"(\w+)"'
        actual.update(re.findall(pattern, source.read_text()))
    if sorted(declared) != sorted(actual):
        sys.exit(f"{manifest}: duplicate or inconsistent FFI entries: {set(declared) ^ actual}")
    print(f"{manifest.relative_to(ROOT)}: {len(actual)} FFI entries")

subprocess.run([sys.executable, ROOT / "tests/check-pac.py"], check=True)
