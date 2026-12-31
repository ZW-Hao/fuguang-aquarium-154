// SPDX-License-Identifier: MIT
// Display boot integration with a simulated phone module and no real peripherals.
#include "Blue.hpp"
#include "Tint.hpp"
#include "../../main/board.hpp"
#include "../bank_fixture.hpp"
#include <cstring>
#include <fstream>
#include <string>
#define panelStart controllerStart
#define panelShow controllerShow
#include "../panels/panel_mocks.hpp"
#undef panelShow
#undef panelStart

using blue::Blue;
using TickType_t=uint32_t;
using esp_partition_subtype_t=uint8_t;
enum { ESP_ERR_INVALID_SIZE=30, ESP_ERR_INVALID_CRC, ESP_PARTITION_TYPE_DATA };
constexpr uint32_t MALLOC_CAP_SPIRAM=1, MALLOC_CAP_8BIT=2;
struct esp_partition_t { uint32_t address, size; bool readonly; };
#define ESP_LOGE(tag,...) ((void)(tag))

namespace {
struct EndOfRun {};
constexpr int length=240;
static_assert(Blue::side==width);
std::string mode;
esp_partition_t poses{0x110000,0x800000,true};
std::vector<uint8_t> flash,asset;
size_t base;
alignas(Blue) unsigned char arena[sizeof(Blue)];
std::array<uint16_t,width*width> pixels;
Blue expected;
int frames=0,changes=0,lookups=0,starts=0,first=0;
uint64_t ms=0;
uint32_t seed=154216;
bool stalled=false;
std::vector<uint8_t> load(const char* path) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    assert(f && f.tellg()>0 && f.tellg()<=0x1000000);
    std::vector<uint8_t> v(size_t(f.tellg()));
    f.seekg(0);
    assert(f.read(reinterpret_cast<char*>(v.data()),v.size()));
    return v;
}
bool referenceRead(const void*,uint32_t off,void* dst,size_t size) {
    assert(off<=asset.size() && size<=asset.size()-off);
    std::memcpy(dst,asset.data()+off,size);
    return true;
}
}

const esp_partition_t* esp_partition_find_first(int type,esp_partition_subtype_t kind,const char* label) {
    assert(type==ESP_PARTITION_TYPE_DATA && kind==0x40 && !std::strcmp(label,"poses"));
    ++lookups;
    return mode=="missing"?nullptr:&poses;
}
int esp_partition_read(const esp_partition_t* p,uint32_t off,void* dst,size_t size) {
    assert(p==&poses && off<=p->size && size<=p->size-off);
    if (mode=="read-error" || base+off+size>flash.size()) return -1;
    std::memcpy(dst,flash.data()+base+off,size);
    if (mode=="corrupt" && off>=16+20*Blue::count && size)
        static_cast<uint8_t*>(dst)[0]^=1;
    return ESP_OK;
}
void* heap_caps_aligned_alloc(size_t align,size_t size,uint32_t caps) {
    assert(align==alignof(Blue) && size==sizeof(arena) && caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    return mode=="memory"?nullptr:arena;
}
void* heap_caps_malloc(size_t size,uint32_t caps) {
    assert(size==sizeof(pixels) && caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    return pixels.data();
}
int64_t esp_timer_get_time() { return int64_t(ms*1000); }
uint32_t esp_random() { return seed; }
TickType_t xTaskGetTickCount() { return TickType_t(ms); }
int xTaskDelayUntil(TickType_t* tick,int delta) {
    assert(frames>0 && delta==50 && *tick==TickType_t(ms));
    if (frames==length) throw EndOfRun{};
    if (mode=="wrap" && frames==12) { ms+=250; return pdFALSE; }
    ms+=delta; *tick+=delta;
    return pdTRUE;
}
void vTaskDelay(int delay) {
    assert(mode=="wrap" && frames==12 && delay==1 && !stalled);
    stalled=true; ++ms;
}

namespace blue {
static bool launched=false;
int loadHue() { assert(frames==0 && !lit); return 0; }
int liveHue() {
    return mode=="saved" ? 85 : mode=="live" && frames>=40 && frames<150 ? 180 : 0;
}
void startPhone() { assert(!launched && frames==1 && lit); launched=true; }
void connectionOverlay(uint16_t*,uint32_t) { assert(launched); }
void panelStart() {
    assert(!lit && !frames && !starts);
    ++starts;
    controllerStart();
}
void panelShow(const uint16_t* p) {
    assert(starts==1 && p==pixels.data() && lit==(frames>0));
    if (std::memcmp(p,frame.data(),sizeof(frame))) ++changes;
    // The device output must match the bare single-fish engine pixel-for-pixel.
    // panel_mocks then compares actual DMA bytes against this same reference.
    assert(expected.draw(frame.data(),uint32_t(ms)));
    static Tint tint;
    tint.apply(frame.data(),liveHue());
    assert(!std::memcmp(p,frame.data(),sizeof(frame)));
    int count=0;
    for (int i=0;i<width*width;++i) if (p[i]) {
        int x=i%width, y=i/width;
        assert(x>=Blue::inset && x<width-Blue::inset && y>=Blue::inset && y<width-Blue::inset);
        ++count;
    }
    assert(count>200 && count<width*width/4);
    if (!frames) first=count;
    controllerShow(p);
    ++frames;
    assert(lit==1 && completed==frames*stripes && !pending);
}
}

#include "../../main/main.cpp"

int main(int argc,char** argv) {
    assert(argc==4);
    mode=argv[1];
    flash=load(argv[2]); asset=load(argv[3]);
    assert(asset.size()==BLUE_BYTES);
    base=flash.size()==asset.size()?0:0x110000;
    if (mode=="incompatible") makeIncompatible(flash,base);
    fault=ESP_OK;
    int error=0;
    if (mode=="missing" || mode=="move" || mode=="writable" || mode=="short") {
        error=ESP_ERR_INVALID_SIZE;
        if (mode=="move") poses.address+=0x1000;
        if (mode=="writable") poses.readonly=false;
        if (mode=="short") poses.size=BLUE_BYTES-1;
    } else if (mode=="memory") error=ESP_ERR_NO_MEM;
    else if (mode=="corrupt" || mode=="read-error" || mode=="incompatible") error=ESP_ERR_INVALID_CRC;
    else {
        if (mode=="wrap") { ms=UINT32_MAX-150; seed=33866; }
        else if (mode=="seed-zero") seed=0;
        else assert(mode=="cold" || mode=="saved" || mode=="live");
        assert(expected.open(referenceRead,&asset,BLUE_BYTES,uint32_t(ms),seed));
    }
    try { app_main(); assert(false); }
    catch (int rc) {
        assert(error && error==rc && !lit && !frames && !pending && !completed);
        assert(starts==(error==ESP_ERR_INVALID_CRC));
    }
    catch (EndOfRun&) {
        assert(blue::launched && !error && frames==length && changes>length*9/10 && stalled==(mode=="wrap"));
        std::printf("PASS %d %s %s: %d px window, %d first-frame fish pixels, %d/%d nonempty exact RGB565 frames, %d changes, %d DMA stripes\n",
                    BLUE_SKU,base?"merged":"asset",mode.c_str(),Blue::window,first,frames,length,changes,completed);
    }
    assert(lookups==1);
}
