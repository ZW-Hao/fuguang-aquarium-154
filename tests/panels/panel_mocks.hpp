// SPDX-License-Identifier: MIT
#pragma once
// Shared by the host-only panel and cold-start tests. One translation unit per test.
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

constexpr int width = 240, lines = 16, stripes = width / lines;

enum { ESP_OK, ESP_ERR_NO_MEM, ESP_ERR_TIMEOUT, startupError, writeError };
enum { pdFALSE, pdTRUE, GPIO_MODE_OUTPUT, SPI2_HOST, SPI_DMA_CH_AUTO };
enum { GPIO_NUM_NC=-1, GPIO_NUM_2=2, GPIO_NUM_7=7, GPIO_NUM_21=21, GPIO_NUM_38=38,
       GPIO_NUM_39, GPIO_NUM_40, GPIO_NUM_45=45, GPIO_NUM_46 };
#define ESP_ERROR_CHECK(expr) do { int rc = (expr); if (rc != ESP_OK) throw rc; } while (false)
#define IRAM_ATTR
#define DMA_ATTR
#define pdMS_TO_TICKS(x) (x)
using BaseType_t = int;
using StaticSemaphore_t = bool;
using SemaphoreHandle_t = bool*;
using esp_lcd_panel_io_handle_t = void*;
using esp_lcd_panel_io_event_data_t = void;
struct gpio_config_t { int mode; uint64_t pin_bit_mask; };
struct spi_bus_config_t {
    int mosi_io_num, miso_io_num, quadwp_io_num, quadhd_io_num, sclk_io_num, max_transfer_sz;
};
struct esp_lcd_panel_io_spi_config_t {
    int cs_gpio_num, dc_gpio_num, spi_mode, pclk_hz, trans_queue_depth, lcd_cmd_bits, lcd_param_bits;
    struct { bool quad_mode; } flags;
    bool (*on_color_trans_done)(void*,void*,void*);
    void* user_ctx;
};

esp_lcd_panel_io_spi_config_t port;
std::array<uint16_t,width*width> frame;
const uint8_t* pending = nullptr;
int fault = startupError, completed = 0, lit = 0;
std::vector<int> events;

int spi_bus_initialize(int host, const spi_bus_config_t* b, int dma) {
    assert(host==SPI2_HOST && dma==SPI_DMA_CH_AUTO && b->sclk_io_num==38);
    assert(b->max_transfer_sz>=width*lines*2);
    assert(b->mosi_io_num==39 && b->miso_io_num==GPIO_NUM_NC);
    assert(b->quadwp_io_num==GPIO_NUM_NC && b->quadhd_io_num==GPIO_NUM_NC);
    return ESP_OK;
}
int esp_lcd_new_panel_io_spi(int host, const esp_lcd_panel_io_spi_config_t* c, void** out) {
    assert(host==SPI2_HOST && c->cs_gpio_num==21 && c->dc_gpio_num==45);
    assert(c->spi_mode==3 && c->pclk_hz==40000000 && c->trans_queue_depth==2);
    assert(c->lcd_cmd_bits==8 && c->lcd_param_bits==8 && !c->flags.quad_mode);
    port=*c; *out=&port;
    return ESP_OK;
}
void illuminate() {
    assert(!pending && completed==stripes && !lit);
    ++lit;
}
int submit(const void* p, int y, size_t bytes) {
    assert(!pending && p && y==completed%stripes*lines && bytes==width*lines*2);
    if (fault==writeError) return writeError;
    pending=static_cast<const uint8_t*>(p);
    return ESP_OK;
}
SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t* s) { return s; }
void xSemaphoreGiveFromISR(bool* s, int* wake) {
    assert(!*s); *s=true; *wake=pdTRUE;
}
int xSemaphoreTake(bool* s, int timeout) {
    assert(timeout==500 && pending && !*s);
    if (fault==ESP_ERR_TIMEOUT) return pdFALSE;
    // Consume the buffer only when the driver waits, detecting premature reuse.
    for (int i=0;i<width*lines;++i) {
        const uint16_t pixel=frame[completed%stripes*width*lines+i];
        assert(pending[2*i]==pixel>>8 && pending[2*i+1]==(pixel&255));
    }
    assert(port.on_color_trans_done(&port,nullptr,port.user_ctx) && *s);
    *s=false; pending=nullptr; ++completed;
    return pdTRUE;
}

enum { LCD_RGB_ELEMENT_ORDER_RGB=1, LCD_RGB_DATA_ENDIAN_BIG };
using esp_lcd_panel_handle_t = void*;
struct esp_lcd_panel_dev_config_t { int reset_gpio_num, rgb_ele_order, data_endian, bits_per_pixel; };
int gpio_config(const gpio_config_t* c) {
    assert(c->mode==GPIO_MODE_OUTPUT && c->pin_bit_mask==((1ULL<<46)|(1ULL<<2)|(1ULL<<7)));
    return fault;
}
int gpio_set_level(int pin,int value) {
    if (pin==46 && value==1) illuminate();
    else { assert(!value); events.push_back(pin); }
    return ESP_OK;
}
int esp_lcd_new_panel_st7789(void* io, const esp_lcd_panel_dev_config_t* c, void** out) {
    assert(io==&port && c->reset_gpio_num==40 && c->bits_per_pixel==16);
    assert(c->rgb_ele_order==LCD_RGB_ELEMENT_ORDER_RGB && c->data_endian==LCD_RGB_DATA_ENDIAN_BIG);
    *out=io; return ESP_OK;
}
int esp_lcd_panel_reset(void*) { events.push_back(100); return ESP_OK; }
int esp_lcd_panel_init(void*) { events.push_back(101); return ESP_OK; }
int esp_lcd_panel_invert_color(void*,bool inv) { assert(inv); events.push_back(102); return ESP_OK; }
int esp_lcd_panel_set_gap(void*,int x,int y) { assert(!x && !y); events.push_back(103); return ESP_OK; }
int esp_lcd_panel_disp_on_off(void*,bool on) { assert(on); events.push_back(104); return ESP_OK; }
int esp_lcd_panel_draw_bitmap(void* lcd,int x,int y,int endX,int endY,const uint16_t* p) {
    assert(lcd==&port && x==0 && endX==width && endY==y+lines);
    return submit(p,y,2*endX*(endY-y));
}
#include "../../main/lcd33866.cpp"
