#!/usr/bin/env python3
import struct, sys
CONTENT_ID = 'IV0000-AMBR00001_00-AMBEREMBER000000'
TITLE = 'The Lost Ember'
TITLE_ID = 'AMBR00001'
ents = [  # مرتبة أبجدياً كما يتطلب تنسيق SFO
    ('APP_TYPE', 'i', 0, 4), ('APP_VER', 's', '01.00', 8), ('ATTRIBUTE', 'i', 0, 4), ('CATEGORY', 's', 'gd', 4),
    ('CONTENT_ID', 's', CONTENT_ID, 48), ('DOWNLOAD_DATA_SIZE', 'i', 0, 4), ('FORMAT', 's', 'obs', 4),
    ('PARENTAL_LEVEL', 'i', 1, 4), ('PUBTOOLINFO', 's', 'c_date=20240101,sdk_ver=05050000', 512), ('SYSTEM_VER', 'i', 0, 4),
    ('TITLE', 's', TITLE, 128), ('TITLE_ID', 's', TITLE_ID, 12), ('VERSION', 's', '01.00', 8)]
keys = b''; koffs = []
for k, *_ in ents: koffs.append(len(keys)); keys += k.encode() + b'\0'
while len(keys) % 4: keys += b'\0'
n = len(ents); kt = 20 + 16 * n; data = b''; idx = b''
dt = kt + len(keys)
for (k, t, v, mx), ko in zip(ents, koffs):
    if t == 'i': raw = struct.pack('<i', v); fmt = 0x0404; ln = 4
    else: b = v.encode() + b'\0'; raw = b.ljust(mx, b'\0'); fmt = 0x0204; ln = len(b)
    idx += struct.pack('<HHIII', ko, fmt, ln, mx, len(data)); data += raw
out = struct.pack('<4sIIII', b'\0PSF', 0x101, kt, dt, n) + idx + keys + data
open(sys.argv[1], 'wb').write(out)
# تحقق بالقراءة العكسية
d = open(sys.argv[1], 'rb').read(); m, ver, kt2, dt2, c = struct.unpack('<4sIIII', d[:20]); assert m == b'\0PSF' and c == n
for i in range(c):
    ko, fmt, ln, mx, do = struct.unpack('<HHIII', d[20 + 16 * i: 36 + 16 * i])
    key = d[kt2 + ko: d.index(b'\0', kt2 + ko)].decode(); val = d[dt2 + do: dt2 + do + ln]
    print(key, struct.unpack('<i', val)[0] if fmt == 0x0404 else val.rstrip(b'\0').decode())
