#pragma once

#include <stdint.h>
#include "lip_sync.h"

// Enable only on Otto Cam with calibrated left/right hand servos on GPIO 4/7.
// No servo GPIOs are touched in the default build.
#ifndef OTTO_HANDS
#define OTTO_HANDS 0
#endif

bool faceBegin();
// The host and device mute indicators are independent of speaker articulation.
void faceTick(bool connected, bool muted, bool listening, const otto::Mouth &mouth,
              bool hostMute = false, uint8_t fault = 0);
