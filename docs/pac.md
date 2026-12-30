# ESP32-S3 peripheral access map

The [esp-blood/esp-pacs](https://github.com/esp-blood/esp-pacs) generator
produces [Blood constants](../esp-hal/esp32s3/pac.blood)
inside the `esp32s3_hal` namespace. Each `PAC_<block>_BASE` is a byte address.
A register such as `PAC_UART0_STATUS` has an absolute address. A field such
as `PAC_UART0_TXFIFO_CNT_MASK` already includes its shift. The HAL owns
MMIO, access ordering, and side effects. The map makes no claim about pad
availability, resource ownership, or safe write sequences.

The snapshot covers selected registers in
GPIO, IO_MUX, SYSTEM, TIMG1, SPI2, SPI3, I2C0, I2C1, UART0, UART1, LEDC,
GDMA, I2S0, RMT, APB_SARADC, RTC_CNTL, RTC_IO, and SENS. Indexed registers
include representative entries such as GPIO pin 0 and LEDC channel 0.
The driver must validate indices and apply the documented stride. A shared
register layout does not establish identical controller capabilities.

## Check the SDK snapshot

The [lock file](../esp-hal/esp32s3/pac.lock) records the source revision
and the SHA-256 digest of `pac.blood`. The SDK builds offline with these
two files. Run the [Blood checker](../tests/pac) from the SDK root with
`esp` on your PATH and the [host compiler](build.md#prepare-a-clean-cache)
installed. Neither command needs an esp-pacs checkout.

```bash
esp run tests/pac
esp run tests/pac --blood
```

The checker compares the complete file with its locked digest.
`--blood` also generates a host test that reads every constant and runs
the [host library build](build.md#compile-a-package) on a temporary copy
of the HAL. Run the [HAL checks](hal.md#build-and-check) separately for
Xtensa.

## Compare with the generator

Keep a trusted local clone of [esp-blood/esp-pacs](https://github.com/esp-blood/esp-pacs)
alongside this SDK. It must contain the commit named in `pac.lock`.
The source check reads the Blood package, register map and header lock
from the Git objects for that revision. It runs `esp run` on the extracted
`esp-pac` package in a temporary directory and compares the output byte
for byte with the SDK snapshot. Local edits to the generator checkout do
not affect the result. A missing object or a revision without the Blood
generator fails the check offline.

```bash
esp run tests/pac --source ../esp-pacs
```

The generator repository owns the register descriptions, input validation
and comparisons against the [Espressif S3 headers](https://github.com/espressif/esp-idf/tree/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc)
and [esp-rs S3 module](https://github.com/esp-rs/esp-pacs/blob/a3fedc7cd9050873a2a09970f7daca1abaf3a3ff/esp32s3/src/lib.rs).
Those independent checks can detect incorrect numeric values that a
digest check alone would miss.

## Update the snapshot

Change register descriptions in the generator repository. Review its
source comparisons and generated diff before updating the SDK. Set
`PAC_COMMIT` to the reviewed 40-character lowercase Git commit ID. The first
command writes both `pac.blood` and `pac.lock`.

```bash
esp run tests/pac --source ../esp-pacs --update "${PAC_COMMIT:?set the reviewed esp-pacs commit}"
esp run tests/pac --source ../esp-pacs
esp run tests/pac --blood
```

To test the proposed snapshot before replacing either file, add `--blood`
to the update command.

Review both files together and rerun the HAL checks before accepting the
new revision. The map records selected numeric facts from Espressif
Systems (Shanghai) CO LTD headers under Apache-2.0. Keep the source pins
and [license inventory](licensing.md) current when changing the inputs.
