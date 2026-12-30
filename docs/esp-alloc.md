# Internal DRAM allocator

[esp-alloc](../esp-alloc/alloc.blood) takes the caller-supplied region approach of
[esp-rs esp-alloc](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-alloc/src/lib.rs).
Each call names its arena explicitly. No global heap, ESP-IDF allocator,
interrupt masking or runtime allocation is required.

## Ownership

With `--with esp-alloc`, calling `esp_alloc_region() -> u32` links a
[4096-byte BSS reservation](../esp-alloc/region.S), aligned to 16 bytes.
Use the returned address with `esp_alloc_init(base, 4096)` once. The
payload capacity is 3952 bytes. Unused reservations drop out at link time.
The [services fixture](../tests/rt/services/main.blood) shows how to
allocate a scheduler table and release it after all tasks exit.

For any other region use a dedicated linker reservation inside the data window of
[the S3 RAM layout](../esp-rt/esp32s3/ram.ld). The accepted interval is
`[0x3fca8000, 0x3fcc4000)` with both ends of the arena aligned to 16 bytes.
Range checks cannot prove ownership. The caller must keep the region disjoint
from live data, stacks and other arenas, serialize all use across cores and
avoid interrupt reentry. Wait for any DMA user to finish before releasing its
buffer. This API does not check device-specific DMA restrictions or manage PSRAM.

| Entry point | Contract | Failure |
| --- | --- | --- |
| `esp_alloc_init(base, bytes)` | Format at least 48 bytes and return 0. Reinitializing invalidates all pointers. | −1 |
| `esp_alloc_take(base, bytes, alignment)` | Return the address of an uninitialized block. Request a positive size and a power-of-two alignment from 1 through 4096. | 0 |
| `esp_alloc_release(base, ptr)` | Return 0 for a live allocation start in this arena. | −1 |

All arguments and addresses are `u32`. Status results are `i32`.
A failed call leaves the arena unchanged. Interior pointers and double frees
are rejected. A stale address cannot be distinguished after it has been reused.

## Layout and limits

The first 16 bytes hold the format marker, base, size and inverted size.
The next `16 × ceil(bytes / 512)` bytes hold a two-bit slot map and its inverse.
A 4096-byte region offers 3952 payload bytes, or 247 slots of 16 bytes each.
First fit scans in address order and reuses adjacent released slots immediately.
Larger alignment can leave gaps available to other requests. Worst-case work
is linear in arena size, including metadata validation on every take and release.

Each slot is free, a block head or a continuation. A separate map keeps user
data out of the allocation records and avoids traversing in-band pointers.
The allocator rejects inconsistent inverse words, reserved states, orphan
continuations and occupied padding. This detects single-bit metadata errors.
Consistent rewrites can still describe a different valid arena. Quiesce all
users before destructive recovery with `esp_alloc_init`.

## Host test

Run from the SDK root with the host Blood compiler and a C11 compiler.

```sh
out="$(mktemp -d)"
./tools/build-library.sh host esp_alloc esp-alloc "$out"
cc -std=c11 -Wall -Wextra -Werror -I "$out" tests/esp-alloc/host.c \
  "$out/libesp_alloc.a" -o "$out/host"
"$out/host"
```

The test supplies checked DRAM reads and writes, flips every metadata bit in
a 4096-byte arena and compares 10,000 deterministic operations with a
byte-level allocation model. This exercises the ABI and allocator logic.
The host test cannot establish physical DRAM behavior.
