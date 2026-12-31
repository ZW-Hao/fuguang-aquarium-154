#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the native motion data and its matching C++ integrity table."""
import hashlib
from pathlib import Path
import struct
from zlib import crc32
import sys

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = {
    '33866': (128, '96af80742153f4b617cfa711283074653c4545229b1686bcf30d6f26ad1fbb33'),
}

def check(ok, message):
    if not ok:
        raise ValueError(message)

def validate(sku):
    limit, sha = MANIFEST[sku]
    raw = (ROOT/'assets'/f'{sku}.fgs').read_bytes()
    check(hashlib.sha256(raw).hexdigest()==sha, 'unexpected asset digest')
    magic, count, total, crc = struct.unpack_from('<4sIII',raw)
    end = 16 + 216*20
    idx = raw[16:end]
    check((magic,count,total,crc)==(b'FGS2',216,len(raw),crc32(idx)), 'header')
    frames = list(struct.iter_unpack('<IIHHhhI',idx))
    check(frames[0][0] == (end+511)&~511 and not any(raw[end:frames[0][0]]),'index size')
    peak = 0
    digests = [hashlib.sha256(idx).digest()]
    for i,(start,crc,w,h,x,y,reserved) in enumerate(frames):
        stop = frames[i+1][0] if i+1<count else total
        check(5<=w<=limit and 5<=h<=limit and 0<=x<64*w and 0<=y<64*h and reserved==0,'geometry')
        block = raw[start:stop]
        check(stop%512==0 and 0<stop-start<=((4*w*h+511)&~511) and crc32(block)==crc,'block')
        peak = max(peak, ((3*w*h+511)&~511) + len(block))
        pos = 0
        for row in range(h):
            left = w
            while left:
                tag = block[pos]
                pos += 1
                kind,n = tag>>6,(tag&63)+1
                check(kind<3 and n<=left,'invalid run')
                left -= n
                if kind:
                    pos += 2*n
                if kind==2:
                    check(all(0<a<255 for a in block[pos:pos+n]),'opacity')
                    pos += n
        check(0<=len(block)-pos<512 and not any(block[pos:]),'padding')
        digests.append(hashlib.sha256(block).digest())
    check(peak <= 40*1024,'pose workspace')
    print(f'PASS {sku}: peak pose scratch {peak} bytes')
    data = ['// Generated with tools/check_assets.py',f'constexpr uint32_t streamLength = {total}u;',
            'constexpr uint8_t streamDigest[Blue::count+1][32] = {']
    data += ['    {'+','.join(f'0x{b:02x}' for b in digest)+'},' for digest in digests]
    content = '\n'.join(data+['};','']).encode('ascii')
    path = ROOT/'src'/f'Hashes{sku}.inc'
    if sys.argv[1:]==['--generate']:
        path.write_bytes(content)
    check(path.read_bytes()==content,'C++ table')
    print(f'PASS {sku}: 216 native poses (2 x 32+28+48), {total} bytes, SHA256 {sha}')

if __name__=='__main__':
    if sys.argv[1:] not in ([],['--generate']):
        sys.exit('Usage: check_assets.py [--generate]')
    for sku in MANIFEST:
        validate(sku)
