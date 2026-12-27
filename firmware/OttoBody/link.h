#pragma once

void linkBegin();
bool linkReady();
bool linkListening();
bool linkHostMuted();
void linkRequireMute();
// Every transport reset requires the owner to unmute again.
void linkDisconnected();
