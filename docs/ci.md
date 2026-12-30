# CI for esp-hal

The [CI workflow](../.github/workflows/ci.yml) runs on pull requests, pushes
to `main` and manual dispatches. Its Linux job uses Ubuntu 24.04, Bash and
Python 3.12. After checkout the checks run offline, with no sibling checkout
or credentials. They parse the Python and shell tools and tests, compare package FFI
allowlists with imports and exports, then check the ESP32-S3 peripheral
register snapshot against its lock.

```sh
python3 tools/ci/check.py
```

## Host and Xtensa checks

In Actions, choose **CI → Run workflow**, select `main` and enable **native**.
This opt-in job uses macOS 15 ARM64 minutes. It runs host, SDK, peripheral,
package, runtime and backtrace tests, including ESP32-S3 links and QEMU.
It uses no ESP-IDF installation and publishes no build outputs.
A passing Linux job alone provides no compiler or emulation result.

To repeat on Apple Silicon with Xcode command line tools, CPython 3.12
and network access, start in the repository root. Use a new path for the
installer outside any Git checkout. The first command installs QEMU's
runtime libraries via Homebrew. These follow the runner's formula versions.
The installer creates the cache and refuses to replace an existing one.

```sh
brew install pixman libgcrypt sdl2-compat glib gettext
work=$(mktemp -d)
export ESP_BLOOD_CACHE="$work/toolchain"
bash tools/ci/install.sh
bash tools/ci/native.sh
```

The [installer](../tools/ci/install.sh) checks SHA-256 digests for the Blood
and Espressif releases, esptool source and its [Python dependencies](../tools/ci/esptool-macos-arm64.txt).
The [compiler bootstrap](../tools/bootstrap-compiler.sh) checks its own
source and seed. Reuse the cache for `native.sh` or remove the temporary
directory when finished. See [build](build.md) and [standalone](standalone.md)
for the individual tool and test commands.

The workflow uses read-only repository contents and commit-pinned actions.
Like [esp-hal CI in esp-rs](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/.github/workflows/ci.yml),
it cancels superseded runs on the same event and ref.
