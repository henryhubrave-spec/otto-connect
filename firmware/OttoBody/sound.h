#pragma once

#include <stddef.h>
#include <stdint.h>
#include "lip_sync.h"

// Start once in setup(). Mute affects only the microphone, initially muted.
void soundBegin();
uint8_t soundFault();
void soundPause(bool pause);
void soundMute(bool muted);
// Run on the display task only. Playback, never microphone samples.
otto::Mouth soundMouth(uint32_t now);

// Transport task, PCM16 mono 16 kHz. Counts are samples, not bytes.
// Call soundStreams(false, false) on suspend, disconnect or transport switch.
void soundStreams(bool speakerOpen, bool micOpen);
void soundPlay(const int16_t *samples, size_t count);
// Muted reads return false and zero all samples, including a partial read.
bool soundRead(int16_t *samples, size_t count);
