#pragma once
#include <stdint.h>
#include <atomic>
#include <stddef.h>
struct LocalPoint{int x,y,w,people;uint32_t elapsed;};
void localCamera(bool on, uint32_t now,LocalPoint *p);
extern std::atomic<unsigned> localFrames, localFault;
extern std::atomic<bool> mirrorView;
struct DeskState {
    uint8_t report[32];
    int x,y,width,people;
    uint32_t scanTime;
    bool found;
};
void deskSnapshot(DeskState &s);
bool deskCommand(uint8_t op,uint8_t a,uint8_t b=0,uint8_t c=0);
void deskStart();
bool deskOnline();
void deskLine(char* top,char* bottom);
void netAudioTick();
bool netAudioActive();
bool usbBusy();
int deviceDb();
void deviceLevel(int db);
int localGain();
bool netAudioBegin();
void netAudioStop();
