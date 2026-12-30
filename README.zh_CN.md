<h1 align="center">esp-hal</h1>
<p align="center"><strong>用 Blood 开发 ESP32-S3 裸机程序</strong></p>
<p align="center">
  <a href="docs/standalone.md">QEMU 指南</a> ·
  <a href="docs/hal.md">外设接口</a> ·
  <a href="docs/architecture.md">架构设计</a> ·
  <a href="RELEASE_NOTES.md">版本说明</a> ·
  <a href="README.md">English</a>
</p>

**esp-blood/esp-hal** 为 [Blood 语言](https://github.com/anomalyco/blood) 提供实验性的硬件抽象层和运行时。
ESP32-S3 的 ROM 将程序加载到片内 RAM，运行时初始化 CPU0 并调用 `blood_main`。
独立构建无需安装 ESP-IDF。

> **私有源码候选版 · v0.1.0-alpha**
> 当前目标为 ESP32-S3 CPU0（Xtensa），编译器引导脚本需在搭载 Apple 芯片的 Mac 上运行。
> 接口可能变动。请遵守[现行条款](LICENSE.md)，暂勿公开此版本。

## 在 QEMU 中启动串口程序

在搭载 Apple 芯片的 Mac 上准备好 Bash、Xcode 命令行工具、Homebrew 和 Python 3.12，进入仓库根目录。
[安装脚本](tools/ci/install.sh)会下载并校验工具链，然后构建 Xtensa 编译器。
请预留数 GB 空间，选择Git 仓库外尚不存在的缓存目录。此步骤只需执行一次。

```bash
brew install pixman libgcrypt sdl2-compat glib gettext
export ESP_BLOOD_CACHE="$HOME/Library/Caches/esp-hal-alpha"
bash tools/ci/install.sh
```

在同一个终端中构建[串口示例](tests/rt/hello/main.blood)，从虚拟 Flash 启动。
如需在新终端复用缓存，将 `ESP_BLOOD_CACHE` 设为之前的路径，再执行下面这段命令。

```bash
tools="$ESP_BLOOD_CACHE/standalone"
export PATH="$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$tools/esptool/bin:$PATH"
out=$(mktemp -d)
python3 tools/build_rt.py esp32s3 hello tests/rt/hello "$out"
python3 tools/verify_rt.py "$out/image.elf" "$out/image.bin"
python3 tests/rt/qemu.py "$out/image.elf" "$out/image.bin"
```

最后一条命令会检查 ROM 是否只从 Flash 启动一次、UART0 是否只输出一行 `ESP-BLOOD S3 OK`，
以及 CPU0 是否停在 `__returned`。即使最后一个字节已发送，程序仍可能在返回时出错，检查程序计数器能发现这类问题。

**`image.bin` 仅供 QEMU 使用。** 镜像从虚拟 Flash 的零偏移开始，写到真机会覆盖引导程序。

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
如果更改了问候语，请同步调整 [QEMU 测试](tests/rt/qemu.py)预期的串口输出。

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

上面的安装脚本已包含主机版编译器。如果只做主机测试，可以单独[安装主机版编译器](docs/build.md#prepare-a-clean-cache)。
请确保 `PATH` 中有 `cc` 和 Python 3.12，然后在仓库根目录执行以下命令。

```bash
./tests/check-sdk.sh host
python3 tests/check-pac.py --blood
./tests/check-hal.sh host
python3 tests/check-packages.py host
```

这些测试覆盖 C 回调 ABI、[寄存器常量](docs/pac.md)、模拟外设和服务行为。
完整的检查范围见 [CI 说明](docs/ci.md)，Xtensa 和 QEMU 的测试步骤见[目标端测试指南](docs/standalone.md#run-the-regression-suite)。
电气特性和时序需要在真机上单独测量。

## 相关仓库

[esp-pacs](https://github.com/esp-blood/esp-pacs) 生成本仓库收录的寄存器快照。
[esp-idf](https://github.com/esp-blood/esp-idf) 将 [Blood 静态库](docs/build.md)接入 ESP-IDF 组件。
运行串口示例无需下载这两个仓库。

提交更改前请阅读[贡献指南](CONTRIBUTING.md)和[许可清单](docs/licensing.md)。
