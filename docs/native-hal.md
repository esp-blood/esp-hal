# Allocation-free ESP32-S3 HAL profile

This opt-in profile packages the HAL's scalar entry points for static linking
without a vendor runtime. The default library profile retains the normal
Blood runtime. No hardware is required for the link checks.

With the pinned Blood and Espressif LLVM installations in the
[SDK cache](build.md), put the Xtensa GCC 15.2.0 toolchain's `bin` directory
on `PATH` as shown in [the HAL guide](hal.md#build-and-check). The build
uses [esp-tools](build.md#select-esp-tools) with host Blood 0.0.27, the
S3 GCC wrapper and Xtensa binutils.
The ESP-IDF SDK environment and libraries are unnecessary for this profile.

```bash
out=$(mktemp -d)
./tools/build-hal.sh esp32s3 "$out" --native
./tests/check-native-hal.sh
```

Use `libesp32s3_hal.a` with the matching `esp32s3_hal.h`. The archive
contains the two MMIO routines. Link exactly one HAL profile per image.
The native header exposes only the HAL API. Callers must provide startup,
a linker script, valid clocks, resource ownership and fault handling.
The [standalone profile](standalone.md) provides a CPU0 entry, linker
script and fatal exception handlers for the S3 emulator.

## How the profile works

The [build script](../tools/build-hal.sh) calls `esp abi hal` to compile
a fixed source snapshot twice. The first pass obtains the ordinary
compiler's declarations.
Only signed and unsigned 32-bit scalar parameters and results qualify.
The second pass uses [bare callback entries](https://github.com/mutatrum/blood/blob/8521d2dbd97fa33a1e9e7880b8ab32edcc11819b/compiler/llvm/signal_safe_tests.blood)
in a temporary package. The compiler keeps these symbols hidden. Typed
`@c_symbol` references root them during compilation. The linker then retains
each HAL entry and its transitive dependencies and drops the temporary
root function. No compiler patches, allocator stubs or trap substitutions
are used.

`esp abi compile` packages the optional [services](standalone.md#native-packages).
It localizes the module's compiler-generated private helper labels.
Pass `--constants` before the import list to also localize read-only
`qconst_val_` constants with a 32-digit lowercase hexadecimal suffix.
SDK modules leave this option off.
The checker compares the remaining global definitions and imports with
each package's declared interface.

The build rejects missing entry points, thread-local storage, unexpected
global functions and unresolved imports. It also forces a final
`-nostdlib` link with all entries retained. The
[separate client check](../tests/check-native-hal.sh) injects an assertion
and a checked addition into a disposable package and inspects the generated
Xtensa fault instruction. A checked fault is fatal in this profile. There
is no recoverable thread-local trap record. Normal hardware errors continue
to use the driver's return values.

## Calling from Blood

The [link fixture](../tests/hal/client) declares the hardware service in
a separate Blood package. Its application logic is entirely in Blood.

```blood
extern service Gpio {
    fn read(pin: i32) -> i32 = "esp32s3_gpio_read"
}

@c_fn("probe_level", signal_safe: true)
pub fn level(pin: i32) -> i32 needs { Gpio } {
    Gpio.read(pin)
}
```

The fixture adds a typed reference so the compiler emits `probe_level`.
The [link test](../tests/check-hal.sh) roots that one entry, resolves the
GPIO and MMIO symbols from the archive and drops the temporary anchor.
Using ordinary `@export` for the caller can reintroduce TLS and allocator
dependencies even when the HAL itself is native.

## Limits

The profile only applies to audited, allocation-free HAL functions. The
[compiler restrictions](https://github.com/mutatrum/blood/blob/8521d2dbd97fa33a1e9e7880b8ab32edcc11819b/compiler/check/sig/node/export.blood#L468-L485)
do not establish interrupt safety for every callee. Do not infer ISR safety,
bootability, stack requirements, or peripheral behavior from a successful
static link. Run the host tests separately for the driver logic.
