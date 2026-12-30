#!/bin/sh
# Build the experimental ESP32-S3 Blood compiler in a private, per-user cache.
# Stdout is reserved for the installed executable's path.
set -eu
umask 077
case "$(uname -s)-$(uname -m)" in
    Darwin-arm64) ;;
    *) echo "This bootstrap currently supports Apple Silicon macOS only." >&2; exit 1 ;;
esac

revision=8521d2dbd97fa33a1e9e7880b8ab32edcc11819b
source_sha=2a692069bd3b6e6819d27aebcd7b992c775581e613f343da4214739dca553f9a
# Pinned by the fork's .github/release/seed.json.
seed=blood-0.0.25-macos-arm64.tar.gz
seed_sha=d480f13c805a11a829297fd5dcc9cb0cef71fbcbbacae87725dd3edaabdbe566

cache=${ESP_BLOOD_CACHE:-"$HOME/Library/Caches/esp-blood-dev"}/compiler
mkdir -p "$cache"
cd "$cache"
cache=$(pwd -P)
if [ -e dist ]; then
    if [ -x dist/blood ] && [ "$(cat dist/revision)" = "$revision" ] &&
        (cd dist && shasum -a 256 --check --status SHA256SUMS); then
        printf '%s\n' "$cache/dist/blood"
        exit 0
    fi
    echo "Unexpected or incomplete compiler at $cache/dist. Choose a clean ESP_BLOOD_CACHE." >&2
    exit 1
fi

work=$(mktemp -d "$cache/build.XXXXXXXX")
trap 'chmod -R u+rwX "$work" && rm -r "$work"' EXIT
trap 'exit 1' INT TERM HUP
fetch() {
    archive=$1
    if [ ! -f "$archive" ]; then
        curl -fsSL --proto '=https' --retry 3 "$2" -o "$work/download"
        printf '%s  %s\n' "$3" "$work/download" | shasum -a 256 --check >&2
        mv "$work/download" "$archive"
    else
        printf '%s  %s\n' "$3" "$archive" | shasum -a 256 --check >&2
    fi
}
fetch "blood-$revision.tar.gz" "https://codeload.github.com/mutatrum/blood/tar.gz/$revision" "$source_sha"
fetch "$seed" "https://github.com/anomalyco/blood/releases/download/v0.0.25/$seed" "$seed_sha"

mkdir "$work/seed" "$work/dist" "$work/tmp"
tar -xzf "blood-$revision.tar.gz" -C "$work"
tar -xzf "$seed" -C "$work/seed"
(
    unset BLOOD_DB BLOOD_CC BLOOD_CPU BLOOD_LLVM_BIN
    export BLOOD_OFFLINE=1 BLOOD_STD_STORE=0 BLOOD_CACHE_DIR="$work/cache"
    export SOURCE_DATE_EPOCH=0 TMPDIR="$work/tmp"
    sh "$work/blood-$revision/tools/stage-bootstrap-ws.sh" "$work/stage"
    cd "$work/stage"
    "$work/seed/blood" build --db "$work/db" blood.drive.main -o "$work/dist/blood"
    "$work/dist/blood" build --std-store "$work/dist/std-store"
    cd "$work/dist"
    test -s std-store/sysroot.k2
    printf '%s\n' "$revision" >revision
    shasum -a 256 blood std-store/sysroot.k2 >SHA256SUMS
    ./blood --version
) >&2
mv "$work/dist" "$cache/"
printf '%s\n' "$cache/dist/blood"
