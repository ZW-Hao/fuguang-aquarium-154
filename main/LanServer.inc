// SPDX-License-Identifier: MIT
// Internal to portal.cpp. Authorize only clients of this device AP or paired clients on the local subnet.
bool address4(const sockaddr_storage& storage,uint32_t& ip) {
    if (storage.ss_family==AF_INET) {
        ip=reinterpret_cast<const sockaddr_in*>(&storage)->sin_addr.s_addr; return true;
    }
#if CONFIG_LWIP_IPV6
    if (storage.ss_family==AF_INET6) {
        const auto& raw=reinterpret_cast<const sockaddr_in6*>(&storage)->sin6_addr;
        static const uint8_t mapped[]={0,0,0,0,0,0,0,0,0,0,255,255};
        if (memcmp(&raw,mapped,12)) return false;
        memcpy(&ip,reinterpret_cast<const uint8_t*>(&raw)+12,4); return true;
    }
#endif
    return false;
}
bool isApClient(uint32_t peer) {
    wifi_sta_list_t list{};
    wifi_sta_mac_ip_list_t clients{};
    if (esp_wifi_ap_get_sta_list(&list)!=ESP_OK ||
        esp_wifi_ap_get_sta_list_with_ip(&list,&clients)!=ESP_OK) return false;
    for (int i=0;i<clients.num;i++) if (clients.sta[i].ip.addr==peer) return true;
    return false;
}
struct Gate {
    lan::Path path=lan::Path::Invalid;
    int slot=-1;
    bool authorized() const {
        return path==lan::Path::Hotspot || (path==lan::Path::Station && slot>=0);
    }
};
Gate inspectRequest(httpd_req_t* req) {
    char host[48]{},origin[64]{},cookie[768]{};
    if (!header(req,"Host",host) || !header(req,"Origin",origin)) return {};
    int sock=httpd_req_to_sockfd(req);
    sockaddr_storage local{},remote{};
    socklen_t l=sizeof(local),r=sizeof(remote);
    uint32_t dest=0,peer=0;
    if (sock<0 || getsockname(sock,reinterpret_cast<sockaddr*>(&local),&l) ||
        getpeername(sock,reinterpret_cast<sockaddr*>(&remote),&r) ||
        !address4(local,dest) || !address4(remote,peer)) return {};
    esp_netif_ip_info_t a{},s{};
    if (!hotspot || esp_netif_get_ip_info(hotspot,&a)!=ESP_OK || !a.ip.addr) return {};
    if (station && esp_netif_is_netif_up(station) && esp_netif_get_ip_info(station,&s)!=ESP_OK) return {};
    const bool member=dest==a.ip.addr && isApClient(peer);
    auto path=lan::classify(dest,peer,a.ip.addr,a.netmask.addr,s.ip.addr,s.netmask.addr,member);
    if (path==lan::Path::Invalid) return {};
    char address[16]{};
    esp_ip4_addr_t ip{};ip.addr=dest;
    snprintf(address,sizeof(address),IPSTR,IP2STR(&ip));
    if (!lan::originMatches(address,host,origin)) return {};
    if (path==lan::Path::Hotspot) return {path,-1};
    if (!header(req,"Cookie",cookie)) return {};
    Lock lock(access);
    if (!settings.wlan || settings.link!=Link::Connected || strcmp(address,settings.ip)) return {};
    return {path,sessions.find(cookie)};
}
uint64_t secondsNow() { return uint64_t(esp_timer_get_time())/1000000; }
esp_err_t login(httpd_req_t* req,const char* body,size_t n) {
    char pin[9]{},token[33]{},setCookie[128]{};
    if (!lan::digits(body,n,pin)) return reject(req,400,"请输入 8 位数字。");
    int status;
    {
        Lock lock(access);
        status=challenge.consume(secondsNow(),pin);
        if (status==200 && (!settings.wlan || settings.link!=Link::Connected)) status=403;
        if (status==200) {
            uint8_t rng[16];
            esp_fill_random(rng,sizeof(rng));
            for (int i=0;i<16;i++) snprintf(token+2*i,3,"%02x",rng[i]);
            auto next=sessions;
            next.append(token);
            if (!saveSessions(next)) status=503;
            else opened.store(true);
        }
    }
    if (status!=200) return reject(req,status,"配对失败，请检查配对码或稍后重试。");
    snprintf(setCookie,sizeof(setCookie),"fg24=%s; Max-Age=2592000; Path=/; HttpOnly; SameSite=Strict",token);
    httpd_resp_set_hdr(req,"Set-Cookie",setCookie);
    return httpd_resp_sendstr(req,"{\"ok\":true}");
}
esp_err_t logout(httpd_req_t* req,int slot) {
    bool ok=false;
    if (slot>=0) {
        Lock lock(access);
        auto next=sessions;
        next.remove(slot);
        ok=saveSessions(next);
    }
    if (!ok) return reject(req,503,"无法注销，请重试。");
    httpd_resp_set_hdr(req,"Set-Cookie","fg24=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");
    return httpd_resp_sendstr(req,"{\"ok\":true}");
}
