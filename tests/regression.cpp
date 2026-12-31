// SPDX-License-Identifier: MIT
#include "Blue.hpp"
#include "Rle.hpp"
#include "bank_fixture.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <vector>

#define REQUIRE(e) do { if (!(e)) { std::fprintf(stderr, "Line %d: %s\n",__LINE__,#e); std::exit(1); } } while (false)

namespace {
using blue::Blue;
using Image = std::vector<uint16_t>;

struct Bank {
    std::vector<uint8_t> data;
    uint32_t first = 0;
    bool fault = false;
    explicit Bank(const char* path, uint32_t base=0) : first(base) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        REQUIRE(f && f.tellg()>std::streampos(first) && f.tellg()<=std::streampos(16*1024*1024));
        data.resize(size_t(f.tellg()));
        f.seekg(0);
        REQUIRE(f.read(reinterpret_cast<char*>(data.data()),data.size()));
    }
    uint32_t size() const { return uint32_t(data.size())-first; }
    static bool read(const void* context, uint32_t off, void* p, size_t len) {
        const auto& bank=*static_cast<const Bank*>(context);
        if (bank.fault || off>bank.size() || len>bank.size()-off) return false;
        std::memcpy(p,bank.data.data()+bank.first+off,len);
        return true;
    }
    bool start(Blue& fish, uint32_t t=0, uint32_t seed=154216) const {
        return fish.open(read,this,size(),t,seed);
    }
};

void integrity(Bank& bank) {
    auto fish=std::make_unique<Blue>();
    Image frame(Blue::side*Blue::side);
    REQUIRE(!fish->draw(frame.data(),0));
    Bank incompatible=bank;
    makeIncompatible(incompatible.data,incompatible.first);
    REQUIRE(!incompatible.start(*fish));
    REQUIRE(!fish->open(Bank::read,&incompatible,bank.size(),0,1));
    REQUIRE(!fish->open(nullptr,&bank,bank.size(),0,1));
    REQUIRE(!fish->open(Bank::read,nullptr,bank.size(),0,1));
    REQUIRE(!fish->open(Bank::read,&bank,bank.size()-1,0,1));
    for (size_t i : {0u,4u,8u,12u,25u,4000u}) {
        bank.data.at(i)^=1;
        REQUIRE(!bank.start(*fish));
        bank.data[i]^=1;
    }
    REQUIRE(bank.start(*fish));
    bank.fault=true;
    REQUIRE(!fish->draw(frame.data(),0));
    bank.fault=false;
    REQUIRE(!fish->draw(frame.data(),50) && fish->error()[0]);
    REQUIRE(bank.start(*fish));
    REQUIRE(!fish->draw(nullptr,0));
    std::puts("PASS incompatible bank, header/index damage, truncation, read fault, null pointers, recovery");

    // Transparent test rows exercise the bounded row decoder in isolation.
    std::array<uint8_t,512> bytes{};
    std::array<uint16_t,256> pixels{};
    auto decode=[&](){return blue::decodePose(bytes.data(),bytes.size(),pixels.data(),5,5);};
    std::fill_n(bytes.begin(),5,4);
    REQUIRE(decode());
    for (int tag : {5,63,192,255}) { bytes[0]=uint8_t(tag); REQUIRE(!decode()); }
    bytes[0]=4; bytes.back()=1;
    REQUIRE(!decode());
    REQUIRE(!blue::decodePose(bytes.data(),511,pixels.data(),5,5));
    REQUIRE(!blue::decodePose(bytes.data(),512,reinterpret_cast<uint16_t*>(bytes.data()),5,5));
}

int margin(const Image& frame) {
    int m=Blue::side, lit=0;
    for(int y=0;y<Blue::side;++y) for(int x=0;x<Blue::side;++x) {
        if (!frame[y*Blue::side+x]) continue;
        ++lit;
        m=std::min({x,y,Blue::side-1-x,Blue::side-1-y,m});
    }
    REQUIRE(lit>200 && lit<int(frame.size()/4));
    return m;
}

void replay(const Bank& bank, const Bank& embedded) {
    auto direct=std::make_unique<Blue>(),offset=std::make_unique<Blue>();
    constexpr uint32_t epoch=UINT32_MAX-12345;
    REQUIRE(bank.start(*direct) && embedded.start(*offset,epoch));
    Image a(Blue::side*Blue::side,0xffff),b(a.size(),1),prev(a.size());
    int least=Blue::side, changed=0;
    constexpr uint32_t frames=6000;
    for(uint32_t i=0;i<frames;++i) {
        REQUIRE(direct->draw(a.data(),i*50) && offset->draw(b.data(),epoch+i*50));
        REQUIRE(a==b);
        least=std::min(least,margin(a));
        if(a!=prev) ++changed;
        prev=a;
    }
    REQUIRE(changed>5800 && least>Blue::inset);
    REQUIRE(direct->draw(a.data(),frames*50+5000));
    REQUIRE(offset->draw(b.data(),epoch+(frames-1)*50+100));
    REQUIRE(a==b);
    std::printf("PASS 6000 matching %s frames (300 s simulated), timer wrap and pause, %d changes, min black border %d px\n",
                embedded.first?"asset/image":"replay",changed,least);
}
}

