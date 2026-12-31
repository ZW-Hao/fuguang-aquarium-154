// SPDX-License-Identifier: MIT
// Waveshare ESP32-S3-LCD-1.54-EN 33866. ST7789 factory SPI profile.
#include "board.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lcd_panel_ops.h"

namespace blue {
namespace {
constexpr auto backlight = GPIO_NUM_46;
constexpr int size = 240, rows = 16;
static_assert(size % rows == 0);
DMA_ATTR uint16_t stripe[size * rows];
StaticSemaphore_t signal;
SemaphoreHandle_t done;
esp_lcd_panel_handle_t lcd;
bool IRAM_ATTR complete(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* context) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(context), &wake);
    return wake == pdTRUE;
}

} // namespace

void panelStart() {
    // USB supplies VSYS directly. Keep unused outputs low.
    gpio_config_t outputs{};
    outputs.pin_bit_mask = (1ULL<<backlight) | (1ULL<<GPIO_NUM_2) | (1ULL<<GPIO_NUM_7);
    outputs.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&outputs));
    ESP_ERROR_CHECK(gpio_set_level(backlight,0));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_2,0));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_7,0));

    spi_bus_config_t bus{};
    bus.mosi_io_num = GPIO_NUM_39;
    bus.miso_io_num = GPIO_NUM_NC;
    bus.sclk_io_num = GPIO_NUM_38;
    bus.quadwp_io_num = bus.quadhd_io_num = GPIO_NUM_NC;
    bus.max_transfer_sz = sizeof(stripe);
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST,&bus,SPI_DMA_CH_AUTO));
    done = xSemaphoreCreateBinaryStatic(&signal);
    ESP_ERROR_CHECK(done ? ESP_OK : ESP_ERR_NO_MEM);
    esp_lcd_panel_io_spi_config_t io{};
    io.cs_gpio_num = GPIO_NUM_21;
    io.dc_gpio_num = GPIO_NUM_45;
    io.spi_mode = 3;
    io.pclk_hz = 40'000'000;
    io.trans_queue_depth = 2;
    io.lcd_cmd_bits = io.lcd_param_bits = 8;
    io.on_color_trans_done = complete;
    io.user_ctx = done;
    esp_lcd_panel_io_handle_t handle;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST,&io,&handle));
    esp_lcd_panel_dev_config_t panel{};
    panel.reset_gpio_num = GPIO_NUM_40;
    panel.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    panel.data_endian = LCD_RGB_DATA_ENDIAN_BIG;
    panel.bits_per_pixel = 16;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(handle,&panel,&lcd));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(lcd));
    ESP_ERROR_CHECK(esp_lcd_panel_init(lcd));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(lcd,true));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(lcd,0,0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(lcd,true));
}

void panelShow(const uint16_t* frame) {
    for (int y=0; y<size; y+=rows) {
        for (int i=0; i<size*rows; ++i)
            stripe[i] = __builtin_bswap16(frame[y*size+i]);
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(lcd,0,y,size,y+rows,stripe));
        ESP_ERROR_CHECK(xSemaphoreTake(done,pdMS_TO_TICKS(500)) ? ESP_OK : ESP_ERR_TIMEOUT);
    }
    static bool lit = false;
    if (!lit) {
        ESP_ERROR_CHECK(gpio_set_level(backlight,1));
        lit = true;
    }
}

} // namespace blue
