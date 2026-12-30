# Build a Blood library on Apple Silicon

Use Bash on macOS arm64. The tested SDK setup uses Apple Clang 17,
Python 3.12.11 and Git. Keep several GB free outside the checkout for
toolchains and build caches. Initial installation needs network access.

For a host library, install the [host compiler](#prepare-a-clean-cache).
For an ESP32-S3 archive, continue through the Espressif LLVM step, then
[prepare the standalone tools](standalone.md#prepare-the-tools). That
setup also installs QEMU and esptool for the [ROM boot test](standalone.md#build-and-boot).
Neither library check needs an ESP-IDF installation.

## Test the SDK

For host tests, install Blood 0.0.27 in the cache as described below. You
only need the host compiler and a working `cc`. Run `./tests/check-sdk.sh host`
from the SDK root. Look for `Host C -> Blood -> C callback passed`.
The [C harness](../tests/abi/host.c) checks five signed inputs, including
both 32-bit limits. It counts callbacks and checks the trap status and result.
The fixture uses a C harness and declares no separate Blood unit tests.

For ESP32-S3, run the following in the SDK root after setting up the
standalone toolchain. Keep the same `ESP_BLOOD_CACHE` in each shell.

```bash
cache="${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}"
export PATH="$cache/standalone/xtensa-esp-elf/bin:$PATH"
./tools/bootstrap-compiler.sh
./tests/check-sdk.sh esp32s3
```

The target check expects an Xtensa archive with an exported `roundtrip_echo`
and a reference to `sdk_echo`. It stops before firmware linking and device
access. Applications must verify their final link and runtime behavior.

For ESP32-S3 peripheral drivers, use the [HAL build](hal.md#build-and-check).
It includes the Xtensa register access functions.

## Compile a package

Run `tools/build-library.sh <host|esp32s3> <package> <source-directory> <output-directory>`.
Use a standalone package with a `package.blood` manifest and sibling `.blood`
files. The package name must be an identifier. Use a new or empty output
directory. Each build runs offline with an isolated compiler database.
For host builds the tool also checks the package, runs lint, and runs declared tests.

```bash
out=$(mktemp -d)
./tools/build-library.sh esp32s3 roundtrip tests/abi "$out"
```

Use `roundtrip.h` and `libroundtrip.a` from the same build. Implement
`int32_t sdk_echo(int32_t value)` in the application. The Blood export
`roundtrip_echo` forwards its argument to that callback. Review thread-local
storage and stack use before calling from a task. For ESP-IDF components,
see the [separate CMake integration](https://github.com/esp-blood/esp-idf).

## Prepare a clean cache

Use the following steps only on a fresh cache. The same `ESP_BLOOD_CACHE`
must apply to all steps. Set it to another absolute path to isolate experiments.
The shell exits on an invalid digest.

```bash
set -eo pipefail
export ESP_BLOOD_CACHE="${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}"
cache=$ESP_BLOOD_CACHE
mkdir -p "$cache"
cd "$cache"
mkdir blood-host
curl -fL --retry 3 https://github.com/anomalyco/blood/releases/download/v0.0.27/blood-0.0.27-macos-arm64.tar.gz -o host.tar.gz
echo 'cc95dee3f8a31e936fe7514a99278d6b0498cbb72079a117b37cb08515e1ce2a  host.tar.gz' | shasum -a 256 -c -
tar -xzf host.tar.gz -C blood-host
./blood-host/blood --version
```

For host-only tests, stop here and return to the SDK root. For ESP32-S3, continue
in the cache directory and install Espressif LLVM.

```bash
test ! -e esp-clang || exit 1
curl -fL --retry 3 https://github.com/espressif/llvm-project/releases/download/esp-20.1.1_20250829/clang-esp-20.1.1_20250829-aarch64-apple-darwin.tar.xz -o clang.tar.xz
echo '85ff833a326593df376010a2aa18d6aa444f239c1dfed604e13502d00c19db30  clang.tar.xz' | shasum -a 256 -c -
tar -xf clang.tar.xz
./esp-clang/bin/clang --version
```

Return to the SDK root. Continue with the
[standalone toolchain](standalone.md#prepare-the-tools) for Xtensa.

`bootstrap-compiler.sh` verifies the pinned community source and upstream
0.0.25 seed archives before building a compiler and matching standard store.
It checks the revision, compiler, and store index on reuse. Keep the upstream
0.0.27 host compiler separate. The experimental compiler reports 0.0.25.
See [compiler provenance](licensing.md) for the source URLs.

If the SDK or compiler check fails, preserve the output and use a clean cache.
