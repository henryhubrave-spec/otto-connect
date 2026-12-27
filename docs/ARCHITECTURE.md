# How it works · 工作原理

### Browser · 浏览器

[worker.js](../Otto-Connect/worker.js) opens a controller for the selected HTTPS tab. The panel checks the exact document, site origin and microphone permission. After explicit consent, [connect.js](../Otto-Connect/connect.js) captures tab output. [voice.js](../Otto-Connect/voice.js) adapts audio-only microphone requests in the top-level page. A local browser data channel transfers microphone samples. Navigation, revocation or stopping the panel ends routing. The website still controls accounts and conversations.

插件仅针对用户选定的 HTTPS 标签页。小窗核对文档、域名和麦克风权限。用户授权后捕获该标签的输出，并在网页顶层临时适配纯音频的麦克风请求。机身音频通过浏览器内部数据通道交给网页。导航、撤销授权或停止插件会结束接管。账号和聊天由原网站管理。

### Pairing · 配对

[link.js](../Otto-Connect/link.js) and [browser10.h](../firmware/OttoBody/browser10.h) exchange fresh public keys and random challenges. The six-digit comparison is derived locally. It is separate from the phone's login PIN. The phone approves a single attempt. Audio uses a WebSocket on the LAN with application-layer AES-GCM and independent directional keys derived using P-256 ECDH and HKDF-SHA-256. See [channel10.h](../firmware/OttoBody/channel10.h). The public key in the extension manifest fixes its extension ID. It grants no account access.

每次连接使用新的临时密钥和随机数，插件与机身各自计算六位核对数字。手机登录 PIN 与核对码用途不同。确认仅对当前尝试有效。音频经局域网 WebSocket 传输，在应用层使用 AES-GCM 双向独立密钥。插件清单中的公钥用于固定插件标识。它不提供账号访问权限。

### Device · 机身

Audio is mono PCM at 16 kHz with 160 samples per 10 ms frame. [The voice pipeline](../firmware/OttoBody/voice_pipeline.h) uses the playback reference for echo cancellation. [Lip sync](../firmware/OttoBody/lip_sync.h) and [face rendering](../firmware/OttoBody/face.cpp) use playback features. They do not parse the conversation. [Local detection](../firmware/OttoBody/detect.h) estimates face position. The extension path requires the camera to be off and joints locked.

机身以 16 kHz 单声道处理声音，每 10 毫秒一帧、每帧 160 个采样点。回声消除使用播放参考信号。口型和表情来自播放声音特征，无需读取对话文字。摄像头只在机身估计人脸位置。插件直连启动时要求镜头关闭、关节锁定。
