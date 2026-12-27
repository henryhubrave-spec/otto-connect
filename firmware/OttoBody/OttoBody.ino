// Otto Cam as a sound device. No assistant, wake word, account or history on the board.
#include <Arduino.h>
#include <atomic>
#include "face.h"
#include "sound.h"
#include "link.h"
#include "control_board.h"
#include "startup.h"
#include "local_link.h"

// Do not erase the course firmware's NVS if a different SDK version wrote it.
extern "C" int __wrap_nvs_flash_init(void) { return 0; }

namespace {
std::atomic<bool> requireMute{true};
bool muted = true, displayReady = false;
constexpr int button = 0;
}

void linkRequireMute() {
    soundMute(true);
    requireMute = true;
    bodyEmergency();
}

void linkDisconnected() {
    soundStreams(false, false);
    linkRequireMute();
}

void setup() {
    pinMode(button, INPUT_PULLUP);
    displayReady = faceBegin();
    soundBegin();
    linkBegin();
    deskStart();
}

void loop() {
    static bool raw = false, down = false, released = false, wasLive = false;
    static uint32_t changed = 0, drawn = 0, armedAt = 0;
    const uint32_t now = millis();
    netAudioTick();
    const bool online = linkReady() || deskOnline();
    const bool hostMute = linkHostMuted();
    const bool streaming = online && (netAudioActive() || linkListening());
    const uint8_t fault = soundFault();
    checkStartup(linkReady() && displayReady && !fault, now);
    const bool blocked = !online || !displayReady || hostMute || fault;
    soundPause(!online);
    if (requireMute.exchange(false) || blocked || (wasLive && !streaming) ||
        (!muted && !streaming && now - armedAt >= 15000)) {
        muted = true;
        soundMute(true);
        released = false;
    }
    wasLive = streaming;
    static otto::Mouth mouth;
    bool refresh=now-drawn>=28;
    if(refresh) {
        mouth=soundMouth(now);
        ottoctl::playback={now,mouth.talking(),uint8_t(mouth.accent)};
    }
    bool pressed = digitalRead(button) == LOW;
    const bool consumed = bodyService(now, !blocked, muted, streaming, pressed, hostMute, fault);
    if (consumed) {
        released = false;
        down = true;
        raw = pressed;
        changed = now;
    }
    if (pressed != raw) {
        raw = pressed;
        changed = now;
    }
    if (!consumed && now - changed >= 32) {
        if (!pressed && !blocked) released = true;
        if (pressed && !down && released && !blocked) {
            muted = !muted;
            soundMute(muted);
            if (!muted) armedAt = now;
            // A reset or suspend during the button event always wins.
            if (requireMute.load()) {
                soundMute(true);
                muted = true;
            }
        }
        down = pressed;
    }
    if (refresh) {
        drawn = now;
        faceTick(online, muted, streaming && !muted, mouth, hostMute, fault);
    }
    delay(3);
}
