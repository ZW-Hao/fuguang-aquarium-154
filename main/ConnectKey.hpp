// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace blue {
// Active-low GPIO4. Ignore a key held through reset. Require stable release
// before accepting another press; no held-key repetition.
class ConnectKey {
    int stable_=0;
    bool down_=false, armed_=false;
public:
    bool sample(bool pressed) {
        if (pressed==down_) { stable_=0; return false; }
        if (++stable_<3) return false;
        stable_=0;
        down_=pressed;
        if (!pressed) armed_=true;
        return pressed && armed_;
    }
    ConnectKey() : down_(true) {}
};

struct Overlay {
    enum Mode { Hidden, Hotspot, Lan } mode=Hidden;
    uint32_t since=0;
    void tick(uint32_t ms,bool pressed,bool opened,bool connected) {
        if (opened || ms-since>=60000 || (mode==Lan && !connected)) mode=Hidden;
        if (pressed) {
            since=ms;
            if (mode==Hidden) mode=connected?Lan:Hotspot;
            else if (mode==Lan) mode=Hotspot;
            else mode=Hidden;
        }
    }
};
}
