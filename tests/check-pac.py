#!/usr/bin/env python3
"""Check the local ESP32-S3 snapshot or refresh it from a reviewed esp-pacs commit."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
HAL = ROOT / "esp-hal/esp32s3"
PAC = HAL / "pac.blood"
LOCK = HAL / "pac.lock"


def snapshot(checkout, revision):
    """Run the generator from Git objects. Uncommitted files never enter the build."""
    git = ["git", "--no-replace-objects", "-C", checkout, "cat-file"]
    env = dict(os.environ, GIT_NO_LAZY_FETCH="1", GIT_ALLOW_PROTOCOL="")
    if subprocess.check_output([*git, "-t", revision], env=env) != b"commit\n":
        raise ValueError("expected an esp-pacs commit")
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        for name in ("generate.py", "esp32s3.regs", "headers.sha256"):
            data = subprocess.check_output([*git, "blob", f"{revision}:esp-pac/{name}"], env=env)
            (root / name).write_bytes(data)
        output = root / "pac.blood"
        subprocess.run([sys.executable, "-I", root / "generate.py", output], cwd=root, check=True)
        return output.read_bytes()


def blood(data):
    declarations = re.findall(r"^priv const (PAC_\w+): u32 = (0x[0-9a-f]{8}u32)$",
                              data.decode("ascii"), re.MULTILINE)
    if not declarations or len(declarations) != data.count(b"priv const "):
        raise ValueError("expected PAC declarations")
    with TemporaryDirectory() as tmp:
        source = Path(tmp) / "source"
        source.mkdir()
        for path in HAL.glob("*.blood"):
            shutil.copyfile(path, source / path.name)
        lines = ["namespace esp32s3_hal", 'test "read every register constant" {']
        lines.extend(f"    assert {key} == {value}" for key, value in declarations)
        (source / "pac_tests.blood").write_text("\n".join(lines) + "\n}\n")
        subprocess.run([ROOT / "tools/build-library.sh", "host", "esp32s3_hal",
                        source, Path(tmp) / "out"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, help="trusted local esp-pacs Git checkout")
    parser.add_argument("--update", metavar="COMMIT", help="replace snapshot and lock at this full commit")
    parser.add_argument("--blood", action="store_true", help="reference all constants on the host")
    args = parser.parse_args()
    if args.update is not None:
        if not args.source or not re.fullmatch(r"[0-9a-f]{40}", args.update):
            parser.error("--update needs --source and a full lowercase commit ID")
        revision = args.update
        data = snapshot(args.source, revision)
        digest = hashlib.sha256(data).hexdigest()
        PAC.write_bytes(data)
        LOCK.write_text(f"esp-pacs {revision}\npac.blood {digest}\n", encoding="ascii")
    else:
        match = re.fullmatch(rb"esp-pacs ([0-9a-f]{40})\npac\.blood ([0-9a-f]{64})\n", LOCK.read_bytes())
        if not match:
            parser.error("invalid ESP32-S3 pac.lock")
        revision, digest = (part.decode("ascii") for part in match.groups())
        data = PAC.read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            parser.error("ESP32-S3 pac.blood differs from pac.lock")
        if args.source and snapshot(args.source, revision) != data:
            parser.error("ESP32-S3 pac.blood differs from the pinned generator output")
    if args.blood:
        blood(data)
    print(f"ESP32-S3 PAC snapshot {digest} at esp-pacs {revision}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(f"PAC: {error}")
