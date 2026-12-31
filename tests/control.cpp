// SPDX-License-Identifier: MIT
// Host tests use only local synthetic strings and an in-memory radio.
#include "Link.hpp"
#include "Nearby.hpp"
#include "cJSON.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

namespace {
using namespace blue;
struct Disk final:Driver {
    bool ok=true;
    int colors=0,homes=0,last=-1;
    Home saved;
    bool saveHue(int h) override {
        ++colors;
        if (ok) last=h;
        return ok;
    }
    bool saveHome(const Home& h) override {
        ++homes;
        if (ok) saved=h;
        return ok;
    }
};

struct Fixture {
    Settings state;
    Disk disk;
    Fixture() {
        strcpy(state.ap,"Blue-Test");
        strcpy(state.token,"0123456789abcdef0123456789abcdef");
    }
    void send(const char* path,const std::string& body,int status=200) {
        const Settings prev=state;
        int saved=disk.colors+disk.homes;
        Reply r=update(state,disk,path,state.token,body.data(),body.size());
        assert(r.status==status && (r.error==nullptr)==(status==200));
        if (status!=200) {
            assert(prev.hue==state.hue && prev.link==state.link && prev.wlan==state.wlan &&
                   !strcmp(prev.ip,state.ip) && !strcmp(prev.home.ssid,state.home.ssid) &&
                   !strcmp(prev.home.password,state.home.password));
            if (status!=503) assert(saved==disk.colors+disk.homes);
        }
    }
    void checkState(const char* wifi,bool lan) {
        char out[512];
        assert(encodeState(state,out,sizeof out,lan));
        assert(!strstr(out,"password"));
        if (*state.home.password) assert(!strstr(out,state.home.password));
        auto* o=cJSON_ParseWithOpts(out,nullptr,true);
        assert(cJSON_IsObject(o) && cJSON_GetArraySize(o)==(state.link==Link::Failed ? 8 : 7));
        auto field=[&](const char* name){return cJSON_GetObjectItemCaseSensitive(o,name);};
        auto match=[&](const char* name,const char* text) {
            const char* value=cJSON_GetStringValue(field(name));
            assert(value && !strcmp(value,text));
        };
        assert(cJSON_IsNumber(field("hue")) && field("hue")->valuedouble==state.hue);
        assert(cJSON_IsBool(field("lan")) && bool(cJSON_IsTrue(field("lan")))==lan);
        match("token",state.token);
        match("ap",state.ap);
        match("ssid",state.home.ssid);
        match("wifi",wifi);
        match("ip",state.ip);
        cJSON_Delete(o);
    }
};

void controls() {
    Fixture f;
    auto& s=f.state;
    static_assert(maxBody==512);
    assert(!s.hue && s.wlan && s.link==Link::Off);
    f.checkState("off",false);
    constexpr char path[]="/api/light",body[]="{\"hue\":1}";
    for (const char* key : {static_cast<const char*>(nullptr),"","stale"}) {
        assert(update(s,f.disk,path,key,body,sizeof(body)-1).status==403);
    }
    assert(update(s,f.disk,path,s.token,nullptr,1).status==400);
    assert(update(s,f.disk,path,s.token,body,maxBody+1).status==400);
    assert(update(s,f.disk,nullptr,s.token,body,sizeof(body)-1).status==400);
    assert(f.disk.colors==0);
    for (int i=0;i<360;++i) {
        f.send(path,"{\"hue\":"+std::to_string(i)+"}");
        assert(s.hue==i);
    }
    f.send(path,R"({"hue":359})");
    assert(f.disk.colors==359 && f.disk.last==359);
    f.disk.ok=false;
    f.send(path,R"({"hue":0})",503);
    assert(s.hue==359 && f.disk.last==359);
    f.disk.ok=true;
    std::string full="{\"hue\":0}";
    full.resize(maxBody,' ');
    f.send(path,full);
    assert(!s.hue);
    f.send(path,full+" ",400);
    f.send(path,std::string(body,sizeof(body))+"ignored",400);
    for (auto value : {"-1","-0","+1","00","003","01","360","999","1000","1.0","0.0001",
                       "1e0","1e-99","0x1","1 1","1:2","null","false","\"0\"","[]","{}","NaN","Infinity"})
        f.send(path,std::string("{\"hue\":")+value+"}",400);
    for (auto invalid: {""," ","{}","[]","{}{}","{\"hue\":0}\v","{\"hue\":1}x","{\"hue\":1,}",
          R"({"HUE":1})",R"({"hue":2,"hue":1})",R"({"hue":0,"extra":1})",R"({"hue\u0000foo":2})",
          R"({"hue":0,"h\u0075e":0})",R"({"hue":0,"a":[]})",R"({"hue":)",R"({"hue":3)"})
        f.send(path,invalid,400);
    f.send(path,std::string(255,'{')+std::string(255,'}'),400);
    f.send(path,std::string(255,'[')+std::string(255,']'),400);
    f.send("/api/unknown","{}",400);
    f.send("/api/forget",body,400);
    f.send(path," \r\n\t{\"hue\" : 87} ");
    assert(s.hue==87);
    memset(s.token,'z',sizeof(s.token));
    assert(update(s,f.disk,path,"z",body,sizeof(body)-1).status==403);
    s.token[0]=0;
    assert(update(s,f.disk,path,"",body,sizeof(body)-1).status==403);
    std::puts("PASS 360 hues, exact schema, no redundant hue commit, auth, rollback and 512-byte boundary");
}

void wifi() {
    Fixture f;
    auto& s=f.state;
    constexpr char route[]="/api/wifi";
    auto request=[](std::string ssid,std::string pass="test-value") {
        return "{\"ssid\":\""+ssid+"\",\"password\":\""+pass+"\"}";
    };
    for (auto bad : {""," ","   ","Blue-Test","a\nb","a\x7f","\x80","\xc0\xaf","\xc2\x80",
                     "\xc2","\xe0\x82\xaf","\xed\xa0\x80","\xf0\x90\x80","\xf0\x80\x80\x80",
                     "\xf4\x90\x80\x80","\xf5\x80\x80\x80","\\u0000","\\u007f","\\ud801",
                     "\\uDC00","\\uD83D\\u0000","\\u1","\\u12g4","\\q","\\n"})
        f.send(route,request(bad),400);
    for (auto bad: {"","1234567","1234567\x80","12345678\\u0000","12345678\\t"})
        f.send(route,request("sample",bad),400);
    for (auto body : {"{}",R"({"ssid":"sample"})",R"({"ssid":1,"password":"test-value"})",
             R"({"ssid":"x","password":false})",R"({"ssid":"a","ssid":"b"})",
             R"({"ssid":"x","password":"test-value","extra":""})"})
        f.send(route,body,400);
    f.send(route,request(std::string(33,'z')),400);
    f.send(route,request("室内网络室内网络室内网"),400);
    f.send(route,request("x",std::string(64,'z')),400);
    std::string valid=request("室内\\\"\\\\\\uD83D\\uDC1F");
    for (size_t n=0;n<valid.size();++n) f.send(route,valid.substr(0,n),400);
    f.send(route,valid);
    assert(s.home.valid() && !strcmp(s.home.ssid,"室内\"\\🐟") && !strcmp(s.home.password,"test-value"));
    assert(s.link==Link::Connecting && !s.ip[0]);
    f.checkState("connecting",false);
    f.send(route,request(std::string(32,'y'),std::string(63,'x')));
    assert(s.home.valid() && strlen(s.home.ssid)==32 && strlen(s.home.password)==63);
    s.link=Link::Connected;
    strcpy(s.ip,"192.0.2.9");
    f.checkState("connected",true);
    f.disk.ok=false;
    f.send(route,valid,503);
    f.send("/api/forget","{}",503);
    f.checkState("connected",true);
    f.disk.ok=true;
    f.send("/api/light","{\"hue\":241}");
    f.checkState("connected",true);
    f.send("/api/forget","{}");
    assert(!s.ip[0] && !s.home.ssid[0] && !s.home.password[0] && !f.disk.saved.password[0] && s.hue==241);
    f.checkState("off",false);
    s.wlan=false;
    f.send(route,valid,409);
    s.wlan=true;
    f.send(route,request("{}",std::string(8,'x')));
    s.link=Link::Failed;
    f.checkState("failed",false);
    char tiny[8]="foo";
    assert(!encodeState(s,tiny,sizeof tiny,false) && !tiny[0]);
    assert(!encodeState(s,nullptr,0,false));
    memset(s.home.ssid,'a',sizeof(s.home.ssid));
    assert(!s.home.valid() && !encodeState(s,tiny,sizeof tiny,false));
    std::puts("PASS UTF-8, escaped Unicode, all truncated prefixes, byte limits, persistence failure and password-free JSON");
}

struct Radio {
    bool configOK=true,connectOK=true,online=false;
    int configs=0,connects=0,stops=0;
    bool configure(const Home& h) {
        ++configs;
        assert(!*h.ssid || h.valid());
        return configOK;
    }
    bool connect() { ++connects; return connectOK; }
    void disconnect() { ++stops; }
    bool address(const Home&,char* ip) {
        if (online) strcpy(ip,"192.0.2.9");
        return online;
    }
};
void link() {
    Fixture f;
    auto& s=f.state;
    Connection c;
    Radio radio;
    constexpr uint32_t start=UINT32_MAX-1000;
    auto poll=[&](uint32_t ms){c.poll(s,radio,start+ms);};
    poll(0);
    assert(s.link==Link::Off && !radio.connects);
    f.send("/api/wifi",R"({"ssid":"sample","password":"test-value"})");
    c.reset();
    poll(1); poll(20000);
    assert(s.link==Link::Connecting && radio.connects==1);
    poll(20001);
    assert(s.link==Link::Failed && radio.stops==1 && !s.ip[0]);
    poll(80000); poll(80001);
    assert(radio.connects==1);
    poll(80002);
    assert(s.link==Link::Connecting && radio.connects==2);
    radio.online=true;
    poll(80003);
    assert(s.link==Link::Connected && s.ip[0]);
    radio.online=false;
    poll(80004);
    assert(s.link==Link::Connecting && !s.ip[0]);
    radio.connectOK=false;
    poll(80005);
    assert(s.link==Link::Failed);
    radio.configOK=false;
    c.reset();
    poll(80006);
    assert(s.link==Link::Failed && radio.connects==3);
    radio.configOK=true;
    f.send("/api/forget","{}");
    c.reset();
    poll(80007);
    assert(s.link==Link::Off && !s.ip[0] && radio.connects==3);
    std::puts("PASS simulated station timeouts, cooldown, disconnect, configure failure, retry, timer wrap and forget");
}
void picker() {
    NetworkList result;
    for (const auto* skip:{""," ","FUGUANG-TEST","\xc1\x80","\x7f","a\nb","a\x1b","123456789012345678901234567890123"})
        result.add(skip,-47,true,true,"FUGUANG-TEST");
    assert(!result.count);
    result.add("A",-42,false,false,"own");
    result.add("中文",-81,true,true,"own");
    result.add("A",-74,true,true,"own");
    result.add("中文",-55,true,true,"own");
    result.add("中文",-78,true,true,"own");
    result.add("B",-15,true,false,"own");
    assert(result.count==3 && std::string(result.items[0].name)=="中文" && result.items[0].rssi==-55);
    assert(!strcmp(result.items[1].name,"A") && result.items[1].rssi==-74 && result.items[1].supported);
    assert(!result.items[2].supported);
    char out[Nearby::bytes];
    assert(!result.encode(out,12));
    for (int i=0;i<60;i++) {
        auto name=std::to_string(100+i)+std::string(29,'"');
        result.add(name.c_str(),-70+i,true,true,"own");
    }
    assert(result.count==24 && result.items[0].rssi==-11 && result.items[23].rssi==-34);
    assert(result.encode(out,sizeof out));
    auto* root=cJSON_Parse(out);assert(root);
    const auto* networks=cJSON_GetObjectItem(root,"networks");
    assert(cJSON_GetArraySize(networks)==24);
    assert(std::string(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetArrayItem(networks,0),"ssid")))==std::string("159")+std::string(29,'"'));
    cJSON_Delete(root);
    Nearby scan;
    Settings s;
    assert(scan.request(s,"{}",2,UINT32_MAX-104,out).status==200);
    scan.finish(true,NetworkList{},UINT32_MAX-102);
    assert(scan.request(s,R"({"poll":true})",13,0,out).status==200 && !strcmp(out,R"({"status":"ready","networks":[]})"));
    assert(scan.request(s,"{}",2,60,out).status==429);
    assert(scan.request(s,"{}",2,1850,out).status==200);
    puts("PASS nearby picker, deduplication, UTF-8, max length, hostile names, escaping, empty lists and timer wrap");
}
void diagnostics() {
    Fixture f;Connection c; Radio r;auto& state=f.state;
    for (auto issue:{Issue::Auth,Issue::Missing,Issue::Security,Issue::Weak,Issue::Full,Issue::Dhcp,Issue::Timeout,Issue::Other}) {
        f.send("/api/wifi",R"({"ssid":"example","password":"test-only"})");
        c.reset(); c.poll(state,r,10);
        assert(state.issue==Issue::None && state.link==Link::Connecting);
        if (issue==Issue::Dhcp || issue==Issue::Timeout)
            c.poll(state,r,20011,Issue::None,issue==Issue::Dhcp);
        else c.poll(state,r,50,issue);
        assert(state.link==Link::Failed && state.issue==issue);
        char out[512];
        assert(encodeState(state,out,sizeof out,false) && strstr(out,"\"reason\":") && !strstr(out,"test-only"));
        if (issue==Issue::Auth) assert(strstr(out,"认证"));
        if (issue==Issue::Missing) assert(strstr(out,"2.4 GHz"));
        if (issue==Issue::Dhcp) assert(strstr(out,"DHCP"));
        c.reset();c.poll(state,r,30000);
        r.online=true;
        c.poll(state,r,30050);
        assert(state.link==Link::Connected && state.issue==Issue::None);
        assert(encodeState(state,out,sizeof out,false) && !strstr(out,"reason"));
        r.online=false;
    }
    puts("PASS 8 connection diagnostics, DHCP vs association, correction and successful reconnect");
}
} // namespace
int main() { controls(); wifi(); link(); picker(); diagnostics(); }
