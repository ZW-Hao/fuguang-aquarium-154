// SPDX-License-Identifier: MIT
#include "Pair.hpp"
#include "Link.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <array>
using namespace blue;

struct Radio {
    int configured=0, attempts=0, stops=0;
    bool applyOK=true,startOK=true,online=false;
    bool configure(const Home& h) {
        ++configured;
        if (!h.ssid[0]) online=false;
        return applyOK;
    }
    bool connect() { ++attempts; return startOK; }
    void disconnect() { ++stops; }
    bool address(const Home&,char* dest) {
        if (online) strcpy(dest,"192.0.2.15");
        return online;
    }
};
int main(int argc,char** argv) {
    Pair p;
    assert(!strcmp(hotspotKey,"fuguang1"));
    assert(!p.prepare(nullptr) && !p.prepare("X"));
    assert(p.prepare("FUGUANG-154A"));
    constexpr int size=240, inset=12, scale=4;
    std::array<uint16_t,size*size> f{};
    const auto view=[&](int index) {
        for (int y=0;y<size;++y) for (int x=0;x<size;++x)
            if (x<inset || x>=size-inset || y<inset || y>=size-inset) assert(!f[size*y+x]);
        if (argc<=index) return;
        auto* out=fopen(argv[index],"wb"); assert(out);
        fprintf(out,"P6\n%d %d\n255\n",size,size);
        for (auto a : f) {
            fputc((a>>11)*255/31,out); fputc(((a>>5)&63)*255/63,out); fputc((a&31)*255/31,out);
        }
        assert(!fclose(out));
    };
    f.fill(0xffff);
    p.paint(f.data()); view(1);
    // Read the eight actual glyphs. The original uppercase-only font skipped
    // lowercase letters, leaving just the final digit on the KEY line.
    std::array<uint64_t,8> glyphs{};
    for (int i=0;i<8;i++) {
        for (int y=0;y<7;y++) for (int x=0;x<5;x++) {
            const int at=(195+2*y)*size+79+12*i+2*x;
            assert(f[at]==0 || f[at]==0xffff);
            assert(f[at]==f[at+1] && f[at]==f[at+size] && f[at]==f[at+size+1]);
            if (f[at]) glyphs[i]|=uint64_t{1}<<(5*y+x);
        }
        assert(glyphs[i]);
        for (int j=0;j<i;j++) assert((glyphs[i]==glyphs[j])==(hotspotKey[i]==hotspotKey[j]));
    }
    for (int i=1;i<=6;i++) assert(!(glyphs[i]&31)); // lowercase u, g, a and n
    for (int y=195;y<209;y++) for (int x=79+8*12;x<size-inset;x++) assert(!f[y*size+x]);
    puts("PASS fixed hotspot key, eight visible glyphs including lowercase, no stale suffix");
    const auto original=f;
    assert(!p.prepareLan(nullptr,nullptr) && !p.prepareLan("192.0.2.11",nullptr));
    for (auto ip:{"","-1.1.1.1","1.2.3.","1.2","1.2.3.4.5","1.2.3.256","1.2.03.4","host","127.0.0.1/x"})
        assert(!p.prepareLan(ip,"00010203"));
    constexpr const char *addr="192.168.254.253";
    constexpr const char *pin="00010203";
    assert(p.prepareLan(addr,pin));
    p.paintLan(f.data()); view(2);
    const auto first=f;
    assert(first!=original);
    constexpr int length=37*scale, left=size/2-length/2;
    for (int y=0;y<length;++y) for (int x=0;x<length;++x)
        if (x<4*scale || x>=length-4*scale || y<4*scale || y>=length-4*scale)
            assert(f[(inset+y)*size+x+left]==0xffff);
    assert(p.prepareLan(addr,pin));p.paintLan(f.data());assert(f==first);
    assert(p.prepareLan(addr,"98765432"));p.paintLan(f.data());assert(f!=first);
    assert(p.prepareLan("10.0.0.2","98765432"));p.paintLan(f.data());view(3);
    for (auto wrong:{"","1234567","123456789","0123456#","01 34567"}) {
        assert(!p.prepareLan(addr,wrong));
        p.paintLan(f.data());
        for(auto pixel:f) assert(!pixel);
    }
    p.paint(f.data()); assert(f==original);
    puts("PASS independent AP and LAN snapshots, quiet zone, IP/PIN change, invalidation");
    uint32_t t=0xfffff000;
    std::puts("PASS 216px pairing viewport");
    Settings s;
    Radio radio;
    Connection c;
    c.poll(s,radio,0); c.poll(s,radio,1000);
    assert(s.link==Link::Off && !radio.attempts);
    strcpy(s.home.ssid,"test");
    c.reset();
    c.poll(s,radio,t);
    assert(s.link==Link::Connecting && radio.attempts==1);
    c.poll(s,radio,t+19999);
    assert(s.link==Link::Connecting);
    c.poll(s,radio,t+20000);
    assert(s.link==Link::Failed && radio.stops==1);
    c.poll(s,radio,t+79999);
    assert(radio.attempts==1);
    c.poll(s,radio,t+80000);
    c.poll(s,radio,t+81000);
    assert(s.link==Link::Connecting && radio.attempts==2);
    radio.online=true;
    c.poll(s,radio,90000);
    assert(s.link==Link::Connected && !strcmp(s.ip,"192.0.2.15"));
    radio.online=false;
    c.poll(s,radio,91000);
    assert(s.link==Link::Connecting && !s.ip[0]);
    radio.startOK=false;
    c.poll(s,radio,92000);
    assert(s.link==Link::Failed && radio.attempts==3);
    radio.applyOK=false;c.reset();
    c.poll(s,radio,93000);
    assert(s.link==Link::Failed && radio.attempts==3);
    s.home={};radio.applyOK=true;c.reset();
    c.poll(s,radio,94000); c.poll(s,radio,200000);
    assert(s.link==Link::Off && !s.ip[0] && radio.attempts==3);
    strcpy(s.home.ssid,"saved");s.wlan=false;radio.online=true;
    c.reset(); c.poll(s,radio,1); c.poll(s,radio,80000);
    assert(!radio.online && radio.attempts==3 && s.link==Link::Off && !strcmp(s.home.ssid,"saved"));
    s.wlan=true; radio.startOK=true; c.reset(); c.poll(s,radio,80001);
    assert(radio.attempts==4 && s.link==Link::Connecting);
    std::puts("PASS STA state machine, offline, connect, DHCP timeout, 60s retry, drop, errors, forget");
}
