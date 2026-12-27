# Contributing · 参与贡献

1. Start with a focused issue or pull request. Include firmware revision, extension version, browser and OS. Use synthetic examples only.
2. Keep both languages in sync. Add tests for consent, cancellation and cleanup when changing pairing or audio.
3. Run `python tools/check.py` and the relevant [build and test commands](docs/BUILD.md). State which results used hardware and which were simulated.
4. Keep device-specific data, credentials, generated firmware and third-party bundles out of commits. Read the [security guidance](SECURITY.md) first.

## 中文

1. 每个议题或改动聚焦一个问题，附固件、插件、浏览器和系统版本。只使用模拟数据。
2. 同步更新中英文说明。修改配对和音频时需覆盖授权、取消和清理测试。
3. 运行 `python tools/check.py` 和对应的[构建与测试](docs/BUILD.md)，注明实机结果和模拟结果。
4. 提交前阅读[安全说明](SECURITY.md)。设备数据、凭据、生成固件和第三方整包不得提交。
