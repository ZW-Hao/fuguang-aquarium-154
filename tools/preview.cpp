// SPDX-License-Identifier: MIT
// Offline RGB24 pipe for preview.py. Each input selects the hue for one frame.
#include "Blue.hpp"
#include "Tint.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

namespace {
using Bank = std::vector<uint8_t>;
bool readBank(const void* ctx, uint32_t off, void* dst, size_t n) {
    const auto& bank=*static_cast<const Bank*>(ctx);
    if (off>bank.size() || n>bank.size()-off) return false;
    std::memcpy(dst,bank.data()+off,n);
    return true;
}
}

int main(int argc, char** argv) {
    if (argc!=3) return 2;
    const bool same=!std::strcmp(argv[2],"same");
    if (!same && std::strcmp(argv[2],"swim")) return 2;
    std::ifstream file(argv[1],std::ios::binary | std::ios::ate);
    if (!file || file.tellg()<=0 || file.tellg()>16*1024*1024) return 1;
    Bank bank(size_t(file.tellg()));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bank.data()),bank.size())) return 1;
    auto fish=std::make_unique<blue::Blue>();
    if (!fish->open(readBank,&bank,uint32_t(bank.size()),0,229556)) return 1;
    blue::Tint tint;
    constexpr int side=blue::Blue::side;
    std::vector<uint16_t> frame(side*side);
    std::vector<uint8_t> rgb(3*frame.size());
    // Begin near the centre. Every simulation step uses the original 50 ms tick.
    unsigned i=0;
    for (; i<17; ++i) if (!fish->draw(frame.data(),i*50)) return 1;
    int hue;
    while (std::scanf("%d",&hue)==1) {
        if (hue<0 || hue>=360 || !fish->draw(frame.data(),i*50)) return 1;
        tint.apply(frame.data(),hue);
        auto* out=rgb.data();
        for (auto p : frame) {
            const unsigned r=p>>11, g=(p>>5)&63, b=p&31;
            *out++=uint8_t((r<<3)|(r>>2));
            *out++=uint8_t((g<<2)|(g>>4));
            *out++=uint8_t((b<<3)|(b>>2));
        }
        if (std::fwrite(rgb.data(),1,rgb.size(),stdout)!=rgb.size()) return 1;
        if (!same) ++i;
    }
    return std::feof(stdin) && std::fflush(stdout)==0 ? 0 : 1;
}
