// SPDX-License-Identifier: MIT
#pragma once
#include "Control.hpp"

namespace blue {
// Driven by the resident network task under the settings mutex, in monotonic milliseconds.
// Never block AP use waiting for DHCP, and keep retries infrequent when away.
class Connection {
  public:
    void reset() { phase_=Phase::Apply; }
    template<class Radio> void poll(Settings& s, Radio& radio, uint32_t now,
                                    Issue event=Issue::None, bool associated=false) {
        if (phase_==Phase::Apply) {
            s.issue=Issue::None;
            s.ip[0]=0;
            if (!s.wlan) {
                if (!radio.configure(Home{})) { failed(s,now); return; }
                s.link=Link::Off; phase_=Phase::Idle; return;
            }
            if (!radio.configure(s.home)) { failed(s,now); return; }
            if (!s.home.ssid[0]) { s.link=Link::Off; phase_=Phase::Idle; return; }
            if (!radio.connect()) { failed(s,now); return; }
            since_=now;
            s.link=Link::Connecting;
            phase_=Phase::Waiting;
            return;
        }
        if (phase_==Phase::Idle) return;
        if (phase_==Phase::Cooling) {
            if (now-since_>=60000) reset();
            return;
        }
        if (radio.address(s.home,s.ip)) {
            phase_=Phase::Online;
            s.issue=Issue::None;
            s.link=Link::Connected;
            return;
        }
        s.ip[0]=0;
        if (phase_==Phase::Online) {
            s.link=Link::Connecting;
            reset();
        } else if (event!=Issue::None && !associated) {
            failed(s,now,event);
        } else if (now-since_>=20000) {
            radio.disconnect();
            failed(s,now,associated?Issue::Dhcp:Issue::Timeout);
        }
    }
  private:
    enum class Phase { Apply, Idle, Waiting, Online, Cooling };
    Phase phase_=Phase::Apply;
    uint32_t since_=0;
    void failed(Settings& s,uint32_t now,Issue issue=Issue::Driver) {
        s.issue=issue;
        s.link=Link::Failed; s.ip[0]=0;
        since_=now; phase_=Phase::Cooling;
    }
};
} // namespace blue
