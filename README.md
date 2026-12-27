# Otto Connect

**English** · [简体中文](README.zh-CN.md) · [Setup](docs/SETUP.md) · [Build & test](docs/BUILD.md) · [Field results](docs/VALIDATION.md)

Use an Otto Cam robot as the microphone, speaker and animated face for a voice conversation in a desktop browser. Open the site you already use, sign in there, then pair Otto with that tab over home Wi-Fi. The phone is a remote control.

**Firmware 0902 · Extension 0.9.3 · Hardware prototype · Apache-2.0**

| What works | How it works |
| --- | --- |
| Two-way voice | A Manifest V3 extension sends the selected tab’s output to Otto and routes the robot microphone to compatible voice requests. |
| Pairing | Compare the six digits on Otto and in the extension. Approve once on the phone. The extension remembers the last successful IP. |
| Expressions | Playback drives the mouth and eyes locally. The camera can track face position without identifying people. |
| Movement | Six outputs start locked. Test each joint separately on a supported robot before trying any motion. |
| Account continuity | Conversations, history and memory remain with the selected service. No service credentials or API key go into the firmware. |

## Quick start

For a robot **already running firmware 0902**, use [the setup guide](docs/SETUP.md). If you have a stock board, start with [hardware and build requirements](docs/BUILD.md). This source release has no universal flasher.

1. In desktop Chrome, open `chrome://extensions/`, turn on Developer mode and choose **Load unpacked**. Select [Otto-Connect](Otto-Connect).
2. Join Otto and the computer to the same trusted home network. Pair the phone at the IP shown on the robot. Select **Sound → Enable extension**.
3. Open a trusted HTTPS voice page with microphone permission. Click Otto Connect, check the domain, enter the robot IP on first use and connect.
4. Compare **CHECK** on the robot with the six digits in the extension. If they match, tap **Numbers match · connect** on the phone. Stop on any mismatch.
5. Wait for both frame counts to increase. Start Voice on the original page. Only tap **B** when the extension reports **Voice input routed**. Tap B again to mute, end the call, then stop the extension.

## Compatibility

A battery-powered Otto completed a live ChatGPT web voice call on Windows Chrome with the USB cable removed. Speech, playback, mouth animation and interruption were confirmed. Two simulated origins exercised the extension. Other live sites, macOS, Edge and mobile app audio routing remain unverified. The extension is not a system audio driver. [Test details](docs/VALIDATION.md)

## Inside the project

```mermaid
flowchart LR
  Site["Selected voice tab"] <-->|"Tab sound / mic track"| Ext["Otto Connect"]
  Ext <-->|"Encrypted audio on LAN"| Robot["Otto Cam"]
  Phone["Paired phone"] -->|"Controls over local HTTP"| Robot
  Robot --> Face["Mouth, gaze and expression"]
```

- [Extension](Otto-Connect) · [Firmware sketch](firmware/OttoBody) · [Bilingual control page](web/index.html)
- [Protocol and privacy](docs/ARCHITECTURE.md) · [Security guidance](SECURITY.md) · [Contributing](CONTRIBUTING.md)

Use only on a trusted LAN. The control page uses HTTP. Keep private device backups offline. All audio from the chosen tab can be routed to Otto. Your voice service handles calls under its own policies.

[Apache-2.0](LICENSE) covers original project material. See [NOTICE](NOTICE) and [third-party components](THIRD_PARTY.md). This is an independent community project.
