#!/bin/bash
# Install the standalone toolchain into a fresh, explicitly selected cache.
set -euo pipefail
umask 077
root=$(cd "$(dirname "$0")/../.." && pwd)
cache=${ESP_BLOOD_CACHE:?set ESP_BLOOD_CACHE to a new absolute directory}
[[ $(uname -sm) == "Darwin arm64" && $cache == /* ]]
python_bin=$(python3.12 -c 'import os, sys; print(os.path.realpath(sys.executable))')
mkdir "$cache"
if git -C "$cache" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    rmdir "$cache"
    echo "Blood requires an ESP_BLOOD_CACHE outside any Git checkout" >&2
    exit 1
fi
cd "$cache"
mkdir blood-host standalone

fetch() {
    curl -qfsSL --proto '=https' --retry 3 "$1" -o "$2"
    printf '%s  %s\n' "$3" "$2" | shasum -a 256 --check -
}

# docs/build.md and docs/standalone.md give the manual procedure.
fetch https://github.com/anomalyco/blood/releases/download/v0.0.27/blood-0.0.27-macos-arm64.tar.gz \
    host.tar.gz cc95dee3f8a31e936fe7514a99278d6b0498cbb72079a117b37cb08515e1ce2a
tar -xf host.tar.gz -C blood-host
fetch https://github.com/espressif/llvm-project/releases/download/esp-20.1.1_20250829/clang-esp-20.1.1_20250829-aarch64-apple-darwin.tar.xz \
    clang.tar.xz 85ff833a326593df376010a2aa18d6aa444f239c1dfed604e13502d00c19db30
tar -xf clang.tar.xz
fetch https://github.com/espressif/crosstool-NG/releases/download/esp-15.2.0_20251204/xtensa-esp-elf-15.2.0_20251204-aarch64-apple-darwin.tar.xz \
    gcc.tar.xz 68d3fb1e75c6bb1b88c6a2c74977abd51efd09b560a99149bafdcf403cb21941
tar -xf gcc.tar.xz -C standalone
fetch https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20250817/qemu-xtensa-softmmu-esp_develop_9.2.2_20250817-aarch64-apple-darwin.tar.xz \
    qemu.tar.xz aa92e337461d482f5d9f31cd8efc0bd67b3de8fcfcfb567289cb43a59c184651
tar -xf qemu.tar.xz -C standalone
standalone/qemu/bin/qemu-system-xtensa -machine help | grep esp32s3

# esptool 5.7.0 ships as a source distribution on PyPI.
fetch https://files.pythonhosted.org/packages/5d/73/0b88aaf4e40cd8a18294ac79fe7cbc8730c027f2567dd324d954a814df38/esptool-5.7.0.tar.gz \
    esptool-5.7.0.tar.gz cc5e66bfa7e0e01ac814c12618abf56e2d793d92827820f65755c6c128034da5
"$python_bin" -m venv standalone/esptool
pip=("$cache/standalone/esptool/bin/python" -m pip --isolated --no-cache-dir)
"${pip[@]}" install --only-binary=:all: --require-hashes -r "$root/tools/ci/esptool-macos-arm64.txt"
"${pip[@]}" install --no-index --no-build-isolation --no-deps ./esptool-5.7.0.tar.gz
"${pip[@]}" check
"$root/tools/bootstrap-compiler.sh"
