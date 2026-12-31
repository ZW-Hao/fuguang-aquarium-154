// SPDX-License-Identifier: MIT
#include "Pair.hpp"
#include <cstdio>
#include <cstring>

namespace blue {
namespace {
constexpr char letters[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-. +fugan";
// Each glyph has seven rows of five pixels.
constexpr uint8_t glyph[][7]={
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,30,1,1,17,14},
 {6,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
 {14,17,17,15,1,2,12},
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {15,16,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
 {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {0,0,0,31,0,0,0},{0,0,0,0,0,6,6},{0},{0,4,4,31,4,4,0},
 {6,9,8,28,8,8,8},{0,0,17,17,17,19,13},{0,0,15,17,15,1,14},
 {0,0,14,1,15,17,15},{0,0,22,25,17,17,17}
};
static_assert(sizeof(glyph)/sizeof(glyph[0])==sizeof(letters)-1);
constexpr int side=240, inset=12, font=2, module=4;
void print(uint16_t* f, int x,int y,const char* s,uint16_t ink, int scale=font) {
    for (;*s && x+5*scale<=side-inset; ++s,x+=6*scale) {
        const char* pos=strchr(letters,*s);
        if (!pos) continue;
        for (int r=0;r<7*scale;++r)
            for (int c=0;c<5*scale;++c)
                if (glyph[pos-letters][r/scale] & (16>>(c/scale))) f[side*(y+r)+x+c]=ink;
    }
}
void qr(uint16_t* f, const uint8_t* code) {
    const int n=qrcodegen_getSize(code), left=side/2-(n+8)*module/2;
    // Four complete white modules on each side, including the corners.
    for (int y=-4;y<n+4;++y) for (int x=-4;x<n+4;++x) {
        if (!qrcodegen_getModule(code,x,y))
            for (int r=0;r<module;r++) for (int c=0;c<module;c++)
                f[(inset+(y+4)*module+r)*side+left+(x+4)*module+c]=0xffff;
    }
}
bool validIp(const char* p) {
    if (!p) return false;
    for (int i=0;i<4;++i) {
        if (i && *p++!='.') return false;
        if (*p<'0' || *p>'9') return false;
        if (*p=='0' && p[1]>='0' && p[1]<='9') return false;
        unsigned v=0;
        while (*p>='0' && *p<='9') {
            v=v*10+(*p++-'0');
            if (v>255) return false;
        }
    }
    return !*p;
}
}
bool Pair::prepare(const char* ap) {
    if (!ap || strlen(ap)!=12) return false;
    strcpy(name_,ap);
    char message[64];
    snprintf(message,sizeof(message),"WIFI:T:WPA;S:%s;P:%s;;",ap,hotspotKey);
    uint8_t temp[sizeof(code_)];
    return qrcodegen_encodeText(message,temp,code_,qrcodegen_Ecc_MEDIUM,3,4,qrcodegen_Mask_AUTO,true);
}
void Pair::paint(uint16_t* f) const {
    memset(f,0,side*side*sizeof(*f));
    qr(f,code_);
    print(f,19,177,"WIFI",0x4e9f); print(f,79,177,name_,0xffff);
    print(f,19,195,"KEY",0x4e9f);  print(f,79,195,hotspotKey,0xffff);
    print(f,19,213,"IP",0x4e9f);   print(f,79,213,"192.168.4.1",0xffff);
}

bool Pair::prepareLan(const char* ip, const char* pin) {
    if (!validIp(ip) || !pin || strnlen(pin,9)!=8 || strspn(pin,"0123456789")!=8) {
        ip_[0]=pin_[0]=0;
        return false;
    }
    if (!strcmp(ip,ip_) && !strcmp(pin,pin_)) return true;
    // The fragment is consumed by the browser, not sent in the initial GET.
    char message[40];
    snprintf(message,sizeof(message),"http://%s/#p=%s",ip,pin);
    uint8_t temp[sizeof(lan_)];
    if (!qrcodegen_encodeText(message,temp,lan_,qrcodegen_Ecc_MEDIUM,3,3,qrcodegen_Mask_AUTO,true)) {
        ip_[0]=pin_[0]=0;
        return false;
    }
    strcpy(ip_,ip);
    strcpy(pin_,pin);
    return true;
}

void Pair::paintLan(uint16_t* f) const {
    if (!f) return;
    memset(f,0,side*side*sizeof(*f));
    if (!ip_[0] || !pin_[0]) return;
    qr(f,lan_);
    const auto line=[&](int y,const char* label,const char* value,int size) {
        int len=int(strlen(label));
        int start=(side-(6*(len+1+int(strlen(value)))-1)*size)/2;
        print(f,start,y,label,0x4e9f,size);
        print(f,start+(len+1)*6*size,y,value,0xffff,size);
    };
    line(165,"IP",ip_,2);
    line(185,"PIN",pin_,2);
    print(f,85,209,"+ WIFI",0x66fd);
}

} // namespace blue
