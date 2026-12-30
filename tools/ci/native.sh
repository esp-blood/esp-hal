#!/bin/bash
# Use a prepared standalone cache for host, cross-link and emulated tests.
set -euo pipefail
cd "$(dirname "$0")/../.."
unset IDF_PATH IDF_TOOLS_PATH IDF_PYTHON_ENV_PATH
cache=${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}
export ESP=${ESP:-$PWD/../esp-tools/bin/esp}
export BLOOD="$cache/blood-host/blood" BLOOD_OFFLINE=1
export PATH="${ESP%/*}:$cache/blood-host:$cache/standalone/xtensa-esp-elf/bin:$cache/standalone/qemu/bin:$PATH"

./tests/check-sdk.sh host
"$ESP" run tests/pac --blood
./tests/check-hal.sh host
"$ESP" run tests/packages host
./tests/check-sdk.sh esp32s3
./tests/check-hal.sh esp32s3
./tests/check-hal.sh native
./tests/check-native-hal.sh
"$ESP" run tests/packages esp32s3
"$ESP" run tests/runtime
"$ESP" run tests/esp-backtrace
