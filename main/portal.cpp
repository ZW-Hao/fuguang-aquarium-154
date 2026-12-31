// SPDX-License-Identifier: MIT
#include "portal.hpp"
#include "Control.hpp"
#include "ConnectKey.hpp"
#include "Lan.hpp"
#include "Link.hpp"
#include "Nearby.hpp"
#include "Pair.hpp"
#include "esp_wifi_ap_get_sta_list.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "bootloader_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace blue {
namespace {
constexpr gpio_num_t plus=GPIO_NUM_4;
extern const char html[] asm("_binary_index_html_start");
extern const char htmlEnd[] asm("_binary_index_html_end");
extern const char picture[] asm("_binary_coal_png_start");
extern const char pictureEnd[] asm("_binary_coal_png_end");

extern const char pairStart[] asm("_binary_lan_html_start");
extern const char pairEnd[] asm("_binary_lan_html_end");
Settings settings;
lan::Sessions sessions;
lan::Challenge challenge;

Pair pairing;
std::atomic<int> hue{0};
std::atomic<bool> keyPressed{false};
std::mutex access;
using Lock=std::lock_guard<std::mutex>;
uint32_t nowMs() { return uint32_t(esp_timer_get_time()/1000); }
Connection connection;
Nearby nearby;
#include "Radio.inc"
esp_netif_t* station;
esp_netif_t* hotspot;
nvs_handle_t store;
httpd_handle_t server;

std::atomic<bool> ready{false},opened{false};
// The saved network and its browser grants must change together. A failed
// attempt to replace the network should not sign out the current browsers.
struct NetworkRecord {
    Home home;
    lan::Sessions paired;
};
bool persistNetwork(const Home& next,const lan::Sessions& grants) {
    NetworkRecord record{next,grants};
    if (!store || nvs_set_blob(store,"network31",&record,sizeof(record))!=ESP_OK ||
        nvs_commit(store)!=ESP_OK) return false;
    sessions=grants;
    return true;
}
bool saveSessions(const lan::Sessions& grants) {
    return persistNetwork(settings.home,grants);
}
void loadNetwork() {
    NetworkRecord saved{};
    size_t n=sizeof(saved);
    settings.home={};
    settings.link=Link::Off;
    sessions={};
    if (nvs_get_blob(store,"network31",&saved,&n)!=ESP_OK ||
        n!=sizeof(saved) || !saved.home.valid()) return;
    settings.home=saved.home;
    if (saved.paired.valid()) sessions=saved.paired;
    settings.link=Link::Connecting;
}

struct Board final: Driver {
    bool saveHue(int angle) override {
        return store && angle>=0 && angle<360 &&
               nvs_set_u16(store,"hue",uint16_t(angle))==ESP_OK && nvs_commit(store)==ESP_OK;
    }
    bool saveHome(const Home& next) override {
        if (!persistNetwork(next,{})) return false;
        challenge.clear();
        connection.reset();
        return true;
    }
    bool disconnect() {
        const auto result=esp_wifi_disconnect();
        return result==ESP_OK || result==ESP_ERR_WIFI_NOT_CONNECT;
    }
    bool configure(const Home& home) {
        if (!disconnect()) return false;
        wifi_config_t c{};
        if (home.ssid[0]) {
            memcpy(c.sta.ssid,home.ssid,strlen(home.ssid));
            memcpy(c.sta.password,home.password,strlen(home.password));
            c.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;
            c.sta.sort_method=WIFI_CONNECT_AP_BY_SIGNAL;
            c.sta.threshold.rssi=-127;
            c.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
            c.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
            c.sta.pmf_cfg.capable=true;
        }
        const auto status=esp_wifi_set_config(WIFI_IF_STA,&c);
        return status==ESP_OK;
    }
    bool connect() {
        associated.store(false);
        disconnectIssue.store(Issue::None);
        return esp_wifi_connect()==ESP_OK;
    }
    bool address(const Home& home,char* out) {
        wifi_ap_record_t ap{};
        esp_netif_ip_info_t info{};
        if (!esp_netif_is_netif_up(station) || esp_wifi_sta_get_ap_info(&ap)!=ESP_OK ||
            strncmp(reinterpret_cast<const char*>(ap.ssid),home.ssid,32) ||
            esp_netif_get_ip_info(station,&info)!=ESP_OK || !info.ip.addr) return false;
        snprintf(out,16,IPSTR,IP2STR(&info.ip));
        return true;
    }
} board;

bool initSettings() {
    loadNetwork();
    uint8_t mac[6]{};
    if (esp_read_mac(mac,ESP_MAC_WIFI_SOFTAP)!=ESP_OK) return false;
    snprintf(settings.ap,sizeof(settings.ap),"FUGUANG-%02X%02X",mac[4],mac[5]);

    // Use real hardware entropy before starting the radio, ADC or I2S.
    uint8_t random[16];
    bootloader_random_enable();
    esp_fill_random(random,sizeof(random));
    bootloader_random_disable();
    for (int i=0;i<16;i++) snprintf(settings.token+2*i,3,"%02x",random[i]);
    // The legacy per-device apKey is intentionally ignored, without clearing NVS.
    return pairing.prepare(settings.ap);
}

bool initRadio() {
    if (esp_netif_init()!=ESP_OK || esp_event_loop_create_default()!=ESP_OK) return false;
    // The convenience constructors abort on allocation or binding failure.
    // Keep a functioning aquarium even if the network cannot start.
    esp_netif_config_t apCfg=ESP_NETIF_DEFAULT_WIFI_AP();
    esp_netif_config_t staCfg=ESP_NETIF_DEFAULT_WIFI_STA();
    hotspot=esp_netif_new(&apCfg);
    station=esp_netif_new(&staCfg);
    if (!hotspot || !station || esp_netif_attach_wifi_ap(hotspot)!=ESP_OK ||
        esp_wifi_set_default_wifi_ap_handlers()!=ESP_OK ||
        esp_netif_attach_wifi_station(station)!=ESP_OK ||
        esp_wifi_set_default_wifi_sta_handlers()!=ESP_OK) return false;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init)!=ESP_OK ||
        esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK ||
        esp_wifi_set_mode(WIFI_MODE_APSTA)!=ESP_OK) return false;
    wifi_config_t c{};
    memcpy(c.ap.ssid,settings.ap,12);
    c.ap.ssid_len=12;
    memcpy(c.ap.password,hotspotKey,sizeof(hotspotKey));
    c.ap.channel=1;
    c.ap.max_connection=2;
    c.ap.authmode=WIFI_AUTH_WPA2_PSK;
    c.ap.pmf_cfg.capable=true;
    if (esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,stationEvent,nullptr)!=ESP_OK ||
        esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,stationEvent,nullptr)!=ESP_OK)
        return false;
    return esp_wifi_set_config(WIFI_IF_AP,&c)==ESP_OK && esp_wifi_start()==ESP_OK;
}


