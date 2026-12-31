// SPDX-License-Identifier: MIT
// Keep the IDF event task independent of the settings mutex and HTTP server.
std::atomic<Issue> disconnectIssue{Issue::None};
std::atomic<bool> associated{false};
Issue classifyReason(uint8_t reason) {
    switch (reason) {
        case WIFI_REASON_NO_AP_FOUND: return Issue::Missing;
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: return Issue::Auth;
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_BAD_CIPHER_OR_AKM: return Issue::Security;
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        case WIFI_REASON_BEACON_TIMEOUT: return Issue::Weak;
        case WIFI_REASON_ASSOC_TOOMANY: return Issue::Full;
        // Intentional handoff, local disconnect or roam. These are not failures.
        case WIFI_REASON_ASSOC_LEAVE:
        case WIFI_REASON_AUTH_LEAVE:
        case WIFI_REASON_ROAMING: return Issue::None;
        default: return Issue::Other;
    }
}
void stationEvent(void*,esp_event_base_t,int32_t id,void* data) {
    if (id==WIFI_EVENT_STA_CONNECTED) {
        disconnectIssue.store(Issue::None);
        associated.store(true);
    } else if (id==WIFI_EVENT_STA_DISCONNECTED && data) {
        associated.store(false);
        const auto why=classifyReason(static_cast<wifi_event_sta_disconnected_t*>(data)->reason);
        if (why!=Issue::None) disconnectIssue.store(why);
    }
}

// Only the resident network task calls the blocking IDF scan. No mutex is held.
// The browser polls an in-memory status while the display keeps animating.
bool collectNetworks(NetworkList& out,const char* own) {
    if (esp_wifi_scan_start(nullptr,true)!=ESP_OK) {
        esp_wifi_clear_ap_list();
        return false;
    }
    uint16_t count=0;
    bool ok=esp_wifi_scan_get_ap_num(&count)==ESP_OK;
    for (int i=0;ok && i<count;++i) {
        wifi_ap_record_t ap{};
        if (esp_wifi_scan_get_ap_record(&ap)!=ESP_OK) {ok=false;break;}
        char name[33]{};
        memcpy(name,ap.ssid,32);
        const bool supported=ap.authmode==WIFI_AUTH_WPA2_PSK ||
            ap.authmode==WIFI_AUTH_WPA_WPA2_PSK || ap.authmode==WIFI_AUTH_WPA3_PSK ||
            ap.authmode==WIFI_AUTH_WPA2_WPA3_PSK;
        out.add(name,ap.rssi,ap.authmode!=WIFI_AUTH_OPEN,supported,own);
    }
    esp_wifi_clear_ap_list();
    return ok;
}
