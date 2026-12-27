#pragma once
#include <stdint.h>
#include "control_logic.h"

void bodyEmergency();
bool bodyService(uint32_t now, bool ok, bool muted, bool streaming, bool pressed, bool hostMute, uint8_t fault);
const ottoctl::View &bodyView();
