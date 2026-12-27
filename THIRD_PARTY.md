# Third-party materials · 第三方材料

The [Apache-2.0 license](LICENSE) applies to original project material. Preserve upstream notices. This source distribution excludes third-party firmware images, proprietary course archives, SDKs, model weights and recordings.

自有内容采用 [Apache-2.0](LICENSE)，第三方材料保留原许可。本仓库不包含第三方固件镜像、原始课程压缩包、SDK、模型权重或录音。

| Component / 组件 | Origin and scope / 来源与范围 |
| --- | --- |
| Otto Cam course references / 课程参考 | Board wiring and layout reference. MIT notice from the course project preserved in [course-MIT.txt](LICENSES/course-MIT.txt). 保留原课程的 MIT 声明。 |
| pico facefinder / 检测模型 | [Upstream model](https://github.com/nenadmarkus/pico/blob/7d550c78b2c31a4e1dfc5bcdfe9da013297b5cc8/rnt/cascades/facefinder) · [MIT](LICENSES/pico-MIT.txt) · N. Markuš et al., *Object Detection with Pixel Intensity Comparisons Organized in Decision Trees* (2013). Loaded separately for firmware builds. 编译时单独取得。 |
| Arduino-ESP32 3.3.7 | [Core project](https://github.com/espressif/arduino-esp32/tree/3.3.7). Installed separately with ESP-IDF components, USB, camera, mbedTLS and speech-processing libraries. 板卡包和组件由构建者自行安装。 |
| Test tools / 测试工具 | Node.js, Playwright, Chromium, Python, Arduino CLI, C++ compiler and mbedTLS development files are external tools. 依赖工具不随仓库分发。 |

Pinned detector SHA-256 / 模型校验值

```text
d8014993e7298c7b1865d1f8b855d6dbf4ec5c808bf879e2091ab6837abf90cd
```

Before distributing a compiled product, review the licenses of the actual linked components and any applicable hardware or brand permissions. The repository license covers neither third-party services nor their brands.

如需发行编译后的产品，请核对实际链接组件的条款及硬件、商标授权。仓库许可不涵盖第三方服务或其品牌。
