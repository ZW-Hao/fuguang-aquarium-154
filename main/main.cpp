// SPDX-License-Identifier: MIT
#include "Blue.hpp"
#include "board.hpp"
#include "portal.hpp"
#include "Tint.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_timer.h"
#include <new>

namespace {
constexpr char tag[] = "blue";
uint32_t millis() { return uint32_t(esp_timer_get_time()/1000); }
bool readBank(const void* context, uint32_t offset, void* dst, size_t size) {
    return esp_partition_read(static_cast<const esp_partition_t*>(context), offset, dst, size)==ESP_OK;
}
}

extern "C" void app_main() {
    using blue::Blue;
    const auto* poses = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        static_cast<esp_partition_subtype_t>(0x40),"poses");
    ESP_ERROR_CHECK(poses && poses->readonly && poses->address == 0x110000 &&
                    poses->size >= BLUE_BYTES ? ESP_OK : ESP_ERR_INVALID_SIZE);
    constexpr uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    void* arena = heap_caps_aligned_alloc(alignof(Blue),sizeof(Blue),caps);
    auto* frame = static_cast<uint16_t*>(heap_caps_malloc(Blue::side*Blue::side*2,caps));
    ESP_ERROR_CHECK(arena && frame ? ESP_OK : ESP_ERR_NO_MEM);
    auto& fish = *new (arena) Blue{};
    blue::panelStart();
    blue::loadHue();
    blue::Tint tint;
    bool first=true;
    const auto start = millis();
    if (!fish.open(readBank,poses,BLUE_BYTES,start,esp_random())) {
        ESP_LOGE(tag,"Open failed: %s",fish.error());
        ESP_ERROR_CHECK(ESP_ERR_INVALID_CRC);
    }
    TickType_t tick = xTaskGetTickCount();
    uint32_t now = start;
    for (;;) {
        if (!fish.draw(frame,now)) {
            ESP_LOGE(tag,"Draw failed: %s",fish.error());
            ESP_ERROR_CHECK(ESP_ERR_INVALID_CRC);
        }
        tint.apply(frame,blue::liveHue());
        if (!first) blue::connectionOverlay(frame,now);
        blue::panelShow(frame);
        if (first) { first=false; blue::startPhone(); }
        if (xTaskDelayUntil(&tick,pdMS_TO_TICKS(50))==pdFALSE) {
            vTaskDelay(1);
            tick = xTaskGetTickCount();
        }
        now = millis();
    }
}
