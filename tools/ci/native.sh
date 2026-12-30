#!/bin/bash
# Use a prepared standalone cache for host, cross-link and emulated tests.
set -euo pipefail
cd "$(dirname "$0")/../.."
unset IDF_PATH IDF_TOOLS_PATH IDF_PYTHON_ENV_PATH
tools=${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}/standalone
export PATH="$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$tools/esptool/bin:$PATH"
./tests/check-sdk.sh host
python3 tests/check-pac.py --blood
./tests/check-hal.sh host
python3 tests/check-packages.py host
./tests/check-sdk.sh esp32s3
./tests/check-hal.sh esp32s3
./tests/check-hal.sh native
./tests/check-native-hal.sh
python3 tests/check-packages.py esp32s3
python3 tests/check-rt.py
python3 tests/esp-backtrace/check.py
