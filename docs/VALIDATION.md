# Validation · 验证记录

**Reference build / 参考版本**　Otto Cam 0902 · Otto Connect 0.9.3

| Scenario / 场景 | Evidence / 结果 |
| --- | --- |
| Live ChatGPT voice / 官网实机 | Windows Chrome, USB disconnected, battery power. User confirmed speech input, robot playback, mouth movement and interruption. 拔线后实测收音、机器人出声、口型与打断。 |
| Pairing / 配对 | Matching six digits, approval from the paired phone, both counters increasing. Last IP filled in when reopening. 手机确认后收发帧增长，重开自动填 IP。 |
| Wi-Fi / 家庭网络 | Stored network rejoined. Setup hotspot remained off. Remembered networks use station-only boot. 自动回连，开机未开启热点。 |
| Source build / 源码构建 | Clean sketch compiled on Windows with Arduino ESP32 3.3.7. Application length 1,577,984 bytes on this toolchain. 独立整理的源码通过编译，未将重编译产物刷入实机。 |
| Browser simulations / 浏览器模拟 | Two mock origins in isolated Chromium. Permission prompts, refusal, approval, IP recall and clearing, cancellation, bad acknowledgement, mute, playback, microphone and cleanup. 模拟权限、取消、错误确认、收发与清理。 |
| UI / 网页 | Chinese and English controls at 390, 320 and 1366 pixel widths across the test cases. 已覆盖手机和桌面布局。 |
| Native tests / 主机模拟 | C++ firmware handler and Web Crypto over local pipes, timeouts, stale consent, offline vision and station transitions. 本地验证配对、授权过期、视觉和联网状态切换。 |

Earlier development sessions saw intermittent LAN reachability across different clients. A successful session does not establish long-term reliability. No claims for a second live service, macOS, Edge, mobile call routing, simultaneous vision or motor activity during plugin calls, unattended use, store review or product certification.

较早版本曾出现不同终端同网访问不稳定。单次成功不能证明长时间稳定。其他真实服务、macOS、Edge、移动端通话路由、插件通话时同时运行视觉或动作、无人值守、商店审核和商业认证均未验收。
