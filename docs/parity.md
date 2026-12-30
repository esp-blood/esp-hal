# esp-rs coverage map

The `esp-blood/esp-hal` SDK targets ESP32-S3. This map relates esp-rs projects to
existing Blood packages and planned work. The [SDK roadmap](roadmap.md)
defines the scope of the source preview.

The implemented subset includes the [S3 register map](pac.md),
[native HAL](hal.md), [CPU0 startup](rt.md),
[optional services](standalone.md#native-packages) and
[static libraries](build.md). The [register generator](https://github.com/esp-blood/esp-pacs)
and [ESP-IDF component helper](https://github.com/esp-blood/esp-idf)
have separate repositories.
[Emulated ROM boot](standalone.md) does not qualify physical hardware.

## Upstream evidence

The [public repository list](https://api.github.com/orgs/esp-rs/repos?type=public&per_page=100)
on 2026-12-30 contained 28 unarchived and 27 archived repositories, including forks.
Archive status says nothing about maintenance. GitHub exposes a live list.
To compare a later snapshot, run `gh api --paginate 'orgs/esp-rs/repos?type=public&per_page=100' --jq '.[] | [.archived,.name] | @tsv' | sort`.

The following source links pin the package and device inventories.

- [ESP-IDF Rust workspace](https://github.com/esp-rs/esp-idf/tree/ad05da4c3ee9526c075ede17337db33d9a516bdc) lists the bindings, drivers, and services. The vendor SDK has its own version.
- [Bare-metal workspace](https://github.com/esp-rs/esp-hal/tree/2332dba50b78db7cb5c64eeecbde4b3560f188e5) lists the [main targets and revision limits](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/README.md#supported-devices) and [device metadata](https://github.com/esp-rs/esp-hal/tree/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-metadata/devices).
- [Peripheral access crates](https://github.com/esp-rs/esp-pacs/tree/a3fedc7cd9050873a2a09970f7daca1abaf3a3ff) cover register definitions. [Community drivers](https://github.com/esp-rs/esp-hal-community/tree/0bac6e5b5410369d6bd63e7a270efdd834670db4) and [radio packages](https://github.com/esp-rs/esp-wifi-sys/tree/86817c270ca5d63582fcf9b4d12935dcabcd7cca) have separate release cycles.
- [Project generation](https://github.com/esp-rs/esp-generate/tree/23eb499287bb47c26789eaa2d5575f3e0e501be8) and [serial tools](https://github.com/esp-rs/espflash/tree/542b54c248cc1c9d96b3accb7503fa53eb033c00) define the reference developer workflows.

## Unarchived repositories

Reuse keeps a tool or library intact. Adapt changes how Blood calls a tool or implements a workflow.
Generate derives files from pinned inputs. Port implements behavior in Blood and tests it against the reference.

| Upstream | Planned destination in esp-blood |
| --- | --- |
| `esp-idf` | Reuse Espressif's SDK, FreeRTOS, bootloader, and drivers. Generate a narrow C interface for `esp-idf-sys`. Port `esp-idf-hal` and `esp-idf-svc` wrappers to Blood. |
| `embedded-svc` | Port service contracts for networking, storage, events, and logging. Keep SDK handles inside the adapter. |
| `embuild` | Adapt SDK selection, CMake, Kconfig, and linker discovery to the Blood build. |
| `esp-idf-template` | Adapt the IDF project template. Consumers supply the hardware configuration. |
| `esp-pacs` | Generate Blood peripheral access modules from reviewed register descriptions and patches. |
| `esp-hal` | Port the bare-metal drivers and runtime in the package map below. Keep the IDF build independent. |
| `esp-hal-community` | Port drivers such as `esp-hal-smartled`, `esp-hal-buzzer`, and `es8389` when a board needs them. |
| `esp-wifi-sys`, `esp-wireless-drivers-3rdparty` | Evaluate each vendor library by chip, SDK, ABI, and license. Reuse eligible binaries. Generate declarations and adapt OS callbacks. |
| `mbedtls-rs`, `openthread` | Reuse eligible native libraries. Port wrappers for configuration, callbacks, and resource ownership. |
| `rust`, `rust-build`, `xtensa-toolchain`, `espup` | Adapt toolchain installation, version checks, CI, and distribution for Blood and Espressif tools. Rust compiler patches only inform target requirements. |
| `esp-generate` | Adapt chip selection and feature checks for Blood bare-metal projects. |
| `espflash` | Reuse the standalone CLI where image and chip support match. Replace `cargo-espflash` integration with Blood build output discovery. |
| `esp-idf-part`, `esp-flash-loader` | Reuse compatible partition tools and probe loaders. Compare offsets with the SDK partition table. |
| `rfc2217-rs`, `esp-web-flash-server` | Defer remote serial and browser deployment. Review transport and distribution terms before integration. |
| `esp-rust-board` | Use as an external reference for ESP32-C3 hardware integration. |
| `book`, `std-training`, `no_std-training` | Write a Blood guide and separate labs for IDF and bare metal. Build every example. |
| `awesome-esp-rust`, `esp-rs.github.io`, `.github` | Adapt resource curation, site structure, and contribution workflows. Require explicit approval for publication. |

## Bare-metal packages

| Upstream packages | Planned implementation and exit check |
| --- | --- |
| `esp-config`, `esp-metadata`, `esp-metadata-generated` | Generate device capabilities. Require repeatable output and reject unknown combinations. |
| `xtensa-lx`, `xtensa-lx-rt`, `esp-riscv-rt`, `esp-rom-sys` | Adapt startup assembly and ROM symbols. Port runtime APIs. Check linker maps, reset, exceptions, and interrupts per architecture. |
| `esp-hal-procmacros`, `xtensa-lx-rt-proc-macros` | Generate entry points and interrupt tables. Check symbol names, calling conventions, and section placement. |
| `esp-bootloader-esp-idf`, `esp-bootloader-direct-boot` | Reuse supported image formats. Verify boot offsets and cold starts separately for each boot path. |
| `esp-hal`, `esp-lp-hal` | Port GPIO, timers, buses, and DMA incrementally. Check loopback and error cases. Test low-power wake separately. |
| `esp-sync`, `esp-alloc`, `esp-rtos` | The [arena](esp-alloc.md) and [cooperative scheduler](esp-rtos.md) require caller serialization. Synchronization, preemption and interrupt use remain open. |
| `esp-log`, `esp-backtrace` | [Offline CPU0 decoding](esp-backtrace.md) resolves symbols from the exact ELF. Source lines depend on compiler debug information. |
| `esp-phy`, `esp-radio`, `esp-radio-rtos-driver` | Adapt the vendor interface and port lifecycle handling. Exercise each supported protocol on its own hardware. |
| `esp-hal-host-tests`, `hil-test`, `hil-test-radio`, `xtask` | Adapt host tests, hardware fixtures, and build orchestration. Record skipped cases separately. |
| `init-local-registry`, `xtask-mcp-macros` | Leave Rust registry and task macros upstream. Revisit if Blood packaging requires equivalent tooling. |

External Rust projects such as `embedded-hal`, `embedded-hal-async`, `embedded-io`, `embedded-storage`, and `embedded-graphics` inform the Blood interfaces.
They fall outside the organization count. Port behavior such as partial transfers and timeout handling. Keep Rust traits out of the C ABI.

## Target coverage

The pinned workspaces describe 13 main processor targets and three separate coprocessor targets.
These are Rust reference configurations. Blood code generation, SDK compatibility, and board behavior each need separate evidence.

| Reference architecture | Main targets |
| --- | --- |
| Xtensa | ESP32, ESP32-S2, ESP32-S3 |
| RISC-V RV32IMC | ESP32-C2, ESP32-C3 |
| RISC-V RV32IMAC | ESP32-C5, ESP32-C6, ESP32-C61, ESP32-H2, ESP32-H21 |
| RISC-V RV32IMAFC | ESP32-H4, ESP32-P4, ESP32-S31 |

The reference HAL requires revision 3.0 or later for ESP32 and ESP32-P4. It marks ESP32-H21 as early development.
The separate register packages are `esp32s2-ulp`, `esp32s3-ulp`, and `esp32c6-lp`.
Each needs its own image, memory layout, and wake test. A main processor build provides no coprocessor evidence.

## Archived repositories

These are proposed destinations for historical behavior. Some projects have merged upstream. Others remain historical references.

| Historical source | Destination or disposition |
| --- | --- |
| `esp-idf-sys`, `esp-idf-svc` | Use the current IDF workspace, which also contains the former standalone HAL. |
| `esp32`, `esp32c3`, `esp32s2`, `esp32s3` | Use the shared peripheral generator and chip data. |
| `esp32-hal`, `esp-alloc`, `esp-backtrace`, `esp-riscv-rt`, `xtensa-lx`, `xtensa-lx-rt` | Track the current HAL workspace by package. |
| `esp-println`, `esp-storage` | [UART0 output](esp-println.md) follows the historical printer. Flash storage remains open. |
| `esp32-wifi`, `esp-ieee802154` | Map protocol behavior to the radio packages on eligible chips. |
| `riscv-atomic-emulation-trap`, `xtensa-atomic-emulation-trap` | Check atomic requirements per target before selecting runtime support. |
| `esp-template`, `docker-rust-esp` | Replace with Blood templates and pinned build environments. |
| `esp-flasher-stub`, `espmonitor`, `esp-serial-dbg` | Prefer maintained external flash, monitor, and debugging tools. |
| `esp-rust-board-bsp` | Keep with the ESP32-C3 board reference. |
| `esp8266`, `esp8266-hal` | Retire from the initial target list. Reconsider only with a separate toolchain and board plan. |
| `repo-activity-digest` | Retire the reporting workflow. |

## Evidence and licensing

Host tests check API behavior and error handling. Target checks verify
linkage and emulator execution. Track physical behavior separately in the
consumer repository with the source revision, tool versions, hardware
revision and image digest for each test.

The pinned [IDF workspace](https://github.com/esp-rs/esp-idf/blob/ad05da4c3ee9526c075ede17337db33d9a516bdc/README.md#license)
and [peripheral workspace](https://github.com/esp-rs/esp-pacs/blob/a3fedc7cd9050873a2a09970f7daca1abaf3a3ff/README.md#license)
provide the model for `MIT OR Apache-2.0` on original work.
Record the source URL, revision, path, license, notices, and modifications for each imported input.
Generated files also need the generator version and input hashes.
Check SDK components, radio binaries and register data individually.
Exclude material with unresolved redistribution rights. See the [license inventory](licensing.md).
