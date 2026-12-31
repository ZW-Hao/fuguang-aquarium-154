// SPDX-License-Identifier: MIT
#pragma once
#include "Control.hpp"
namespace blue {
// Only the short public fields required by the local picker leave the radio task.
struct NetworkList {
    struct Entry {
        char name[33]{};
        int8_t rssi=0;
        bool secure=false, supported=false;
    };
    static constexpr int limit=24;
    Entry items[limit]{};
    int count=0;
    void add(const char* name,int rssi,bool secure,bool supported,const char* own);
    bool encode(char* out,int capacity) const;
};

// All operations except the actual RF scan run under the shared settings lock.
// The controller has one worker and at most one scan, regardless of phone count.
class Nearby {
  public:
    static constexpr int bytes=3328;
    Reply request(const Settings&,const char* payload,size_t size,uint32_t now,char* response);
    bool pending() const {return mode==Mode::Scanning;}
    void finish(bool ok,const NetworkList& results,uint32_t now) {
        if (!pending()) return;
        mode=ok?Mode::Ready:Mode::Failed;
        if (ok) found=results;
        completed=now;
    }
    void expire(uint32_t now) {
        if ((mode==Mode::Ready || mode==Mode::Failed) && now-completed>=30000) {
            mode=Mode::Idle;
            found={};
        }
    }
  private:
    enum class Mode {Idle,Scanning,Ready,Failed};
    Mode mode=Mode::Idle;
    NetworkList found;
    uint32_t completed=0;
};
}
