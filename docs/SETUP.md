# Otto Connect · Desktop browser pilot

[简体中文](SETUP.zh-CN.md) · [Home](../README.md)

Use a desktop Chromium browser and Otto Cam firmware 0902 with extension 0.9.3. This is an unpacked engineering build. Only load files from a source you trust.

A user completed a two-way voice call on ChatGPT in Windows Chrome without USB. They confirmed matching digits, speech playback, mouth animation and interruption. The phone was used for controls.

1. Extract the extension archive and keep its folder in place. Open `chrome://extensions/` or `edge://extensions/`, turn on Developer mode and select **Load unpacked**. Choose the **Otto-Connect** folder containing manifest.json. Pin the extension.
2. Connect Otto and the computer to the same trusted home network. If Wi-Fi has never been set up, join Otto’s hotspot. Use the setup page or [open it manually](http://192.168.57.1/). Pair with the six-digit PIN, choose a network and enter its password. Enable Remember if desired. The setup hotspot closes when Otto receives an IP. Return to home Wi-Fi and pair at the IP on the display to confirm saving.
3. Keep Otto muted with no call in progress. Turn off the camera and lock all joints. For a wireless test, use battery power and disconnect the USB data cable.
4. Go to a voice-enabled HTTPS page you trust. Check that microphone permission is granted for that site. Click the Otto toolbar icon. Check the origin printed in the controller. Keep the controller open. If it shows a pending or blocked permission, check the site settings and choose Recheck permission. Reopen the controller after a page reload.
5. On Otto’s home control page, choose **Sound → Enable extension**. Enter the IP on first use. Check the site, give consent and click **Connect this tab** within two minutes. Compare all six digits on Otto (CHECK) and in the extension. Only if they match, tap **Numbers match · connect** on the paired phone within 60 seconds. If anything differs, stop. No typing is needed for this comparison. The extension saves only the last paired IP locally. Edit it or click **Forget IP** at any time.
6. Wait for the two frame counters to advance. Start Voice on the selected website. Wait for **Voice input routed** before tapping B. If input is never routed, end the call. The site may be using another microphone.
7. Tap B again to mute, end Voice on the website, then stop the extension. To change services, close the controller and click the extension on the new tab.

## Recovery

With calls ended, camera off, joints locked and the robot muted, hold B for about five seconds **after normal startup** to restore the setup hotspot. Do not hold B while powering on. If the home IP changes, edit the IP in the extension. Use **Forget IP** to remove the local entry. The network settings on the device are managed separately. If the extension stops routing input, end the call before trying again.

The extension handles all audio from the selected tab. This includes sounds other than your call. It does not save the audio, credentials or chat text. The site handles your voice under its own terms. Device controls use local HTTP. Do not expose them to the internet. Only use your own devices on trusted networks.

Compatibility depends on the website using standard microphone requests in its top-level document and playing audio in the same tab. Embedded calls, combined camera requests and apps outside the desktop browser are outside this pilot. Check the [validation record](VALIDATION.md) before making platform or service claims.
