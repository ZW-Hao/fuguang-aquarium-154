#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate the real flash_args, binary partition layout and four payloads locally."""
import hashlib
from pathlib import Path
import struct
import sys
from check_assets import ROOT, MANIFEST, validate

def check(ok, reason):
    if not ok:
        raise ValueError(reason)

def verify(sku,build):
    check(sku in MANIFEST,"unsupported display")
    image=(build/f'blue-{sku}-0x0.bin').read_bytes()
    args=(build/'flash_args').read_text().splitlines()
    check(args[0].split()==['--flash-mode','dio','--flash-freq','80m','--flash-size','16MB'], 'header config')
    payloads=[(int(row.split()[0],0),row.split()[1]) for row in args[1:] if row.strip()]
    check(payloads==[(0,'bootloader/bootloader.bin'),(0x8000,'partition_table/partition-table.bin'),
                     (0x10000,f'blue_{sku}.bin'),(0x110000,'blue.fgs')],'flash offsets')
    regions=[(1,2,0x9000,0x6000,'nvs',0),(1,1,0xf000,0x1000,'phy_init',0),
             (0,0,0x10000,0x100000,'factory',0),(1,0x40,0x110000,0x800000,'poses',2)]
    end=0x9000
    table=image[0x8000:0x8c00]
    for i,expected in enumerate(regions):
        magic,kind,sub,start,size,label,flags=struct.unpack_from('<HBBII16sI',table,32*i)
        actual=(kind,sub,start,size,label.rstrip(b'\0').decode(),flags)
        check(magic==0x50aa and actual==expected and start==end and start+size<=0x1000000,'partition '+str(actual))
        end=start+size
        print(f'  {actual[4]:10} {start:#08x} {size:8d} bytes flags={flags}')
    ptr=32*len(regions)
    check(table[ptr:ptr+2]==b'\xeb\xeb' and hashlib.md5(table[:ptr]).digest()==table[ptr+16:ptr+32],'partition checksum')
    check(all(x==255 for x in table[ptr+32:]),'extra partition')
    end=0
    for (start,rel),capacity in zip(payloads,[0x8000,0x1000,0x100000,0x800000]):
        data=(build/rel).read_bytes()
        check(0<len(data)<=capacity and start>=end and image[start:start+len(data)]==data,rel)
        check(all(i==255 for i in image[end:start]),'nonblank gap before '+rel)
        if start in (0,0x10000):
            check(data[0]==0xe9 and int.from_bytes(data[12:14],'little')==9,'chip')
            check(data[23]==1 and hashlib.sha256(data[:-32]).digest()==data[-32:],'image digest')
            if start==0: check(data[2:4]==bytes([2,0x4f]),'bootloader DIO / 16MB / 80MHz')
        print(f'PASS {rel} at {start:#08x}: {len(data)} bytes, {capacity-len(data)} spare')
        end=start+len(data)
    check(end==len(image) and end<=0x1000000,'total')
    validate(sku)
    check(image[0x110000:]==(ROOT/'assets'/f'{sku}.fgs').read_bytes(),'display data')
    check(image[0x10050:0x10070].rstrip(b'\0')==f'blue_{sku}'.encode('ascii'),'display SKU')
    check(image[0x10030:0x10050].rstrip(b'\0')==b'3.1.2','app version')
    check((build/'sdkconfig').is_file(), 'missing configuration')
    config = (build/'sdkconfig').read_text().splitlines()
    for k in ('CONFIG_ESP_CONSOLE_NONE=y','CONFIG_LOG_DEFAULT_LEVEL=0','CONFIG_BOOTLOADER_LOG_LEVEL=0',
              'CONFIG_APP_REPRODUCIBLE_BUILD=y','CONFIG_SPIRAM_MODE_OCT=y','CONFIG_SPIRAM_SPEED_80M=y','CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y'):
        check(k in config,k)
    app=(build/'blue_33866.bin').read_bytes()
    check(b'fuguang1\0' in app and b'apKey\0' not in app,'fixed hotspot key (no legacy override)')
    for name in ('index.html','lan.html','coal.png'):
        check(app.count((ROOT/'main'/name).read_bytes())==1, 'embedded '+name)
    check('CONFIG_ESP_WIFI_SOFTAP_SUPPORT=y' in config,'SoftAP support')
    check(b'/api/scan\0' in app and b"request('scan'" in (ROOT/'main/index.html').read_bytes(),'nearby network service')
    print('PASS embedded control and pairing pages, fish art and soft AP')
    print(f'PASS merged: {len(image)} bytes, {len(image)/16777216:.2%} of 16MiB, factory NVS blank')
    print(f'SHA256 {hashlib.sha256(image).hexdigest()}')

if __name__=='__main__':
    if len(sys.argv)!=3: sys.exit('Usage: verify.py SKU BUILD_DIR')
    verify(sys.argv[1],Path(sys.argv[2]))
