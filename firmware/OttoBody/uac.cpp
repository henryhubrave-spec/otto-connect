#ifndef OTTO_WIFI
#include <Arduino.h>
#include <USB.h>
#include <esp32-hal-tinyusb.h>
#include <device/usbd_pvt.h>
#include <atomic>
#include <cstring>
#include "audio_core.h"
#include "sound.h"
#include "link.h"
#include "local_link.h"
#include "control_usb.h"

#if ARDUINO_USB_MODE || ARDUINO_USB_CDC_ON_BOOT || ARDUINO_USB_MSC_ON_BOOT || ARDUINO_USB_DFU_ON_BOOT
#error "Use USB OTG with no boot-time CDC, MSC or DFU"
#endif

// Arduino ESP32 3.3.7 has the custom class hook, but no compiled-in UAC driver.
// One full-speed UAC1 function. Stereo host playback and mono capture use a
// single 48 kHz rate. The board remains mono 16 kHz in both directions.
namespace {
constexpr uint8_t spk = 0x01, mic = 0x81;
constexpr uint16_t outBytes = 192, inBytes = 96;
constexpr uint16_t controlBytes = 71;
constexpr uint16_t asBytes = 52;
constexpr uint8_t descriptors[] = {
    8, 11, 0, 3, 1, 0, 0, 0,                            // IAD
    9, 4, 0, 0, 0, 1, 1, 0, 0,                         // AudioControl
    10, 0x24, 1, 0, 1, controlBytes, 0, 2, 1, 2,
    12, 0x24, 2, 1, 1, 1, 0, 2, 3, 0, 0, 0,           // 1: stereo USB input, L/R
    10, 0x24, 6, 5, 1, 1, 3, 0, 0, 0,                 // 5: master mute + volume
    9, 0x24, 3, 2, 1, 3, 0, 5, 0,                     // 2: speaker
    12, 0x24, 2, 3, 1, 2, 0, 1, 0, 0, 0, 0,           // 3: microphone
    9, 0x24, 6, 6, 3, 1, 1, 0, 0,                     // 6: host mute
    9, 0x24, 3, 4, 1, 1, 0, 6, 0,                     // 4: mono USB output

    9, 4, 1, 0, 0, 1, 2, 0, 0,                         // AS 1 silent
    9, 4, 1, 1, 1, 1, 2, 0, 0,                         // AS 1 active
    7, 0x24, 1, 1, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xbb, 0,
    9, 5, spk, 0x09, outBytes, 0, 1, 0, 0,             // adaptive OUT
    7, 0x25, 1, 0, 0, 0, 0,

    9, 4, 2, 0, 0, 1, 2, 0, 0,                         // AS 2 silent
    9, 4, 2, 1, 1, 1, 2, 0, 0,                         // AS 2 active
    7, 0x24, 1, 4, 1, 1, 0,
    11, 0x24, 2, 1, 1, 2, 16, 1, 0x80, 0xbb, 0,
    9, 5, mic, 0x0d, inBytes, 0, 1, 0, 0,             // synchronous IN
    7, 0x25, 1, 0, 0, 0, 0,
};
static_assert(sizeof(descriptors) == 8 + 9 + controlBytes + 2 * asBytes);
static_assert(outBytes == 2 * inBytes && inBytes == otto::kUsbSamples * otto::kRatio * 2);
uint16_t loadDescriptors(uint8_t *dst, uint8_t *itf) {
    if (*itf != 0 || tinyusb_get_free_duplex_endpoint() != 1) return 0;
    memcpy(dst, descriptors, sizeof(descriptors));
    if (tinyusb_get_free_in_endpoint() != 2) return 0;
    memcpy(dst + sizeof(descriptors), bodyusb::interfaceDescriptor, sizeof(bodyusb::interfaceDescriptor));
    *itf += 4;
    return sizeof(descriptors) + sizeof(bodyusb::interfaceDescriptor);
}

// -60..0 dB relative to the product's capped full-scale setting (0.5).
constexpr int32_t gainTable[] = {
    16, 18, 21, 23, 26, 29, 33, 37, 41, 46, 52, 58,
    65, 73, 82, 92, 103, 116, 130, 146, 164, 184, 206, 231,
    260, 291, 327, 367, 412, 462, 518, 581, 652, 732, 821, 921,
    1034, 1160, 1301, 1460, 1638, 1838, 2063, 2314, 2597, 2914, 3269, 3668,
    4115, 4618, 5181, 5813, 6523, 7318, 8211, 9213, 10338, 11599, 13014, 14602,
    16384
};
constexpr int16_t bootVolume = -6 * 256;
uint8_t alternate[3]{};
const tusb_desc_endpoint_t *endpoints[3]{};
alignas(4) int16_t playbackPacket[outBytes / 2]{};
alignas(4) int16_t capturePacket[inBytes / 2]{};
alignas(4) uint8_t controlData[4]{};
otto::UsbPlayback downsample;
otto::UsbCapture upsample;
std::atomic<int16_t> volume{bootVolume};
std::atomic<bool> usbInUse{false},wire{false};
std::atomic<bool> speakerMuted{false};
std::atomic<bool> hostMuted{false};
std::atomic<bool> recording{false};
std::atomic<uint32_t> lastRead{0};
bool started = false;

void resetAudio(uint8_t) {
    memset(alternate, 0, sizeof(alternate));
    memset(playbackPacket, 0, sizeof(playbackPacket));
    memset(capturePacket, 0, sizeof(capturePacket));
    downsample.reset();
    upsample.reset();
    speakerMuted = false;
    volume = bootVolume;
    wire=false;usbInUse=false;
    hostMuted = recording = false;
    linkDisconnected();
}

void initAudio() { resetAudio(0); }

uint16_t openAudio(uint8_t port, const tusb_desc_interface_t *itf, uint16_t len) {
    constexpr uint16_t span = sizeof(descriptors) - 8;
    if (len < span || itf->bInterfaceNumber != 0 || itf->bInterfaceClass != TUSB_CLASS_AUDIO ||
        itf->bInterfaceSubClass != 1) return 0;
    const uint8_t *raw = reinterpret_cast<const uint8_t *>(itf);
    for (uint8_t i = 1; i <= 2; ++i) {
        endpoints[i] = reinterpret_cast<const tusb_desc_endpoint_t *>(raw + 9 + controlBytes + i * asBytes - 16);
        if (endpoints[i]->bEndpointAddress != (i == 1 ? spk : mic) ||
            !usbd_edpt_iso_alloc(port, endpoints[i]->bEndpointAddress, i == 1 ? outBytes : inBytes)) return 0;
    }
    return span;
}

bool queueFrame(uint8_t port, uint8_t stream) {
    if (stream == 1)
        return usbd_edpt_xfer(port, spk, reinterpret_cast<uint8_t *>(playbackPacket), outBytes, false);

    int16_t narrow[otto::kUsbSamples];
    if (!wire && !hostMuted && soundRead(narrow, otto::kUsbSamples)) {
        upsample.convert(narrow, capturePacket);
    } else {
        // No previous samples or filter tail are allowed into a muted packet.
        upsample.reset();
        memset(capturePacket, 0, sizeof(capturePacket));
    }
    return usbd_edpt_xfer(port, mic, reinterpret_cast<uint8_t *>(capturePacket), inBytes, false);
}

void applyStreams() {
    usbInUse=alternate[1] || alternate[2];
    if(usbInUse && wire.exchange(false))linkRequireMute();
    if(wire)return;
    soundStreams(alternate[1] && !speakerMuted, alternate[2] && !hostMuted);
    recording = alternate[2] != 0;
}

bool setStream(uint8_t port, uint8_t stream, uint8_t alt) {
    if (alt && !usbd_edpt_iso_activate(port, endpoints[stream])) return false;
    if (stream == 1) {
        downsample.reset();
        memset(playbackPacket, 0, sizeof(playbackPacket));
    } else {
        if (alternate[2] && !alt) linkRequireMute();
        upsample.reset();
        memset(capturePacket, 0, sizeof(capturePacket));
        lastRead = millis();
    }
    alternate[stream] = alt;
    applyStreams();
    // DWC2 ISO endpoints use alloc + activate instead of open + close.
    if (!alt || queueFrame(port, stream)) return true;
    setStream(port, stream, 0);
    return false;
}

bool feature(uint8_t port, uint8_t stage, const tusb_control_request_t *r) {
    const bool input = r->wIndex == 0x0600;
    if (!input && r->wIndex != 0x0500) return false;
    const bool mute = r->wValue == 0x0100;
    if (!mute && (input || r->wValue != 0x0200)) return false;
    if (r->wLength != (mute ? 1 : 2)) return false;
    if (r->bmRequestType == 0xA1) {
        if (stage != CONTROL_STAGE_SETUP) return true;
        int16_t value = 0;
        switch (r->bRequest) {
            case 0x81: value = mute ? (input ? hostMuted.load() : speakerMuted.load()) : volume.load(); break;
            case 0x82: if (mute) return false; value = -60 * 256; break;
            case 0x83: if (mute) return false; break;
            case 0x84: if (mute) return false; value = 256; break;
            default: return false;
        }
        controlData[0] = uint8_t(value);
        controlData[1] = uint8_t(uint16_t(value) >> 8);
        return tud_control_xfer(port, r, controlData, r->wLength);
    }
    if (r->bmRequestType != 0x21 || r->bRequest != 0x01) return false;
    if (stage == CONTROL_STAGE_SETUP) {
        memset(controlData, 0, sizeof(controlData));
        return tud_control_xfer(port, r, controlData, r->wLength);
    }
    if (stage != CONTROL_STAGE_DATA) return true;
    if (mute) {
        if (controlData[0] > 1) return false;
        if (input) {
            hostMuted = controlData[0] != 0;
            upsample.reset();
            if (hostMuted) {
                linkRequireMute();
                memset(capturePacket, 0, sizeof(capturePacket));
            }
        } else {
            speakerMuted = controlData[0] != 0;
            downsample.reset();
        }
        applyStreams();
    } else {
        int v = int16_t(uint16_t(controlData[0]) | (uint16_t(controlData[1]) << 8));
        v = v < -60 * 256 ? -60 * 256 : (v > 0 ? 0 : v);
        volume = int16_t(((v - 128) / 256) * 256);
    }
    return true;
}

bool control(uint8_t port, uint8_t stage, const tusb_control_request_t *req) {
    if (req->bmRequestType == 0x21 || req->bmRequestType == 0xA1)
        return feature(port, stage, req);
    if (stage != CONTROL_STAGE_SETUP) return true;
    if (req->wIndex > 2) return false;
    auto stream = static_cast<uint8_t>(req->wIndex);
    if (req->bmRequestType == 0x81 && req->bRequest == TUSB_REQ_GET_INTERFACE &&
        req->wValue == 0 && req->wLength == 1)
        return tud_control_xfer(port, req, &alternate[stream], 1);
    if (req->bmRequestType != 0x01 || req->bRequest != TUSB_REQ_SET_INTERFACE ||
        req->wLength || req->wValue > 1 || (!stream && req->wValue)) return false;
    if (stream && !setStream(port, stream, req->wValue)) return false;
    return tud_control_status(port, req);
}

bool transfer(uint8_t port, uint8_t ep, xfer_result_t result, uint32_t count) {
    if (ep != mic && ep != spk) return false;
    uint8_t stream = ep == mic ? 2 : 1;
    if (!alternate[stream]) return true;
    if (ep == spk && !speakerMuted && !wire) {
        int16_t narrow[otto::kUsbSamples]{};
        if (result == XFER_RESULT_SUCCESS && count == outBytes)
            downsample.convert(playbackPacket, narrow, gainTable[60 + volume / 256]);
        else
            downsample.reset();
        soundPlay(narrow, otto::kUsbSamples);
    }
    if (ep == mic && result == XFER_RESULT_SUCCESS && count == inBytes)
        lastRead = millis();
    if (queueFrame(port, stream)) return true;
    setStream(port, stream, 0);
    return false;
}

const usbd_class_driver_t driver = {
    "Otto UAC1", initAudio, nullptr, resetAudio, openAudio, control, transfer, nullptr, nullptr
};
}

