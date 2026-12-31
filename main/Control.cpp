// SPDX-License-Identifier: MIT
#include "Control.hpp"
#include "Nearby.hpp"
#include "cJSON.h"
#include <cstring>
#include <memory>

namespace blue {
namespace {
using Node=std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;

// The Wi-Fi fields are byte-limited. Check UTF-8 again after JSON unescaping.
template<size_t N> bool textOK(const char (&value)[N],size_t min=0) {
    const size_t n=strnlen(value,N);
    if (n<min || n==N) return false;
    const auto* s=reinterpret_cast<const unsigned char*>(value);
    for (size_t i=0;i<n;) {
        unsigned c=s[i++];
        if (c<32 || c==127) return false;
        if (c<128) continue;
        if (c<194 || c>244) return false;
        size_t extra=c<224?1:c<240?2:3;
        if (i+extra>n || (c==194 && s[i]<160) || (c==224 && s[i]<160) ||
            (c==237 && s[i]>=160) || (c==240 && s[i]<144) || (c==244 && s[i]>=144))
            return false;
        while (extra--) if ((s[i++]&0xc0)!=0x80) return false;
    }
    return true;
}

// Accept only flat objects, strings and unsigned decimal integers. Do this
// before cJSON could truncate an escaped NUL, round a float or recurse.
bool flatPayload(const char* p,size_t n) {
    bool quoted=false,opened=false;
    for (size_t i=0;i<n;++i) {
        const unsigned char c=p[i];
        if (c=='"') { quoted=!quoted; continue; }
        if (quoted) {
            if (c<32) return false;
            if (c=='\\') {
                if (++i>=n) return false;
                if (p[i]=='u') {
                    if (i+4>=n || strspn(p+i+1,"0123456789abcdefABCDEF")<4 ||
                        !memcmp(p+i+1,"0000",4)) return false;
                    i+=4;
                }
            }
        } else if (c=='{') {
            if (opened) return false;
            opened=true;
        } else if (c>='0' && c<='9') {
            const size_t digits=strspn(p+i,"0123456789");
            if (digits>3 || (digits>1 && c=='0')) return false;
            i+=digits-1;
        } else if (!strchr("}:, \t\r\n",c)) return false;
    }
    return opened && !quoted;
}
} // namespace

bool Home::valid() const {
    return textOK(ssid,1) && strspn(ssid," ")!=strlen(ssid) && textOK(password,8);
}

Reply update(Settings& s,Driver& driver,const char* path,const char* auth,const char* json,size_t bytes) {
    constexpr Reply ok{200,nullptr},invalid{400,"请求格式有误，请检查输入。"};
    constexpr Reply unsaved{503,"设备保存失败，请稍后重试。"};
    if (!auth || !s.token[0] || strnlen(s.token,sizeof(s.token))==sizeof(s.token) ||
        strncmp(auth,s.token,sizeof(s.token)))
        return {403,"连接已失效，请刷新后重试。"};
    if (!path || !json || !bytes || bytes>maxBody || memchr(json,0,bytes)) return invalid;
    char payload[maxBody+1];
    memcpy(payload,json,bytes);
    payload[bytes]=0;
    if (!flatPayload(payload,bytes)) return invalid;
    Node obj(cJSON_ParseWithOpts(payload,nullptr,true),cJSON_Delete);
    if (!cJSON_IsObject(obj.get())) return invalid;
    const int count=cJSON_GetArraySize(obj.get());
    if (!strcmp(path,"/api/light")) {
        const auto* hue=cJSON_GetObjectItemCaseSensitive(obj.get(),"hue");
        if (count!=1 || !cJSON_IsNumber(hue) || hue->valueint<0 || hue->valueint>=360)
            return invalid;
        if (hue->valueint!=s.hue && !driver.saveHue(hue->valueint)) return unsaved;
        s.hue=hue->valueint;
        return ok;
    }

    Home next{};
    if (!strcmp(path,"/api/wifi")) {
        if (!s.wlan) return {409,"家庭网络暂不可用。"};
        const char* name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj.get(),"ssid"));
        const char* pass=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj.get(),"password"));
        if (count!=2 || !name || !pass || strlen(name)>=sizeof(next.ssid) ||
            strlen(pass)>=sizeof(next.password)) return invalid;
        strcpy(next.ssid,name);
        strcpy(next.password,pass);
        if (!next.valid() || !textOK(s.ap) || !strcmp(next.ssid,s.ap)) return invalid;
    } else if (strcmp(path,"/api/forget") || count) return invalid;
    if (!driver.saveHome(next)) return unsaved;
    s.issue=Issue::None;
    s.home=next;
    s.ip[0]=0;
    s.link=next.ssid[0]?Link::Connecting:Link::Off;
    return ok;
}

