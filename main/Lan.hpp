// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <strings.h>
namespace blue::lan {
constexpr char ap[]="192.168.4.1";
enum class Path { Invalid, Hotspot, Station };
// All addresses in network order, including mask. Never choose a permission
// level from caller-supplied headers or the peer's address alone.
inline Path classify(uint32_t dest,uint32_t peer,uint32_t apIp,uint32_t apMask,
                     uint32_t sta,uint32_t staMask,bool apMember) {
    if (!peer || !dest || peer==dest) return Path::Invalid;
    if (dest==apIp)
        return apMember && apMask && ((peer^dest)&apMask)==0 ? Path::Hotspot : Path::Invalid;
    return sta && dest==sta && staMask && ((peer^dest)&staMask)==0 ? Path::Station : Path::Invalid;
}
inline bool originMatches(const char* address,const char* host,const char* origin) {
    if (!address || !*address || !host || !*host) return false;
    char full[32];
    std::snprintf(full,sizeof(full),"%s:80",address);
    if (strcmp(host,address) && strcmp(host,full)) return false;
    return !origin || !*origin || (!strncmp(origin,"http://",7) &&
           (!strcmp(origin+7,address) || !strcmp(origin+7,full)));
}
inline bool json(const char* t) {
    return t && (!strcasecmp(t,"application/json") || !strcasecmp(t,"application/json; charset=utf-8"));
}
inline bool setupOnly(const char* path) {
    return !strcmp(path,"/api/scan") || !strcmp(path,"/api/wifi") || !strcmp(path,"/api/forget");
}
inline bool digits(const char *body,size_t n,char (&pin)[9]) {
    if (!body || n!=18 || memcmp(body,"{\"pin\":\"",8) || memcmp(body+16,"\"}",2)) return false;
    for (int i=0;i<8;i++) if (body[i+8]<'0' || body[i+8]>'9') return false;
    memcpy(pin,body+8,8); pin[8]=0;return true;
}
struct Sessions {
    char key[4][33]{};
    bool valid() const {
        for (const auto& k:key)
            if (k[32] || (k[0] && strspn(k,"0123456789abcdef")!=32)) return false;
        return true;
    }
    void append(const char (&token)[33]) {
        memmove(key[1],key[0],3*sizeof(key[0]));
        memcpy(key[0],token,33);
    }
    int find(const char* cookie) const {
        if (!cookie) return -1;
        int match=-1;
        while (*cookie) {
            while (*cookie==' ' || *cookie=='\t') ++cookie;
            const char* end=strchr(cookie,';');
            const auto n=end?size_t(end-cookie):strlen(cookie);
            if (n>=5 && !memcmp(cookie,"fg24=",5)) {
                if (n!=37 || match!=-1) return -1;
                for (int i=0;i<4;i++)
                    if (key[i][0] && !memcmp(cookie+5,key[i],32)) match=i;
                if (match<0) return -1;
            }
            if (!end) break;
            cookie=end+1;
        }
        return match;
    }
    void remove(int pos) {
        if (pos<0 || pos>=4) return;
        if (pos<3) memmove(key[pos],key[pos+1],(3-pos)*sizeof(key[0]));
        memset(key[3],0,sizeof(key[3]));
    }
};
class Challenge {
    uint64_t expires_=0,blockUntil_=0;
    unsigned failures_=0;
    char code_[9]{};
public:
    void clear() { expires_=0; memset(code_,0,sizeof(code_)); }
    const char* issue(uint64_t sec,uint32_t random) {
        std::snprintf(code_,sizeof(code_),"%08u",unsigned(random%100000000u));
        expires_=sec+120;
        return code_;
    }
    int consume(uint64_t sec,const char* pin) {
        if (sec<blockUntil_) return 429;
        if (!expires_ || sec>=expires_) return 403;
        if (!pin || strcmp(pin,code_)) {
            if (++failures_>=5) { blockUntil_=sec+60;failures_=0;return 429; }
            return 403;
        }
        clear();failures_=0;return 200;
    }
};
}
