// SPDX-License-Identifier: MIT
// Simulate only the IDF peripherals. No socket, network, credentials, serial or device.
#include "Lan.hpp"
#include "ConnectKey.hpp"
#include "Link.hpp"
#include "Nearby.hpp"
#include <arpa/inet.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace blue {
namespace {
using std::string;
using std::map;
using Lock=std::lock_guard<std::mutex>;
std::mutex access;
Settings settings;
std::atomic<int> hue{0};
Connection connection;
Nearby nearby;
lan::Sessions sessions,committed,staged;
lan::Challenge challenge;
std::atomic<bool> opened{false};
int store=1;
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NOT_FOUND=2;
#include "radio_fixture.inc"
uint64_t seconds=400;
uint32_t nowMs(){return uint32_t(seconds*1000);}
int64_t esp_timer_get_time(){return int64_t(seconds)*1000000;}

void esp_fill_random(void* p,size_t size){
    static uint8_t serial=0;
    memset(p,++serial,size);
}
bool failWrite=false,failCommit=false;
Home stagedWifi,storedWifi;
static_assert(sizeof(Home)==97 && sizeof(lan::Sessions)==132);
esp_err_t nvs_set_blob(int,const char* name,const void* data,size_t n) {
    if (failWrite) return ESP_FAIL;
    assert(!strcmp(name,"network31") && n==sizeof(Home)+sizeof(staged));
    memcpy(&stagedWifi,data,sizeof(Home));
    memcpy(&staged,static_cast<const char*>(data)+sizeof(Home),sizeof(staged));
    return ESP_OK;
}
esp_err_t nvs_get_blob(int,const char* name,void* data,size_t* n) {
    assert(!strcmp(name,"network31") && *n==sizeof(Home)+sizeof(committed));
    memcpy(data,&storedWifi,sizeof(Home));
    memcpy(static_cast<char*>(data)+sizeof(Home),&committed,sizeof(committed));
    return ESP_OK;
}
uint16_t stagedHue=0,storedHue=0;
bool stagedHueSet=false,hasHue=false,failInit=false,failOpen=false;
constexpr int NVS_READWRITE=1;
int nvs_flash_init(){return failInit?ESP_FAIL:ESP_OK;}
int nvs_open(const char* name,int mode,int* out){
    assert(!strcmp(name,"blue33866") && mode==NVS_READWRITE);
    if (failOpen) return ESP_FAIL;
    *out=1;
    return ESP_OK;
}
int nvs_get_u16(int handle,const char* name,uint16_t* result){
    assert(handle==1 && !strcmp(name,"hue"));
    if (!hasHue) return ESP_ERR_NOT_FOUND;
    *result=storedHue;
    return ESP_OK;
}
int nvs_commit(int){
    if (failCommit)return ESP_FAIL;
    if (stagedHueSet) {storedHue=stagedHue;hasHue=true;stagedHueSet=false;}
    storedWifi=stagedWifi;
    committed=staged;
    return ESP_OK;
}
int nvs_set_u16(int handle,const char* name,uint16_t value){
    assert(handle==1 && !strcmp(name,"hue"));
    if (failWrite) return ESP_FAIL;
    stagedHue=value;
    stagedHueSet=true;
    return ESP_OK;
}
const char html[]="control-page",pairStart[]="pair-page",picture[]="image";
const char *htmlEnd=html+strlen(html), *pairEnd=pairStart+strlen(pairStart), *pictureEnd=picture+strlen(picture);

constexpr int HTTP_GET=0,HTTP_POST=1;
constexpr const char *apAddress="192.168.4.1",*stationAddress="192.0.2.47";
constexpr const char *apPhone="192.168.4.23",*homePhone="192.0.2.155";
uint32_t ip4(const char* ip){
    in_addr a{};
    assert(inet_pton(AF_INET,ip,&a)==1);
    return a.s_addr;
}
struct esp_ip4_addr_t{uint32_t addr;};
struct esp_netif_ip_info_t {esp_ip4_addr_t ip,netmask;};
struct Interface{const char* addr;bool up=true,fail=false;};
Interface netAP{apAddress},netSTA{stationAddress};
Interface *hotspot=&netAP,*station=&netSTA;
int esp_netif_get_ip_info(Interface *i,esp_netif_ip_info_t* out){
    if(i->fail)return ESP_FAIL;
    out->ip.addr=ip4(i->addr);
    out->netmask.addr=ip4("255.255.255.0");
    return ESP_OK;
}
bool esp_netif_is_netif_up(Interface* i){return i->up;}
struct wifi_sta_list_t{};
struct wifi_sta_mac_ip_list_t {int num;struct {esp_ip4_addr_t ip;} sta[2];};
int apError=0;
int esp_wifi_ap_get_sta_list(wifi_sta_list_t*){return apError==1?ESP_FAIL:ESP_OK;}
int esp_wifi_ap_get_sta_list_with_ip(wifi_sta_list_t*,wifi_sta_mac_ip_list_t* clients){
    clients->num=2;
    clients->sta[0].ip.addr=ip4("192.168.4.116");
    clients->sta[1].ip.addr=ip4(apPhone);
    return apError==2?ESP_FAIL:ESP_OK;
}

struct httpd_req_t {
    const char* uri;
    int method;
    size_t content_len,offset=0;
    string data,out;
    map<string,string> headers,response;
    int status=200;
    explicit httpd_req_t(const char* path="/api/state",string body=""):
        uri(path),method(body.empty()?HTTP_GET:HTTP_POST),content_len(body.size()),data(std::move(body)){
        host(stationAddress);
        if(method==HTTP_POST)headers["Content-Type"]="application/json";
    }
    void host(const string& name){headers["Host"]=name;headers["Origin"]="http://"+name;}
};
size_t httpd_req_get_hdr_value_len(httpd_req_t* req,const char* key){
    const auto it=req->headers.find(key);
    return it==req->headers.end()?0:it->second.size();
}
int httpd_req_get_hdr_value_str(httpd_req_t* req,const char* key,char* dst,size_t n){
    auto it=req->headers.find(key);
    if(it==req->headers.end())return ESP_ERR_NOT_FOUND;
    assert(it->second.size()<n);
    strcpy(dst,it->second.c_str());
    return ESP_OK;
}
int httpd_req_recv(httpd_req_t* req,char* buf,size_t n){
    n=std::min({n,size_t(3),req->data.size()-req->offset});
    if(!n)return -1;
    memcpy(buf,req->data.data()+req->offset,n);
    req->offset+=n;
    return int(n);
}
void httpd_resp_set_hdr(httpd_req_t* req,const char* name,const char* value){
    req->response[name]=value;
}
void httpd_resp_set_type(httpd_req_t* req,const char* val){req->response["Content-Type"]=val;}
void httpd_resp_set_status(httpd_req_t* req,const char* val){req->status=std::atoi(val);}
int httpd_resp_send(httpd_req_t* req,const char* data,size_t n){req->out.assign(data,n);return ESP_OK;}
int httpd_resp_sendstr(httpd_req_t* req,const char* data){return httpd_resp_send(req,data,strlen(data));}
int socketError=0;
const char *dest=stationAddress,*source=homePhone;
bool mapped=false,ipv6=false;
int httpd_req_to_sockfd(httpd_req_t*){return socketError==1?-1:10;}
int endpoint(const char* ip,sockaddr* data,socklen_t* bytes){
    if(mapped||ipv6){
        sockaddr_in6 addr{};
        addr.sin6_family=AF_INET6;
        const auto text=ipv6?string("2001:db8::1"):string("::ffff:")+ip;
        assert(inet_pton(AF_INET6,text.c_str(),&addr.sin6_addr)==1);
        assert(*bytes>=sizeof(addr));
        memcpy(data,&addr,sizeof(addr));*bytes=sizeof(addr);
    }else{
        sockaddr_in addr{};
        addr.sin_family=AF_INET;
        addr.sin_addr.s_addr=ip4(ip);
        assert(*bytes>=sizeof(addr));
        memcpy(data,&addr,sizeof(addr));*bytes=sizeof(addr);
    }
    return 0;
}
int localName(int,sockaddr* addr,socklen_t* bytes){return socketError==2?-1:endpoint(dest,addr,bytes);}
int peerName(int,sockaddr* addr,socklen_t* bytes){return socketError==3?-1:endpoint(source,addr,bytes);}
#define IPSTR "%d.%d.%d.%d"
#define IPBYTE(v,n) reinterpret_cast<const unsigned char*>(&(v)->addr)[n]
#define IP2STR(v) IPBYTE(v,0), IPBYTE(v,1), IPBYTE(v,2), IPBYTE(v,3)
#define CONFIG_LWIP_IPV6 1
#define getsockname localName
#define getpeername peerName
#include "production.inc"
bool portalAccess(httpd_req_t* r) { return r && inspectRequest(r).authorized(); }
#undef getsockname
#undef getpeername

int count=0;
httpd_req_t sendToHandler(httpd_req_t request,int expected=200) {
    auto err=handle(&request);
    ++count;
    if(request.status!=expected)std::fprintf(stderr,"Request %d %s expected %d got %d\n",count,request.uri,expected,request.status);
    assert(request.status==expected && err==(expected==200?ESP_OK:ESP_FAIL));
    assert(request.response.at("Cache-Control")=="no-store");
    if(expected!=200)assert(!request.response.count("Set-Cookie") && request.out.find(settings.token)==string::npos);
    return request;
}
void selectPath(bool ap){
    dest=ap?apAddress:stationAddress;
    source=ap?apPhone:homePhone;
}
void connected() {
    settings.wlan=true;settings.link=Link::Connected;
    strcpy(settings.ip,stationAddress);
}
void routing() {
    httpd_req_t r;
    assert(!portalAccess(nullptr) && !portalAccess(&r));
    assert(inspectRequest(&r).path==lan::Path::Station);
    sendToHandler(r,401);
    r.headers.erase("Origin");
    sendToHandler(r,401);
    r.host("192.0.2.47:80");
    sendToHandler(r,401);
    for(const auto bad:{"","192.168.4.1","192.0.2.47:81","example.invalid"}){
        r.host(bad);sendToHandler(r,403);
    }
    r.host(stationAddress);
    for(const auto bad:{"null","https://192.0.2.47","http://192.168.4.1","http://example.invalid"}){
        r.headers["Origin"]=bad;sendToHandler(r,403);
    }
    r.host(stationAddress);
    r.headers["Cookie"]=string(768,'!');
    sendToHandler(r,403);r.headers.clear();r.host(stationAddress);
    for(socketError=1;socketError<=3;socketError++)sendToHandler(r,403);
    socketError=0;
    mapped=true;sendToHandler(r,401);mapped=false;
    ipv6=true;sendToHandler(r,403);ipv6=false;
    source="198.51.100.4";sendToHandler(r,403);
    source=stationAddress;sendToHandler(r,403);
    selectPath(false);
    netSTA.fail=true;sendToHandler(r,403);netSTA.fail=false;
    netSTA.up=false;sendToHandler(r,403);netSTA.up=true;
    settings.link=Link::Connecting;sendToHandler(r,403);
    connected();settings.wlan=false;sendToHandler(r,403);
    connected();strcpy(settings.ip,"192.0.2.77");sendToHandler(r,403);
    connected();
    assert(!opened.load());
    assert(sendToHandler(httpd_req_t("/")).out=="pair-page");
    assert(!opened.load());
    sendToHandler(httpd_req_t("/fish.png"),401);
    selectPath(true);r.host(apAddress);
    assert(portalAccess(&r));
    for(bool b:{false,true}){
        mapped=b;
        assert(sendToHandler(r).out.find(settings.token)!=string::npos);
    }
    mapped=false;
    for(apError=1;apError<=2;apError++)sendToHandler(r,403);
    apError=0;source="192.168.4.114";sendToHandler(r,403);
    source=homePhone;sendToHandler(r,403);
    selectPath(true);
    httpd_req_t pair("/api/pair",R"({"pin":"01234567"})");
    pair.host(apAddress);sendToHandler(pair,403);
    selectPath(false);
    puts("PASS AP membership, IPv4 and IPv4-mapped IPv6, native IPv6 rejection, subnet, netif/socket failures, Host/Origin, pairing page and protected state");
}
httpd_req_t authorized(const string& cookie,const char* path="/api/state",string body=""){
    httpd_req_t r(path,std::move(body));
    r.headers["Cookie"]=cookie;
    r.headers["X-FG-Token"]=settings.token;
    return r;
}
const char loginBody[]=R"({"pin":"01234567"})";
string loginOnce() {
    challenge.issue(seconds,1234567);
    auto r=sendToHandler(httpd_req_t("/api/pair",loginBody));
    string value=r.response.at("Set-Cookie");
    assert(r.out==R"({"ok":true})" && opened.load());
    assert(value.find("fg24=")==0 && value.find(';')==37);
    assert(value.substr(37)=="; Max-Age=2592000; Path=/; HttpOnly; SameSite=Strict");
    auto cookie=value.substr(0,37);
    assert(committed.valid() && committed.find(cookie.c_str())==0);
    return cookie;
}
void searches() {
    selectPath(true);
    auto req=[](string body) {
        auto r=authorized("","/api/scan",std::move(body));r.host(apAddress);return r;
    };
    auto start=req("{}"), poll=req(R"({"poll":true})");
    auto forged=start;forged.headers.erase("X-FG-Token");
    sendToHandler(forged,403);
    sendToHandler(req(R"({"poll":false})"),400);
    sendToHandler(poll,409);
    settings.link=Link::Connecting;
    sendToHandler(start,409);
    assert(!nearby.pending());
    connected();
    for (auto request:{start,start,poll}) {
        auto r=sendToHandler(request);
        assert(r.out==R"({"status":"scanning","networks":[]})");
    }
    assert(nearby.pending());
    NetworkList list;
    list.add("家里的网络",-49,true,true,settings.ap);
    list.add("Cafe",-72,false,false,settings.ap);
    nearby.finish(true,list,nowMs());
    auto res=sendToHandler(poll);
    assert(res.out==R"({"status":"ready","networks":[{"ssid":"家里的网络","rssi":-49,"secure":true,"supported":true},{"ssid":"Cafe","rssi":-72,"secure":false,"supported":false}]})");
    assert(res.out.find(settings.token)==string::npos && res.out.find(settings.home.password)==string::npos);
    sendToHandler(start,429);seconds+=2;
    sendToHandler(start);nearby.finish(false,list,nowMs());
    sendToHandler(poll,503);
    seconds+=31;sendToHandler(poll,409);
    selectPath(false);
    puts("PASS AP-only scans, auth, connecting conflict, coalesced start, polling, exact JSON, rate limit, error and expiry");
}
void pairing() {
    httpd_req_t valid("/api/pair",loginBody);
    sendToHandler(valid,403);
    challenge.issue(seconds,1234567);
    auto invalid=valid;
    invalid.headers["Content-Type"]="text/plain";
    sendToHandler(invalid,403);
    invalid=valid;invalid.headers["Origin"]="http://example.invalid";
    sendToHandler(invalid,403);
    invalid=valid;invalid.content_len++;
    sendToHandler(invalid,400);
    invalid=valid;invalid.content_len=maxBody+1;
    sendToHandler(invalid,403);
    for(const auto bad:{"{}",R"({"pin":12345678})",R"({"pin":"0123456!"})",R"({"pin":"01234567" })"})
        sendToHandler(httpd_req_t("/api/pair",bad),400);
    seconds+=120;
    sendToHandler(valid,403);
    challenge.issue(seconds,1234567);
    httpd_req_t wrong("/api/pair",R"({"pin":"01234568"})");
    for(int i=0;i<4;i++)sendToHandler(wrong,403);
    sendToHandler(wrong,429);sendToHandler(valid,429);
    challenge.issue(seconds,1234567);
    seconds+=59;sendToHandler(valid,429);seconds++;
    failWrite=true;sendToHandler(valid,503);failWrite=false;
    sendToHandler(valid,403);
    challenge.issue(seconds,1234567);
    failCommit=true;sendToHandler(valid,503);failCommit=false;
    assert(!sessions.key[0][0] && !committed.key[0][0] && !opened.load());
    sendToHandler(valid,403);
    puts("PASS malformed, partial, oversized, expired or incorrect pairing, throttling and NVS error paths");
}
void rebootColor(int value) {
    settings.hue=0; hue.store(0); store=0; stagedHueSet=false;
    assert(loadHue()==value && liveHue()==value && settings.hue==value);
}
void colorStartup(){
    failInit=true; rebootColor(0); assert(!store);
    failInit=false; failOpen=true; rebootColor(0); assert(!store);
    failOpen=false; rebootColor(0); assert(store);
    hasHue=true;
    for (auto invalid:{360,65535}) {storedHue=invalid;rebootColor(0);}
    for (int i=0;i<360;++i) {assert(board.saveHue(i));rebootColor(i);}
    assert(board.saveHue(0));rebootColor(0);
    puts("PASS production loadHue/liveHue, blank, invalid, unavailable and 360 simulated NVS reboots");
}
void controls(const string& cookie) {
    auto r=authorized(cookie);assert(portalAccess(&r));
    sendToHandler(httpd_req_t("/api/pair",loginBody),403);
    assert(sendToHandler(authorized(cookie,"/")).out=="control-page");
    assert(sendToHandler(authorized(cookie,"/fish.png")).out=="image");
    mapped=true;
    assert(sendToHandler(authorized("other=test; "+cookie+"; end=test")).out.find(settings.token)!=string::npos);
    mapped=false;
    sendToHandler(authorized(cookie+"; "+cookie),401);
    sendToHandler(authorized(cookie+"x"),401);
    auto update=authorized(cookie,"/api/light",R"({"hue":45})");
    auto unauth=update;unauth.headers.erase("Cookie");sendToHandler(unauth,401);
    unauth=update;unauth.headers.erase("X-FG-Token");sendToHandler(unauth,403);
    unauth=update;unauth.headers["Origin"]="http://example.invalid";sendToHandler(unauth,403);
    assert(settings.hue==0);
    update.headers["Content-Type"]="application/json; charset=utf-8";
    sendToHandler(update);assert(settings.hue==45);
    assert(hue.load()==45);
    failCommit=true;
    sendToHandler(authorized(cookie,"/api/light",R"({"hue":81})"),503);
    failCommit=false;
    assert(settings.hue==45 && hue.load()==45);
    rebootColor(45);
    for(const auto path:{"/api/wifi","/api/forget","/api/scan"})
        sendToHandler(authorized(cookie,path,"{}"),403);
    assert(sendToHandler(authorized(cookie)).out.find(R"("lan":true)")!=string::npos);
    puts("PASS single-use pairing, authorized state, color change, setup isolation and control tokens");
}
void lifecycle(const string& oldest) {
    string others[4];
    for(auto& cookie:others)cookie=loginOnce();
    sendToHandler(authorized(oldest),401);
    sessions={};
    sendToHandler(authorized(others[0]),401);
    sessions=committed;
    for(const auto& cookie:others)sendToHandler(authorized(cookie));
    auto logoutRequest=authorized(others[1],"/api/logout","{}");
    sendToHandler(authorized(others[1],"/api/logout","[]"),403);
    auto wrong=logoutRequest;wrong.headers.erase("X-FG-Token");
    sendToHandler(wrong,403);
    failCommit=true;sendToHandler(logoutRequest,503);failCommit=false;
    sendToHandler(authorized(others[1]));
    auto done=sendToHandler(logoutRequest);
    assert(done.out==R"({"ok":true})" && done.response.at("Set-Cookie").find("fg24=; Max-Age=0;")==0);
    sessions=committed;
    sendToHandler(logoutRequest,401);
    sendToHandler(authorized(others[1]),401);
    for(int i:{0,2,3})sendToHandler(authorized(others[i]));
    selectPath(true);
    auto apLight=authorized("","/api/light",R"({"hue":90})");
    apLight.host(apAddress);sendToHandler(apLight);assert(settings.hue==90);
    assert(hue.load()==90);
    rebootColor(90);
    auto state=authorized("");
    state.host(apAddress);
    assert(sendToHandler(state).out.find(R"("lan":false)")!=string::npos);
    logoutRequest.host(apAddress);sendToHandler(logoutRequest,403);
    auto forget=authorized("","/api/forget","{}");
    forget.host(apAddress);
    challenge.issue(seconds,1234567);
    failCommit=true;
    sendToHandler(forget,503);
    failCommit=false;
    loadNetwork();
    assert(settings.link==Link::Connecting && !strcmp(settings.home.ssid,"test-net"));
    assert(sessions.find(others[0].c_str())>=0);
    sendToHandler(forget);
    loadNetwork();
    assert(!settings.home.ssid[0] && !settings.home.password[0]);
    assert(settings.link==Link::Off && !committed.key[0][0]);
    selectPath(false);connected();sessions=committed;
    sendToHandler(httpd_req_t("/api/pair",loginBody),403);
    for(const auto& cookie:others)sendToHandler(authorized(cookie),401);
    puts("PASS four-session eviction, session reload, logout and hotspot revocation");
}
} // namespace
} // namespace blue
int main() {
    using namespace blue;
    testRadio();
    colorStartup();
    strcpy(settings.token,"control-token-fixture");
    strcpy(settings.ap,"FUGUANG-TEST");
    strcpy(settings.home.ssid,"test-net");
    strcpy(settings.home.password,"example-only");
    ConnectKey key;
    for (int i=0;i<10;++i) assert(!key.sample(true));
    for (int i=0;i<3;++i) assert(!key.sample(false));
    assert(!key.sample(true) && !key.sample(false));
    assert(!key.sample(true) && !key.sample(true) && key.sample(true));
    for (int i=0;i<100;++i) assert(!key.sample(true));
    Overlay view;
    view.tick(0,false,false,false);assert(view.mode==Overlay::Hidden);
    view.tick(1,true,false,false);assert(view.mode==Overlay::Hotspot);
    view.tick(2,true,false,false);assert(view.mode==Overlay::Hidden);
    view.tick(3,true,false,true);assert(view.mode==Overlay::Lan);
    view.tick(5,true,false,true);assert(view.mode==Overlay::Hotspot);
    view.tick(6,false,true,true);assert(view.mode==Overlay::Hidden);
    view.tick(UINT32_MAX-3000,true,false,true);
    view.tick(500,false,false,true);assert(view.mode==Overlay::Lan);
    view.tick(58000,false,false,true);assert(view.mode==Overlay::Hidden);
    puts("PASS + debounce, ignore held during reset, LAN/AP/hidden, return after pairing, 60s timeout and wrap");
    connected();
    routing();
    searches();
    pairing();
    controls(loginOnce());
    lifecycle(string("fg24=")+sessions.key[0]);
    printf("PASS %d simulated requests through the production handler (%s)\n",count,"33866");
}