void NetworkList::add(const char* raw,int rssi,bool secure,bool supported,const char* own) {
    if (!raw || strnlen(raw,33)>32) return;
    char name[33]{};
    strcpy(name,raw);
    if (!textOK(name,1) || strspn(name," ")==strlen(name) || !strcmp(own,name) ||
        rssi < -127 || rssi>0) return;
    Entry entry{};
    strcpy(entry.name,name);
    entry.rssi=int8_t(rssi);
    entry.secure=secure;
    entry.supported=secure && supported;
    const auto better=[](const Entry& a,const Entry& b) {
        if (a.supported!=b.supported) return a.supported;
        return a.rssi>b.rssi;
    };
    for (int i=0;i<count;++i) {
        if (strcmp(items[i].name,name)) continue;
        if (!better(entry,items[i])) return;
        for (int j=i+1;j<count;++j) items[j-1]=items[j];
        --count;
        break;
    }
    int pos=0;
    while (pos<count && !better(entry,items[pos])) ++pos;
    if (pos==limit) return;
    if (count<limit) ++count;
    for (int i=count-1;i>pos;--i) items[i]=items[i-1];
    items[pos]=entry;
}
bool NetworkList::encode(char* out,int capacity) const {
    Node root(cJSON_CreateObject(),cJSON_Delete);
    if (!root || !cJSON_AddStringToObject(root.get(),"status","ready")) return false;
    auto* rows=cJSON_AddArrayToObject(root.get(),"networks");
    if (!rows) return false;
    for (int i=0;i<count;++i) {
        const Entry& e=items[i];
        auto* row=cJSON_CreateObject();
        if (!row || !cJSON_AddItemToArray(rows,row)) {cJSON_Delete(row);return false;}
        if (!cJSON_AddStringToObject(row,"ssid",e.name) ||
            !cJSON_AddNumberToObject(row,"rssi",e.rssi) ||
            !cJSON_AddBoolToObject(row,"secure",e.secure) ||
            !cJSON_AddBoolToObject(row,"supported",e.supported)) return false;
    }
    return cJSON_PrintPreallocated(root.get(),out,capacity,0);
}
Reply Nearby::request(const Settings& s,const char* data,size_t size,uint32_t now,char* out) {
    const bool start=size==2 && !memcmp(data,"{}",2);
    constexpr char poll[]=R"({"poll":true})";
    if (!start && (size!=sizeof(poll)-1 || memcmp(data,poll,size)))
        return {400,"搜索请求有误，请刷新页面。"};
    if (!s.wlan) return {409,"家庭网络暂不可用。"};
    expire(now);
    if (start && !pending()) {
        if (s.link==Link::Connecting) return {409,"正在连接路由器，请等待本次连接结束后再搜索。"};
        if (mode!=Mode::Idle && now-completed<1800)
            return {429,"刚刚搜索过，请稍等两秒再试。"};
        found={};
        mode=Mode::Scanning;
    }
    if (pending()) strcpy(out,R"({"status":"scanning","networks":[]})");
    else if (mode==Mode::Idle) return {409,"搜索结果已过期，请重新搜索。"};
    else if (mode==Mode::Failed || !found.encode(out,bytes))
        return {503,"搜索未完成，请重试或手动输入网络名称。"};
    return {200,nullptr};
}
static const char* reason(Issue issue) {
    switch(issue) {
        case Issue::Missing: return "没有找到该网络。请重新搜索并确认路由器已开启 2.4 GHz。";
        case Issue::Auth: return "认证或握手失败。请核对家庭 Wi-Fi 密码和加密方式。";
        case Issue::Weak: return "信号太弱或已中断。请把鱼缸移近路由器再试。";
        case Issue::Security: return "加密方式不兼容。请使用 WPA2 或 WPA3 个人网络。";
        case Issue::Full: return "路由器已达接入上限。请检查可连接设备数。";
        case Issue::Dhcp: return "已连上路由器，但未取得 IP 地址。请检查路由器的 DHCP 设置。";
        case Issue::Driver: return "未能发起连接，稍后会自动重试。";
        case Issue::Timeout: return "连接超时。请检查信号及路由器设置。";
        default: return "连接失败。请检查信号、家庭 Wi-Fi 密码和路由器设置。";
    }
}
bool encodeState(const Settings& s,char* out,int length,bool lan) {
    if (!out || length<=0) return false;
    out[0]=0;
    static constexpr const char* names[]={"off","connecting","connected","failed"};
    const auto link=static_cast<unsigned>(s.link);
    if (link>=sizeof(names)/sizeof(*names) || s.hue<0 || s.hue>=360 ||
        !textOK(s.ap) || !textOK(s.home.ssid) || !textOK(s.ip) || !textOK(s.token)) return false;
    Node root(cJSON_CreateObject(),cJSON_Delete);
    auto* o=root.get();
    const bool success=o && cJSON_AddNumberToObject(o,"hue",s.hue) &&
        cJSON_AddStringToObject(o,"ap",s.ap) &&
        cJSON_AddStringToObject(o,"ssid",s.home.ssid) &&
        cJSON_AddStringToObject(o,"wifi",names[link]) &&
        cJSON_AddStringToObject(o,"ip",s.ip) &&
        (s.link!=Link::Failed || cJSON_AddStringToObject(o,"reason",reason(s.issue))) &&
        cJSON_AddStringToObject(o,"token",s.token) &&
        cJSON_AddBoolToObject(o,"lan",lan) &&
        cJSON_PrintPreallocated(o,out,length,0);
    if (!success) out[0]=0;
    return success;
}
} // namespace blue
