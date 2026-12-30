#!/bin/bash
# Compile a standalone Blood package. Keep all compiler state outside its source.
set -euo pipefail
fail() { echo "build-library: $*" >&2; exit 1; }
if [[ $# != 4 || ( $1 != host && $1 != esp32s3 ) ]]; then
    echo "usage: $0 host|esp32s3 <package> <source-directory> <output-directory>" >&2
    exit 2
fi
target=$1
package=$2
[[ $package =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || fail "invalid package name"
[[ -f $3/package.blood ]] || fail "missing $3/package.blood"
root=$(cd "$(dirname "$0")/.." && pwd)
cache=${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}
[[ $cache == /* ]] || fail "ESP_BLOOD_CACHE must be an absolute path"
mkdir -p "$4"
out=$(cd "$4" && pwd)
[[ -z $(ls -A "$out") ]] || fail "expected an empty output directory"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export COPYFILE_DISABLE=1 BLOOD_OFFLINE=1 BLOOD_CACHE_DIR="$work/cache"
unset BLOOD_CC BLOOD_LLVM_BIN BLOOD_STD_STORE BLOOD_CPU BLOOD_DB
mkdir "$work/src"
cp "$3"/*.blood "$work/src/"
cd "$work/src"

if [[ $target == host ]]; then
    compiler=$cache/blood-host/blood
    expected=0.0.27
else
    [[ -x $cache/compiler/dist/blood ]] || fail "run tools/bootstrap-compiler.sh first"
    [[ $(xtensa-esp-elf-gcc -dumpfullversion) == 15.2.0 ]] || fail "put Xtensa GCC 15.2.0 on PATH"
    compiler=$("$root/tools/bootstrap-compiler.sh")
    expected=0.0.25
    export BLOOD_LLVM_BIN="$cache/esp-clang/bin"
    export BLOOD_CC="$BLOOD_LLVM_BIN/clang"
    [[ $("$BLOOD_CC" --version) == *esp-20.1.1_20250829* ]] || fail "expected esp-clang esp-20.1.1_20250829"
fi

version=$("$compiler" --version)
[[ $version == "blood $expected "* ]] || fail "expected Blood $expected, found $version"
echo "$version"
export BLOOD_STD_STORE="${compiler%/*}/std-store"
set -- --db "$work/db"
if [[ $target == host ]]; then
    "$compiler" check "$@"
    "$compiler" lint "$@"
    # Blood 0.0.27 reports an empty test suite as a refusal with status 2.
    if "$compiler" test "$@" --no-color > "$work/tests" 2>&1; then
        cat "$work/tests"
    else
        status=$?
        if [[ $status == 2 ]] && grep -Fxq 'refused : no matching tests' "$work/tests" &&
            grep -Fxq 'listed=0 picked=0 executed=0 passed=0 failed=0 skipped=0 refused=1' "$work/tests"; then
            echo "No Blood tests declared"
        else
            cat "$work/tests" >&2
            exit "$status"
        fi
    fi
else
    set -- "$@" --target "$target"
fi
"$compiler" build "$@" --opt s --emit staticlib \
    --emit-header "$work/$package.h" -o "$work/lib$package.a" "$package"
cp "$work/$package.h" "$work/lib$package.a" "$out/"
