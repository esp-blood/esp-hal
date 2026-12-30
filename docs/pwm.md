# ESP32-S3 LEDC PWM

The [Blood driver](../esp-hal/esp32s3/pwm.blood) supports eight active-high
outputs on low-speed channels 0 through 7. Each channel uses one of four
timers, numbered 0 through 3. Reserve the entire LEDC for this driver.
Serialize [clock and reset](gates.md) writes, PWM calls and pad changes
across tasks, cores and interrupts. The driver checks register state but
cannot detect ownership by another driver.

## Operations

| Export | Effect |
| --- | --- |
| `esp32s3_pwm_channel_start(channel, timer, hz, duty)` | Bind an unused channel to a timer and request its initial duty. |
| `esp32s3_pwm_channel_route(channel, timer, pin)` | Connect the running channel to a prepared push-pull output. |
| `esp32s3_pwm_channel_duty(channel, timer, duty)` | Request a new duty after this channel signals completion of the previous update. |
| `esp32s3_pwm_channel_stop(channel, timer)` | Disable this channel and request idle low, even with an update pending. The timer and matrix remain configured. |

The original `esp32s3_pwm_start(hz, duty)`, `esp32s3_pwm_route(pin)`,
`esp32s3_pwm_duty(duty)` and `esp32s3_pwm_stop()` select channel 0 on timer 0.

Start checks all eight outputs. When none is enabled, it pulses module
reset and selects the common 40 MHz crystal clock. With any output active,
start preserves that clock and all timers in use. A new channel can share
a running timer if the requested rate rounds to the same divider and the
10-bit timer configuration matches. Otherwise use an unused timer or stop
all channels on that timer before changing its frequency.

All arguments and results use signed 32-bit integers. Frequency requests
range from 39 to 39,062 Hz. For the fixed 10-bit period, the divider field
is `round(10000000 / hz)`. The nominal frequency equals 10,000,000 Hz
divided by that field. Duty ranges from 0 to 1,024 ticks inclusive.
For example, `esp32s3_pwm_start(1000, 512)` requests 1 kHz at 50% duty.
The 10-bit period allows a full-on output below the
[maximum-resolution restriction](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/docs/en/api-reference/peripherals/ledc.rst#L288-L295).

To share a 5 kHz timer, start channels independently with
`esp32s3_pwm_channel_start(1, 1, 5000, 0)` and
`esp32s3_pwm_channel_start(2, 1, 5000, 512)`. Calling
`esp32s3_pwm_channel_stop(1, 1)` leaves channel 2 running.

For a verified free pad, call [`esp32s3_gpio_output(pin, 0, 0, 0)`](gpio-init.md)
before start. Route each channel to its own pad after start succeeds.
Routing a second channel to the same pad replaces the first route.
Each matrix route persists independently. After stop, return the pad to
GPIO control before a restart or handoff. The driver provides no glitch-free
transition guarantee.

## Results

- `0` means the driver issued the request. The waveform can change on a later PWM cycle.
- `-1` means an invalid channel, timer, frequency, duty or pad. The driver skips register access.
- `-3` on start means the channel is busy, a shared timer is incompatible or a clock
  or reset check failed. Start can enable the peripheral clock to inspect retained
  channels. Check the controller before reuse after a failed setup.
- `-3` on route, duty or stop means that channel and timer pair is inactive,
  mismatched or outside the supported clock profile. Duty also returns `-3`
  while its previous update is pending. Limit retries at the caller.
  The driver owns each channel's raw completion flag and never enables an interrupt.

The implementation follows [esp-hal channel updates](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/ledc/low_level/v2.rs)
and the [ESP32-S3 clock selector](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_ledc/esp32s3/include/hal/ledc_ll.h#L132-L143).
The [host test](../tests/hal/pwm.blood) simulates all 32 channel and timer pairs,
conflicting frequencies, independent completion flags and simultaneous outputs.
On hardware, measure period, duty at both endpoints and
midscale, completion timing and idle level. Observe one channel while starting,
updating and stopping a second channel on the same timer.
