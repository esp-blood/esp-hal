# CI for esp-hal

The [CI workflow](../.github/workflows/ci.yml) runs on pull requests, pushes
to `main`, and manual dispatches. The Ubuntu 24.04 job downloads
[Blood 0.0.27](https://github.com/anomalyco/blood/releases/tag/v0.0.27)
and verifies its SHA-256 digest before extraction. The checks then run
offline without a sibling checkout or a custom secret. They check the
tools revision format, source files, shell syntax, package FFI allowlists,
and the ESP32-S3 register snapshot against its lock.

To repeat these checks, start in the repository root with Blood 0.0.27
and a compatible host compiler on `PATH`.

```bash
work=$(mktemp -d)
export BLOOD_OFFLINE=1 BLOOD_CACHE_DIR="$work/cache"
(cd tools/ci/check && blood build --db "$work/check-db" -o "$work/check" check.main)
"$work/check"
(cd tests/pac && blood test --db "$work/pac-db" --no-color)
(cd tests/pac && blood build --db "$work/pac-db" -o "$work/pac" pac_lock.main)
"$work/pac"
```

## Host and Xtensa checks

Choose **CI** and **Run workflow**, select `main`, and enable **native**.
After the offline checks pass, the macOS 15 ARM64 job tests the commit
that was on `main` when you started the run. It checks out
[esp-tools](https://github.com/esp-blood/esp-tools) at [tools.rev](../tools.rev).

The job uses the built-in read-only token to fetch the pinned public
sources. No custom secret is required. Checkout does not persist credentials.

To run locally, check out that revision in `../esp-tools`. Use Apple Silicon
macOS with Xcode command line tools, Homebrew, and network access.
Choose a fresh cache outside any Git checkout.

```bash
brew install pixman libgcrypt sdl2-compat glib gettext
work=$(mktemp -d)
export ESP_BLOOD_CACHE="$work/toolchain"
export ESP="$PWD/../esp-tools/bin/esp"
export PATH="${ESP%/*}:$PATH"
bash tools/ci/install.sh
bash tools/ci/native.sh
```

The [installer](../tools/ci/install.sh) verifies the Blood and Espressif
release digests and refuses to replace an existing cache. The
[compiler bootstrap](../tools/bootstrap-compiler.sh) verifies its own
source and seed. Homebrew supplies the QEMU runtime libraries.

The [native suite](../tools/ci/native.sh) runs the SDK, HAL, package,
runtime, and backtrace checks. It builds ESP32-S3 images with `esp pack`
and boots test images in QEMU without ESP-IDF. The job publishes no
artifacts and never accesses a device. See the [build](build.md) and
[standalone](standalone.md) guides for individual commands.
