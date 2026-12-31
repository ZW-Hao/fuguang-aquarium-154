// SPDX-License-Identifier: MIT
#include "Blue.hpp"
#include "Tint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <limits>
#include <vector>

#define CHECK(e) do { if (!(e)) {std::fprintf(stderr,"Line %d: %s\n",__LINE__,#e); std::exit(1);} } while(false)
namespace {
using Frame = std::vector<uint16_t>;
constexpr int pixels = 240 * 240;
static_assert(blue::Blue::side == 240);

void spectrum() {
    blue::Tint tint;
    // Reference in continuous sRGB, factored as luma + chroma, then
    // independently quantized to panel channels. Fixed-point ties may
    // round to either neighbor. Check all 23,592,960 input combinations.
    int ties = 0;
    Frame frame(pixels);
    for (int h = 0; h < 360; ++h) {
        const double radians = h * std::acos(-1.) / 180.;
        const double c = std::cos(radians), s = std::sin(radians);
        for (int base : {0,pixels}) {
            const int count = std::min(pixels,65536-base);
            for (int i=0; i<pixels; ++i) frame[i] = uint16_t(base+i);
            tint.apply(frame.data(),h);
            for (int i=0; i<count; ++i) {
                const int p = i + base, q = frame[i];
                if (!h || !p || p==65535) CHECK(q==p);
                const double r=(p>>11)/31., g=((p>>5)&63)/63., b=(p&31)/31.;
                const double l=.213*r + .715*g + .072*b;
                const auto compare=[&](double value, int level, int actual) {
                    value = std::clamp(value,0.,1.) * level;
                    CHECK(std::abs(actual-value) <= .500016);
                    if (int(value+.5)!=actual) ++ties;
                };
                compare(l+c*(r-l)+s*(b-l),31,q>>11);
                compare(l+c*(g-l)+s*(.143*(r-g)+.283*(g-b)),63,(q>>5)&63);
                compare(l+c*(b-l)+s*(l-r),31,q&31);
            }
        }
    }
    std::printf("PASS 360 x 65536 RGB565 vs CSS hue rotation, %d channel rounding ties; black, white and hue 0 exact\n",ties);
}

using Bank = std::vector<uint8_t>;
bool readBank(const void* context, uint32_t off, void* dst, size_t n) {
    const auto& bank=*static_cast<const Bank*>(context);
    if (off>bank.size() || n>bank.size()-off) return false;
    std::memcpy(dst,bank.data()+off,n);
    return true;
}

// The in-place path writes into the previous tinted frame, as on the LCD.
// Compare against a second, untinted run at every frame, including time wrap.
void live(const char* filename) {
    std::ifstream input(filename,std::ios::binary | std::ios::ate);
    CHECK(input && input.tellg()>0 && input.tellg()<16*1024*1024);
    Bank bank(size_t(input.tellg()));
    input.seekg(0);
    CHECK(input.read(reinterpret_cast<char*>(bank.data()),bank.size()));
    auto fish=std::make_unique<blue::Blue>();
    auto baseline=std::make_unique<blue::Blue>();
    constexpr uint32_t start=UINT32_MAX-7500u;
    CHECK(fish->open(readBank,&bank,uint32_t(bank.size()),start,229556));
    CHECK(baseline->open(readBank,&bank,uint32_t(bank.size()),0,229556));
    Frame inPlace(pixels), original(pixels), expected(pixels);
    blue::Tint tint;
    tint.apply(nullptr,90);
    auto frame = [&](unsigned i, int hue) {
        CHECK(baseline->draw(original.data(),i*50u));
        CHECK(fish->draw(inPlace.data(),start+i*50u));
        CHECK(original==inPlace);
        tint.apply(inPlace.data(),hue);
        expected=original;
        blue::Tint fresh;
        fresh.apply(expected.data(),hue);
        CHECK(expected==inPlace);
        int lit=0;
        for (int k=0; k<pixels; ++k) {
            if (!original[k]) CHECK(inPlace[k]==0);
            lit+=inPlace[k]!=0;
        }
        CHECK(lit>200 && lit<pixels/4);
        if (hue<=0 || hue>=360) CHECK(original==inPlace);
        // With 5/6-bit quantization a one-degree shift can be invisible.
        if (hue>=2 && hue<=358) CHECK(original!=inPlace);
    };
    unsigned index=0;
    for (int h=0; h<360; ++h) frame(index++,h);
    for (int h : {0,45,45,0,315,180,0,90,-1,360,720,std::numeric_limits<int>::min(),
                  std::numeric_limits<int>::max(),90,0}) {
        for(int hold=0;hold<20;++hold) frame(index++,h);
    }
    std::printf("PASS %u moving frames, 360 hues, repeated switches, clean redraw, time wrap, "
                "exact restore, invalid values ignored, black background unchanged\n",index);
}
}

int main(int argc, char** argv) {
    CHECK(argc==2);
    spectrum();
    live(argv[1]);
}