#include "Api.inc"
// esp_wifi_start returns before the default WIFI_EVENT_AP_START handler
// necessarily adds the netif. Never bind HTTP to an unnamed interface.
bool accessPointReady() {
    for (int i=0; i<160; ++i) {
        esp_netif_dhcp_status_t dhcp{};
        esp_netif_ip_info_t info{};
        if (esp_netif_is_netif_up(hotspot) &&
            esp_netif_dhcps_get_status(hotspot,&dhcp)==ESP_OK && dhcp==ESP_NETIF_DHCP_STARTED &&
            esp_netif_get_ip_info(hotspot,&info)==ESP_OK &&
            info.ip.addr==ESP_IP4TOADDR(192,168,4,1)) return true;
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    return false;
}
bool startHttp() {
    // One listener. inspectRequest verifies the actual socket before serving any route.
    httpd_config_t config=HTTPD_DEFAULT_CONFIG();
    config.max_resp_headers=12;
    config.stack_size=16384;
    config.max_open_sockets=5;
    config.lru_purge_enable=true;
    config.recv_wait_timeout=7;
    config.send_wait_timeout=6;
    const char* paths[]={"/","/fish.png","/api/state","/api/light","/api/wifi",
                         "/api/forget","/api/pair","/api/logout","/api/scan"};
    config.max_uri_handlers=sizeof(paths)/sizeof(paths[0]);
    if (httpd_start(&server,&config)!=ESP_OK) return false;
    for (size_t i=0;i<sizeof(paths)/sizeof(paths[0]);++i) {
        httpd_uri_t def{};
        def.uri=paths[i];
        def.method=i<3 ? HTTP_GET : HTTP_POST;
        def.handler=handle;
        if (httpd_register_uri_handler(server,&def)!=ESP_OK) {
            httpd_stop(server);
            return false;
        }
    }
    return true;
}

void service(void*) {
    if (!initSettings() || !initRadio()) {
        vTaskDelete(nullptr);
        return;
    }
    if (!accessPointReady() || !startHttp()) {
        esp_wifi_stop();
        vTaskDelete(nullptr);
        return;
    }
    ready.store(true);
    for (;;) {
        bool scan;
        {
            Lock l(access);
            const auto now=nowMs();
            nearby.expire(now);
            scan=nearby.pending();
            if (!scan) connection.poll(settings,board,now,disconnectIssue.load(),associated.load());
        }
        if (scan) {
            NetworkList results;
            const bool ok=collectNetworks(results,settings.ap);
            Lock l(access);
            nearby.finish(ok,results,nowMs());
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

void readKey(void*) {
    ConnectKey key;
    for (;;) {
        if (key.sample(gpio_get_level(plus)==0)) keyPressed.store(true);
        vTaskDelay(pdMS_TO_TICKS(12));
    }
}
} // namespace

int loadHue() {
    // Never erase existing data if storage is unavailable. A fish is still displayed.
    if (nvs_flash_init()!=ESP_OK || nvs_open("blue33866",NVS_READWRITE,&store)!=ESP_OK)
        return 0;
    uint16_t saved=0;
    if (nvs_get_u16(store,"hue",&saved)==ESP_OK && saved<360) settings.hue=saved;
    hue.store(settings.hue);
    return settings.hue;
}

int liveHue() { return hue.load(); }

void startPhone() {
    if (!store) return;
    gpio_config_t cfg{};
    cfg.pin_bit_mask=1ULL<<plus;
    cfg.mode=GPIO_MODE_INPUT;
    cfg.pull_up_en=GPIO_PULLUP_ENABLE;
    if (gpio_config(&cfg)!=ESP_OK) return;
    if (xTaskCreate(readKey,"connect-key",3072,nullptr,3,nullptr)!=pdPASS) return;
    xTaskCreatePinnedToCore(service,"phone",12288,nullptr,3,nullptr,0);
}

void connectionOverlay(uint16_t* frame,uint32_t ms) {
    static Overlay view;
    static char displayed[16]{},pin[9]{};
    if (!ready.load()) return;
    if (view.mode==Overlay::Hidden && !keyPressed.load()) return;
    {
        // Network reconnection or storage commits must not stall the fish.
        std::unique_lock<std::mutex> lock(access,std::try_to_lock);
        if (!lock.owns_lock()) return;
        const bool connected=settings.link==Link::Connected && settings.ip[0] && strcmp(settings.ip,lan::ap);
        const auto prev=view.mode;
        const bool pressed=keyPressed.exchange(false);
        const bool loaded=opened.exchange(false);
        view.tick(ms,pressed,loaded && !pressed,connected);
        if (view.mode==Overlay::Lan) {
            if (prev!=Overlay::Lan || strcmp(displayed,settings.ip)) {
                memcpy(displayed,settings.ip,sizeof(displayed));
                memcpy(pin,challenge.issue(secondsNow(),esp_random()),sizeof(pin));
            }
        } else if (prev==Overlay::Lan && (view.mode==Overlay::Hotspot || !connected)) {
            challenge.clear();
        }
    }
    if (view.mode==Overlay::Lan && pairing.prepareLan(displayed,pin)) pairing.paintLan(frame);
    else if (view.mode!=Overlay::Hidden) pairing.paint(frame);
}
} // namespace blue
