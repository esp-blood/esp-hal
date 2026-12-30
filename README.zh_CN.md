<h1 align="center">esp-hal</h1>
<p align="center"><strong>用 Blood 开发 ESP32-S3 裸机程序</strong></p>
<p align="center">
  <a href="docs/standalone.md">QEMU 指南</a> ·
  <a href="docs/hal.md">外设接口</a> ·
  <a href="docs/architecture.md">架构设计</a> ·
  <a href="RELEASE_NOTES.md">版本说明</a> ·
  <a href="README.md">English</a>
</p>

**esp-blood/esp-hal** 为 [Blood 语言](https://github.com/anomalyco/blood) 提供 ESP32-S3 裸机硬件抽象层（HAL）和运行时。
无需开发板或 ESP-IDF，即可构建串口程序并在 QEMU 中启动。
模拟的 ROM 将程序加载到片内 RAM，随后运行时初始化 CPU0 并调用 `blood_main`。

> **源码预览版 · v0.1.0-alpha**
>
> 当前目标为 ESP32-S3 CPU0（Xtensa），编译器引导脚本需在搭载 Apple 芯片的 Mac 上运行。
> 接口可能变动。[MIT OR Apache-2.0 双许可](LICENSE.md)。

## 在 QEMU 中启动串口程序

在搭载 Apple 芯片的 Mac 上准备好 Bash、Git、Xcode 命令行工具和 Homebrew，然后进入仓库根目录。
请将来源可信、没有本地改动的 [esp-tools](https://github.com/esp-blood/esp-tools) 仓库放在
`../esp-tools`，使用 [tools.rev](tools.rev) 指定的提交。构建命令会先核对版本，再调用其中的 `esp`。

首次安装需要联网并预留数 GB 空间。请将 `ESP_BLOOD_CACHE` 设为 Git 仓库外的绝对路径，
让[安装脚本](tools/ci/install.sh)创建该目录。若目录已存在，安装会中止。
脚本会下载并校验主机版 Blood 0.0.27 和乐鑫工具链，然后从指定版本的 Blood 0.0.25
派生仓库构建 Xtensa 编译器。以下命令只需执行一次。

```bash
brew install pixman libgcrypt sdl2-compat glib gettext
export ESP_BLOOD_CACHE="$HOME/Library/Caches/esp-hal-alpha"
bash tools/ci/install.sh
```

在同一个终端中构建[串口示例](tests/rt/hello/main.blood)，从虚拟 Flash 启动。
如需在新终端复用缓存，将 `ESP_BLOOD_CACHE` 设为之前的路径，再执行下面这段命令。

```bash
set -eo pipefail
test -x ../esp-tools/bin/esp
test "$(git -C ../esp-tools rev-parse HEAD)" = "$(cat tools.rev)"
export ESP="$PWD/../esp-tools/bin/esp"
export BLOOD="$ESP_BLOOD_CACHE/blood-host/blood"
tools="$ESP_BLOOD_CACHE/standalone"
export PATH="$PWD/../esp-tools/bin:$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$PATH"
out=$(mktemp -d)
esp build esp32s3 hello tests/rt/hello "$out"
esp verify "$out/image.elf" "$out/image.bin"
esp qemu "$out/image.elf" "$out/image.bin"
```

`esp verify` 比对 ELF 和 ROM 镜像。`esp qemu` 检查是否只从 Flash 启动一次、入口地址是否与 ELF 一致、
UART0 是否只输出一行 `ESP-BLOOD S3 OK`，以及 CPU0 是否停在 `__returned`。
即使最后一个字节已发送，程序仍可能在返回时出错，检查程序计数器能发现这类问题。

**此处生成的 `image.bin` 仅供 QEMU 使用。** 镜像从虚拟 Flash 的零偏移开始，写到真机的同一位置会覆盖引导程序。

### 串口输出是怎样实现的

[hello 示例](tests/rt/hello/main.blood)把 `Console` 绑定到 [UART 驱动](docs/uart.md)。
入口函数沿用 ROM 的串口配置，逐字节检查写入结果，并在返回前等待发送完成。

```blood
@c_fn("blood_main", signal_safe: true)
pub fn boot() -> i32 needs { Console } {
    let greeting = b"ESP-BLOOD S3 OK\r\n"
    for i in 0u64..greeting.len() {
        if Console.write(greeting[i].to_i32(), 65535) != 0 { return -1 }
    }
    Console.flush(65535)
}
```

修改示例时，请保留完整源码里的服务声明和带类型的 `@c_symbol` 引用。
如果更改了问候语，请用 [`esp qemu`](docs/standalone.md#build-and-boot) 的
`--expect` 参数指定新的串口输出，省略末尾的 CRLF。

## 查找驱动与服务

| 任务 | 文档 |
| --- | --- |
| 配置引脚与时序 | [GPIO](docs/gpio-init.md) · [信号矩阵](docs/matrix.md) · [定时器](docs/timer.md) · [PWM](docs/pwm.md) · [RMT](docs/rmt.md) |
| 传输数据 | [I²C](docs/i2c.md) · [SPI](docs/spi.md) · [QSPI](docs/qspi.md) · [DMA](docs/dma.md) · [SPI DMA](docs/spi-dma.md) |
| 信号采样与存储 | [ADC](docs/adc.md) · [I²S](docs/i2s.md) · [八线 PSRAM](docs/psram.md) |
| 链接与调试 | [CPU0 启动](docs/rt.md) · [原生 HAL](docs/native-hal.md) · [离线回溯](docs/esp-backtrace.md) |
| 添加可选服务 | [串口格式化输出](docs/esp-println.md) · [内存分配器](docs/esp-alloc.md) · [协作式调度器](docs/esp-rtos.md) |

[HAL](docs/hal.md) 提供 76 个使用标量参数和返回值的函数。调用方负责独占外设、协调访问，
并在 DMA 归还所有权前保留缓冲区。运行时仅使用一个 CPU，暂不支持中断分发。
[能力映射](docs/parity.md)列出了 esp-rs 的对应项目，[路线图](docs/roadmap.md)说明了后续计划。

## 运行主机测试

在同一个终端中，进入仓库根目录执行以下命令。如果只做主机测试，
请[安装主机版编译器](docs/build.md#prepare-a-clean-cache)并[配置 esp-tools](docs/build.md#select-esp-tools)，
可以跳过 Xtensa 编译器和 QEMU。

```bash
esp run tools/ci/check
./tests/check-sdk.sh host
esp run tests/pac --blood
./tests/check-hal.sh host
esp run tests/packages host
```

这些测试会检查回调和[寄存器常量](docs/pac.md)，并用 Blood 模拟外设和服务来检验程序行为。
完整的检查范围见 [CI 说明](docs/ci.md)，Xtensa 和 QEMU 的测试步骤见[目标端测试指南](docs/standalone.md#run-the-regression-suite)。
电气特性和时序需要在真机上单独测量。

## 相关仓库

- [esp-pacs](https://github.com/esp-blood/esp-pacs) 生成本仓库收录的寄存器快照。
- [esp-idf](https://github.com/esp-blood/esp-idf) 将 [Blood 静态库](docs/build.md)链接到 ESP-IDF 组件。
- [demos](https://github.com/esp-blood/demos) 展示如何在 Watcher 应用中使用本 SDK。

运行串口示例只需本 SDK 和指定版本的工具。更多相关仓库见 [esp-blood 项目索引](https://github.com/esp-blood/esp-blood)。

提交更改前请阅读[贡献指南](CONTRIBUTING.md)和[许可清单](docs/licensing.md)。
