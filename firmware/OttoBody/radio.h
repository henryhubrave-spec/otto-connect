#pragma once
#include <stdint.h>
unsigned radioStatus();
bool radioBegin(unsigned ip);
void radioStop();
void radioTick();
bool radioLine(char*,char*);
bool requestedAudioKey(uint8_t *out);
void requestAudioKey();
