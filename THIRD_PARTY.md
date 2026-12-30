# Native SDK references

[esp-rs/esp-hal](https://github.com/esp-rs/esp-hal/tree/2332dba50b78db7cb5c64eeecbde4b3560f188e5)
provides architecture and peripheral sequencing references. Copyright
2021 esp-rs. Its packages offer a choice of MIT or Apache-2.0.
The Blood drivers cite the specific reference implementations they use.

## ESP32-S3 register data

The register map selects block addresses, register offsets and bit fields
from the [ESP-IDF 6.0.2 headers](https://github.com/espressif/esp-idf/tree/7101770dc6db2667b3c477cc31365dd1acd6db4e/components).
The generator expands shared layouts and emits Blood constants with
absolute addresses and shifted masks. The original C headers stay
external. Their [Apache-2.0](LICENSE-APACHE) notices identify Espressif
Systems (Shanghai) CO LTD as the copyright holder.

| Copyright years | Header names |
| --- | --- |
| 2010-2022 | `esp_bit_defs.h` |
| 2010-2025 | `soc.h` |
| 2015-2022 | `esp_assert.h` |
| 2015-2024 | `rtc_cntl_reg.h` |
| 2017-2024 | `apb_saradc_reg.h`, `gdma_reg.h`, `gpio_reg.h`, `ledc_reg.h`, `rtc_io_reg.h`, `sens_reg.h`, `spi_reg.h`, `system_reg.h` |
| 2017-2025 | `i2s_reg.h`, `io_mux_reg.h` |
| 2021-2022 | `reg_base.h`, `rmt_reg.h` |
| 2021-2024 | `i2c_reg.h`, `timer_group_reg.h`, `uart_reg.h` |

## Xtensa startup

The startup assembly uses the ESP32-S3 windowed ABI and vector layout.
The [Xtensa reference files](https://github.com/espressif/esp-idf/tree/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/xtensa)
include the following notices.

| Reference | Copyright or contribution | Terms |
| --- | --- | --- |
| `xtensa_vectors.S` | Copyright (c) 2015-2019 Cadence Design Systems, Inc. Contributions by Espressif Systems (Shanghai) CO LTD, 2016-2026 | [MIT](LICENSE-MIT) |
| `core-isa.h` | Copyright (c) 1999-2021 Tensilica Inc. | [MIT](LICENSE-MIT) |
| `specreg.h` | Copyright (c) 1998-2002 Tensilica Inc. | [MIT](LICENSE-MIT) |
| `xt_instr_macros.h` | Copyright 2020-2022 Espressif Systems (Shanghai) CO LTD | [Apache-2.0](LICENSE-APACHE) |

The SDK assembles its own startup code. [Espressif LLVM](https://github.com/espressif/llvm-project/releases/tag/esp-20.1.1_20250829),
GNU Xtensa tools and [QEMU](https://github.com/espressif/qemu/releases/tag/esp-develop-9.2.2-20250817)
are separate installations.

## Historical inputs

[esptool 5.7.0](https://github.com/espressif/esptool/tree/v5.7.0)
was the previous image packer and a reference for ESP32-S3 package
checks. The standalone build now uses the Blood image tools in
[esp-tools](https://github.com/esp-blood/esp-tools) at the revision in
[tools.rev](tools.rev).

## Build tools and firmware

The [Blood host compiler](https://github.com/anomalyco/blood/releases/tag/v0.0.27)
and [experimental target compiler](https://github.com/mutatrum/blood/tree/8521d2dbd97fa33a1e9e7880b8ab32edcc11819b)
are external inputs. Both carry the MIT notice of Anomaly, copyright
2026. Keep each tool's own license, third-party notices and Unicode
terms with any redistribution of that tool.

This source package excludes prebuilt tools, ROM files and firmware.
For a binary distribution, check the actual linked objects and embedded
data, including any compiler runtime, standard library and vendor code.
Keep the applicable license texts, modification notices and attribution.
