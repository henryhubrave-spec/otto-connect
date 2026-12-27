# Build and test · 构建与测试

[English quick start](../README.md) · [中文入门](../README.zh-CN.md)

## Hardware · 硬件

This sketch targets one Otto Cam wiring and flash layout. Check your board before porting. The original measurements and calibration of any particular robot do not carry over to yours.

本工程针对一种 Otto Cam 接线和分区。移植前请核对板型，舵机零位和行程需按每台机器重新验证。

| Part / 组件 | Reference / 参考配置 |
| --- | --- |
| MCU | ESP32-S3, 16 MiB flash, 8 MiB OPI PSRAM, native USB |
| Display / 屏幕 | ST7789 240 × 240 · MOSI 45, CLK 48, DC 47, RST 1, BL 38 |
| Camera / 摄像头 | GC2145 · 800 × 600 RGB565 · [pin map / 引脚](../firmware/OttoBody/vision.cpp) |
| I²S | WS 40, BCLK 42, DIN 41, DOUT 39 |
| Arms, hips, ankles / 手臂、髋、踝 | left / right GPIO 4/7, 5/43, 6/44 |
| Buttons / 按键 | A = power / 电源, B = BOOT / GPIO 0 |

**Compile only.** Do not use a generic upload recipe. The application depends on [this partition layout](../firmware/OttoBody/partitions.csv) and reserves two configuration sectors at `0x10000` and `0x11000`. A deployment process must check the bootloader, slot selection, partition table, free configuration sectors and rollback path. Keep a complete verified private backup of that specific device. The reference unit was upgraded through its existing OTA slot. The generated application is not a factory image.

**只编译，不自动刷机。** 请勿直接点击通用上传按钮。配置使用 `0x10000` 和 `0x11000` 两个扇区。任何写入前都需核对引导程序、启动槽、分区、配置区可用性和回滚路径，整片备份必须和该设备核对并保密。参考样机使用原有 OTA 分区升级。编译出的应用不能当作全片镜像写入。

## Build · 编译

Use Python 3.11+ and Arduino CLI with `esp32:esp32@3.3.7` including ESP32-S3 tools. Run from the repository root. The model is retrieved only with the explicit fetch flag, from the [pinned upstream revision](../THIRD_PARTY.md). Its length and SHA-256 are checked before use.

使用 Python 3.11 以上版本和 Arduino CLI，配置好乐鑫板卡索引及 ESP32-S3 工具。从仓库根目录运行。只有显式使用下载选项才会获取指定版本的模型，脚本会核对长度和 SHA-256。

```sh
arduino-cli core install esp32:esp32@3.3.7
python tools/build.py --fetch-model --check-assets
python tools/build.py --fetch-model
```

For offline builds, supply the upstream model locally. To select a specific CLI or its configuration add `--cli` or `--config`. The script stages a temporary sketch, checks the compiled partition table and writes only an application file into `.build/`. Use a short workspace path without spaces on Windows.

离线时可使用以下命令指定本地模型。用 `--cli` 和 `--config` 可指定工具和配置。临时工程在编译结束后清理，脚本核对分区，应用输出在 `.build/`。Windows 下建议使用不含空格的短路径。

```sh
python tools/build.py --model /path/to/facefinder
```

## Tests · 测试

Use Node.js 22.12+ for the extension tests. Playwright runs in a temporary browser profile with simulated sites, synthetic audio and no personal account. The harness uses Playwright internals, so keep the version pinned. Node 24 was used for Windows verification.

插件测试使用 Node.js 22.12 以上版本，Windows 实测使用 Node 24。Playwright 测试通过临时浏览器配置、模拟网页和合成音频运行，不需要个人账号。测试依赖固定版本的内部接口。

```sh
python tools/check.py
npm install --no-save --no-package-lock playwright@1.62.1
npx playwright install chromium
node tests/connect_browser.cjs
node tests/connect_browser.cjs --second
node tests/home_web.cjs --chrome
```

The last command expects local Google Chrome. For host-side C++ tests use Linux, a C++17 compiler and mbedTLS 2.28 development files. Run the following from the repository root. No robot is needed.

最后一条命令使用本机 Chrome。以下主机侧测试使用 Linux、C++17 编译器及 mbedTLS 2.28 开发文件，无需连接机身。

```sh
mkdir -p .build
g++ -std=c++17 tests/station_mode.cpp -o .build/station
.build/station
g++ -std=c++17 tests/local_sim.cpp -o .build/vision
.build/vision /path/to/facefinder
g++ -std=c++17 tests/pair10.cpp -lmbedcrypto -o .build/pair
node tests/pair10.cjs .build/pair
g++ -std=c++17 tests/transport9.cpp -lmbedcrypto -o .build/transport
node tests/transport9.cjs | .build/transport
```
