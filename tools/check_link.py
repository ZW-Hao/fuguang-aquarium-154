#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Audit the linked ESP application. Absolute addresses from the ROM are not program code."""
import pathlib
import subprocess
import sys

def audit(sku, build):
    if sku != '33866':
        raise ValueError('unsupported target')
    elf = build / f'blue_{sku}.elf'
    nm = subprocess.check_output(['xtensa-esp32s3-elf-nm','--defined-only','-C',str(elf)],text=True)
    defs = [fields[2] for line in nm.splitlines()
            if len(fields := line.split(None,2))==3 and fields[1] in ('T','t','W','w')]
    required = ('app_main','blue::panelStart(','blue::panelShow(','blue::Blue::open(',
                'blue::Blue::draw(','blue::Blue::roam(','blue::Blue::render(','esp_partition_read',
                'esp_wifi_start','esp_wifi_scan_start','esp_wifi_scan_get_ap_record','httpd_start','nvs_open','blue::startPhone(')
    absent = [name for name in required if not any(sym.startswith(name) for sym in defs)]
    if absent:
        raise ValueError('missing display path ' + str(absent))
    drivers = ('esp_lcd_new_panel_st7789','i2c_new_master_bus')
    if [d in defs for d in drivers] != [True,False]:
        raise ValueError('wrong display/power driver')
    excluded = ('esp_bt_', 'esp_bluedroid_', 'esp_http_client_',
                'esp_websocket_', 'esp_vfs_fat_', 'fatfs_',
                'sdmmc_', 'sdspi_', 'esp_lcd_touch_', 'touch_sensor_', 'i2s_new_channel',
                'usb_serial_jtag_driver_install', 'gpio_install_isr_service', 'esp_mqtt_', 'lv_init')
    unexpected = [f for f in defs if f.startswith(excluded)]
    if unexpected:
        raise ValueError('unexpected subsystem: ' + str(unexpected))
    print('PASS', sku, 'ELF app_main -> open/draw/roam/render + panelStart/panelShow present')
    print('PASS target driver only, local phone controls, no linked voice, SD or desktop entry points')

if __name__ == '__main__':
    if len(sys.argv)!=3:
        sys.exit('Usage: check_link.py SKU BUILD_DIR')
    audit(sys.argv[1],pathlib.Path(sys.argv[2]))