namespace blue {
struct Probe {
    static void verify(Bank& bank) {
        auto owned=std::make_unique<Blue>();
        auto& fish=*owned;
        Image frame(Blue::side*Blue::side);
        struct Box { float x,y; };
        std::array<Box,Blue::count> centres{};
        REQUIRE(bank.start(fish));
        for (int i=0;i<Blue::count;++i) {
            fish.frame_=i;
            REQUIRE(fish.draw(frame.data(),0));
            REQUIRE(margin(frame)>Blue::inset);
            const auto& f=fish.index_[i];
            auto a=reinterpret_cast<const uint8_t*>(fish.decoded_+f.w*f.h);
            int left=f.w,right=-1,top=f.h,bottom=-1;
            for (int y=0;y<f.h;++y) for (int x=0;x<f.w;++x) if (a[y*f.w+x]>=8) {
                left=std::min(left,x); right=std::max(right,x);
                top=std::min(top,y); bottom=std::max(bottom,y);
            }
            REQUIRE(right>=left && top<=bottom);
            centres[i]={(.5f*(left+right+1)-f.ax/64.f)*240.f/Blue::side,
                        (.5f*(top+bottom+1)-f.ay/64.f)*240.f/Blue::side};
        }
        // Put the least convenient pose at each corner, even when the
        // route would normally turn away sooner. Test the actual RGB output.
        int edges=0, border=Blue::side;
        for(int i=0; i<Blue::count; ++i) {
            fish.frame_=i;
            for(float x : {0.f,240.f}) for(float y : {0.f,240.f})
            for(float roll : {-.65f,0.f,.65f}) {
                fish.x_=x; fish.y_=y; fish.roll_=roll;
                REQUIRE(fish.draw(frame.data(),0));
                const int m=margin(frame);
                REQUIRE(m>Blue::inset);
                border=std::min(border,m); ++edges;
            }
        }
        std::printf("PASS %d corner/roll cases; smallest black border %d px, inset %d px\n",
                    edges,border,Blue::inset);
        std::printf("Workspace %zu / object %zu / framebuffer %zu bytes\n",
                    Blue::scratchBytes,sizeof(Blue),frame.size()*sizeof(uint16_t));
        // Flip one byte per block. A corrupt block must close the stream every time.
        for (int i=0;i<Blue::count;++i) {
            REQUIRE(bank.start(fish));
            fish.frame_=i;
            auto& byte=bank.data.at(fish.index_[i].offset+8);
            byte^=1;
            REQUIRE(!fish.draw(frame.data(),0) && !fish.draw(frame.data(),1));
            byte^=1;
        }
        std::printf("PASS all %d native poses rendered, %d individually damaged blocks rejected\n",
                    Blue::count,Blue::count);

        auto cell=[&]() {
            const auto p=centres.at(fish.frame_);
            float x=fish.x_+p.x*std::cos(fish.roll_)-p.y*std::sin(fish.roll_);
            float y=fish.y_+p.x*std::sin(fish.roll_)+p.y*std::cos(fish.roll_);
            REQUIRE(x>=0 && x<240 && y>=0 && y<240);
            return int(y/80)*3+int(x/80);
        };
        std::array<int,9> cells{};
        std::array<bool,Blue::count> poses{};
        int total=0;
        for (uint32_t seed : {1u,2u,3u,981u,9241u,877u^0x8b3214a5u,101u,3548u,173756u,18368u,7394902u,3359884u}) {
            REQUIRE(bank.start(fish,0,seed));
            for(int i=0;i<12000;++i) {
                ++cells.at(cell());
                ++total;
                poses.at(fish.frame_)=true;
                float x=fish.x_,y=fish.y_;
                for(int k=0;k<3;k++) fish.roam();
                REQUIRE(std::hypot(fish.x_-x,fish.y_-y)<4.f);
            }
        }
        REQUIRE(*std::min_element(cells.begin(),cells.end())>=total/100 && cells[4]<total*.45);
        REQUIRE(std::all_of(poses.begin(),poses.end(),[](bool x){return x;}));
        std::printf("PASS %d motion samples; all 216 poses reached, all 9 zones, center %.2f%%\n",total,100.*cells[4]/total);

        using Route = std::array<uint8_t,30>;
        std::set<Route> routes;
        for (unsigned i=1;i<=4096;++i) {
            REQUIRE(bank.start(fish,0,i*2654435761u));
            Route r{};
            for(auto& n:r) {
                for(int j=0;j<120;++j) fish.roam();
                n=uint8_t(cell());
            }
            routes.insert(r);
        }
        REQUIRE(routes.size()>3686);
        std::printf("PASS %zu distinct minute-long routes / 4096 seeds\n",routes.size());
    }
};
} // namespace blue

int main(int argc,char** argv) {
    if(argc<2 || argc>3) return 2;
    Bank bank(argv[1]);
    std::printf("Board %d / %d physical / %d active\n",BLUE_SKU,Blue::side,Blue::window);
    integrity(bank);
    blue::Probe::verify(bank);
    if(argc==3) replay(bank,Bank(argv[2],0x110000));
    else replay(bank,bank);
}
