#pragma once
#include <stdint.h>

// Only a vendor collection. No keyboard, mouse, audio emulation or raw PWM.
namespace bodyusb {
constexpr uint8_t reportDescriptor[] = {
    0x06, 0x35, 0xFF, 0x09, 0x01, 0xA1, 0x01,  // usage page FF35, collection 1
    0x15, 0, 0x26, 0xFF, 0, 0x75, 8,           // unsigned bytes
    0x95, 32, 0x09, 0x02, 0xB1, 0x02,          // 32-byte bidirectional feature
    0x95, 64, 0x09, 0x03, 0x81, 0x02, 0xC0    // opt-in camera fragments, never a key
};
constexpr uint8_t interfaceDescriptor[] = {
    9, 4, 3, 0, 1, 3, 0, 0, 0,
    9, 0x21, 0x11, 0x01, 0, 1, 0x22, uint8_t(sizeof(reportDescriptor)), 0,
    7, 5, 0x82, 3, 64, 0, 1
};
}