extern "C" const usbd_class_driver_t *usbd_app_driver_get_cb(uint8_t *count) {
    *count = 1;
    return &driver;
}

void linkBegin() {
    char serial[24];
    snprintf(serial, sizeof(serial), "Otto%012llX", (unsigned long long) ESP.getEfuseMac());
    USB.serialNumber(serial);
    USB.productName("Otto Voice");
    USB.manufacturerName("Otto");
#ifdef OTTO_USB_VID
    USB.VID(OTTO_USB_VID);
    USB.PID(OTTO_USB_PID);
#endif
    USB.firmwareVersion(0x0902);
    USB.usbAttributes(0);
    USB.usbPower(500);
    USB.onEvent(ARDUINO_USB_SUSPEND_EVENT, [](void *, esp_event_base_t, int32_t, void *) {
        linkRequireMute();
    });
    if (tinyusb_enable_interface(USB_INTERFACE_CUSTOM, sizeof(descriptors) + sizeof(bodyusb::interfaceDescriptor), loadDescriptors) == ESP_OK)
        started = USB.begin();
}

bool usbBusy(){return usbInUse.load();}
int deviceDb(){return volume.load()/256;}
void deviceLevel(int db){if(db>=-60 && db<=0)volume=int16_t(db*256);}
int localGain(){return speakerMuted?0:gainTable[60+deviceDb()];}
bool netAudioActive(){return wire.load();}
bool netAudioBegin(){
    if(usbBusy()||hostMuted||wire.exchange(true))return false;
    soundMute(true);soundStreams(true,true);
    if(usbBusy()||hostMuted){wire=false;linkRequireMute();applyStreams();return false;}
    return true;
}
void netAudioStop(){
    if(wire.exchange(false)){
        linkRequireMute();
        if(!usbBusy())soundStreams(false,false);
    }
}
bool linkReady() { return started && tud_mounted() && !tud_suspended(); }
bool linkListening() { return recording && !hostMuted && millis() - lastRead.load() < 200; }
bool linkHostMuted() { return hostMuted.load(); }
#endif
