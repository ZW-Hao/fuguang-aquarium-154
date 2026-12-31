// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace blue {
// Display task only. Wi-Fi starts after the first complete frame.
int loadHue();
void startPhone();
int liveHue();
void connectionOverlay(uint16_t* frame,uint32_t ms);
}
