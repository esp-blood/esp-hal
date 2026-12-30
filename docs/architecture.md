# Blood on ESP microcontrollers

The `esp-blood/esp-hal` SDK targets the ESP32-S3. It builds a standalone application or a
static library. The separate ESP-IDF integration consumes that library.

| Integration | Startup and execution | Output |
| --- | --- | --- |
| [Standalone](standalone.md) | The ESP32-S3 ROM loads the program into internal RAM. `esp-rt` calls `blood_main` on CPU0. | Xtensa ELF and a matching ROM image for QEMU |
| [ESP-IDF component](https://github.com/esp-blood/esp-idf) | ESP-IDF supplies the bootloader, FreeRTOS and component initialization. The application calls a Blood export. | Static archive and generated C header for the component |

The [esp-rs coverage map](parity.md) distinguishes current APIs from
planned ports. The [esp-hal repository](https://github.com/esp-rs/esp-hal/tree/2332dba50b78db7cb5c64eeecbde4b3560f188e5)
informs the native package boundaries. The [esp-idf workspace](https://github.com/esp-rs/esp-idf/tree/ad05da4c3ee9526c075ede17337db33d9a516bdc)
provides the integration reference. Neither build requires Rust.

## Native link

```mermaid
flowchart LR
    A["esp-pac register map"] --> B["esp-hal"]
    B --> C["Xtensa link"]
    D["esp-rt and linker script"] --> C
    E["Blood application"] --> C
    F["esp-alloc, esp-rtos, esp-println"] --> C
    C --> G["ELF"]
    G --> H["esp pack"]
    H --> K["esp verify"]
    G --> K
    K --> I["ROM boot via esp qemu"]
    G --> J["esp-backtrace on host"]
    I -->|Stopped CPU capture| J
```

On Apple Silicon macOS, host Blood 0.0.27 runs the shared commands in
[esp-tools](build.md#select-esp-tools). The [pin](../tools.rev) selects
the revision used for this SDK. `esp build` coordinates the compiler,
Xtensa assembler, linker, image packer and independent verifier. The
[standalone guide](standalone.md) shows how to build and boot a program.

The [PAC snapshot](pac.md) contains generated Blood constants for offline
builds. [esp-blood/esp-pacs](https://github.com/esp-blood/esp-pacs) owns
the generator, its input map and checks against Espressif headers and
esp-rs base addresses. Register side effects need separate tests.

The [HAL](hal.md) provides scalar functions for peripherals, clocks and
signal routing. Two Xtensa assembly functions handle ordered 32-bit memory
access. The [native profile](native-hal.md) retains the checked entries
and their live dependencies. The [CPU0 runtime](rt.md) provides startup,
exception vectors and the linker script. The application supplies
`blood_main` and owns the main loop.

[Optional services](standalone.md#native-packages) use the same native
link. [esp-println](esp-println.md) writes to UART0 through the HAL.
[esp-alloc](esp-alloc.md) manages an explicit arena, and
[esp-rtos](esp-rtos.md) schedules cooperative steps on one stack.
[esp-backtrace](esp-backtrace.md) runs on the host with a stopped CPU
capture and the exact ELF.

The [QEMU check](standalone.md#build-and-boot) verifies the UART0 line
and the return PC after the emulated ROM boots the image. UART0 uses
the ROM configuration. Physical pin routing and timing require hardware
measurements.

## Library integration

The [build driver](../tools/build-library.sh) isolates package sources,
compiler state and outputs. It uses the upstream Blood compiler for the
host or the [pinned compiler fork](../tools/bootstrap-compiler.sh) for
Xtensa. The [ESP-IDF integration](https://github.com/esp-blood/esp-idf)
imports the archive and exposes the generated header through CMake.
The application implements service callbacks.

The [host fixture](../tests/abi/host) links a Blood caller and a separate
Blood archive through the C ABI. A callback returns the complement of
each signed argument. The target check verifies the machine type and
symbol references in the archive. The application must check the final link,
stack budget and runtime behavior.

## Repository boundary

Keep the chip snapshot, peripheral drivers, startup, optional services
and toolchain checks here. Consumers own the hardware configuration,
pin assignments, external device drivers, power sequencing, flash layout,
recovery and application behavior. A new board using an existing chip
should require no changes to the SDK package list.

[esp-blood/demos](https://github.com/esp-blood/demos) pins a reviewed SDK
commit in `sdk.rev`. Its builds export files from that revision. The SDK
build and tests run without a consumer checkout.

## ABI and concurrency rules

- Use fixed-width scalars across the language boundary. Verify generated
  declarations against the caller. Define lengths, alignment, lifetimes
  and aliasing rules before passing buffers.
- Assign one owner to each resource. Serialize access across tasks, cores
  and interrupt handlers. Keep DMA buffers live until ownership returns.
- Return expected driver errors as data. A fault in the native profile
  stops execution. Test failure paths, task teardown and stack margins
  before adding concurrent callers.

## Compiler risk

The [upstream target discussion](https://github.com/anomalyco/blood/issues/3561)
describes experimental Xtensa builds. A [community report](https://github.com/anomalyco/blood/issues/3561#issuecomment-8194570377)
raises task-local storage and alignment issues. A [follow-up](https://github.com/anomalyco/blood/issues/3561#issuecomment-8204804443)
raises literal reach for larger programs. Check the exact compiler,
C library, assembly, linked sections and task behavior for each target.
Keep the last verified toolchain and an equivalent C workload for
comparisons of RAM use, stack margins and latency.
