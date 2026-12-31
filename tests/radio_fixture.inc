// SPDX-License-Identifier: MIT
// Simulate IDF's list ownership API. The scan collector and callbacks are production code.
using esp_event_base_t=const char*;
enum {
    WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_PSK, WIFI_AUTH_WPA_WPA2_PSK,
    WIFI_AUTH_WPA3_PSK, WIFI_AUTH_WPA2_WPA3_PSK, WIFI_AUTH_ENTERPRISE
};
enum {
    WIFI_EVENT_STA_CONNECTED, WIFI_EVENT_STA_DISCONNECTED,
    WIFI_REASON_NO_AP_FOUND, WIFI_REASON_AUTH_FAIL, WIFI_REASON_HANDSHAKE_TIMEOUT,
    WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT, WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY,
    WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD, WIFI_REASON_BAD_CIPHER_OR_AKM,
    WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD, WIFI_REASON_BEACON_TIMEOUT,
    WIFI_REASON_ASSOC_TOOMANY, WIFI_REASON_ASSOC_LEAVE, WIFI_REASON_AUTH_LEAVE,
    WIFI_REASON_ROAMING
};
struct wifi_event_sta_disconnected_t {uint8_t reason;};
struct wifi_ap_record_t {char ssid[33];int rssi;int authmode;};
int stageError=0,nCleared=0,cursor=0;
wifi_ap_record_t simulated[]={
    {"家庭 2.4 GHz",-72,WIFI_AUTH_WPA2_PSK},{"",-10,WIFI_AUTH_OPEN},
    {"office",-35,WIFI_AUTH_ENTERPRISE},{"家庭 2.4 GHz",-42,WIFI_AUTH_WPA3_PSK},
    {"other",-55,WIFI_AUTH_WPA2_WPA3_PSK},{"FUGUANG-TEST",-13,WIFI_AUTH_WPA2_PSK},
    {"guest",-70,WIFI_AUTH_OPEN}
};
int esp_wifi_scan_start(const void* config,bool block) {
    assert(!config && block);
    cursor=0;
    return stageError==1?ESP_FAIL:ESP_OK;
}
int esp_wifi_scan_get_ap_num(uint16_t* n) {
    *n=sizeof(simulated)/sizeof(simulated[0]);
    return stageError==2?ESP_FAIL:ESP_OK;
}
int esp_wifi_scan_get_ap_record(wifi_ap_record_t* out) {
    *out=simulated[cursor++];
    return stageError==3 && cursor==3?ESP_FAIL:ESP_OK;
}
int esp_wifi_clear_ap_list(){++nCleared;return ESP_OK;}
#include "Radio.inc"
void testRadio() {
    for (stageError=0;stageError<=3;++stageError) {
        NetworkList results;
        assert(collectNetworks(results,"FUGUANG-TEST")==(stageError==0));
        assert(nCleared==stageError+1);
        if (stageError) continue;
        assert(results.count==4);
        auto& item=results.items;
        assert(!strcmp(item[0].name,"家庭 2.4 GHz") && item[0].rssi==-42 && item[0].supported);
        assert(!strcmp(item[1].name,"other") && item[1].supported);
        assert(!strcmp(item[2].name,"office") && item[2].secure && !item[2].supported);
        assert(!strcmp(item[3].name,"guest") && !item[3].secure && !item[3].supported);
    }
    wifi_event_sta_disconnected_t event{WIFI_REASON_HANDSHAKE_TIMEOUT};
    stationEvent(nullptr,nullptr,WIFI_EVENT_STA_DISCONNECTED,&event);
    assert(!associated.load() && disconnectIssue.load()==Issue::Auth);
    stationEvent(nullptr,nullptr,WIFI_EVENT_STA_CONNECTED,nullptr);
    assert(associated.load() && disconnectIssue.load()==Issue::None);
    event.reason=WIFI_REASON_ASSOC_LEAVE;
    stationEvent(nullptr,nullptr,WIFI_EVENT_STA_DISCONNECTED,&event);
    assert(!associated.load() && disconnectIssue.load()==Issue::None);
    assert(classifyReason(WIFI_REASON_NO_AP_FOUND)==Issue::Missing);
    assert(classifyReason(WIFI_REASON_AUTH_FAIL)==Issue::Auth);
    assert(classifyReason(WIFI_REASON_BEACON_TIMEOUT)==Issue::Weak);
    assert(classifyReason(WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD)==Issue::Security);
    assert(classifyReason(WIFI_REASON_ASSOC_TOOMANY)==Issue::Full);
    puts("PASS simulated IDF records, auth modes, cleanup on errors, event reasons and deliberate disconnect");
}
