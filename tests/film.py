#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""How many pictures a second the chip draws, in fm1-emu: tests/film.py FM1-LIVE PACKAGE"""
import base64, glob, json, os, struct, subprocess, sys, tempfile, zlib
LIVE, PKG = sys.argv[1:3]
for name, keys in (('at rest', ''), ('PLAY', ',2640:mB0717F'), ('motorik, strings, 7 notes', ',2640:mB0153C,2650:mC002,2660:mB0717F,' + ','.join(f'{6000 + 20 * i}:m90{n:02X}64' for i, n in enumerate((38, 45, 50, 53, 57, 62, 65))))):
    d = tempfile.mkdtemp(); ms = 9000
    e = dict(os.environ, FM1_STRICT='1', FM1_BENCH_KEYS='2600:mC000' + keys, FM1_BENCH_FRAMES=d + ',5', FM1_BENCH_JSON=d + '/j')
    r = subprocess.run([LIVE, '--fwsc', PKG, '--bench', str(ms), '--mhz', '240'], env=e, capture_output=True, text=True)
    f = sorted(glob.glob(d + '/*.ppm'))[-400:]          # the last two seconds
    def row(b, y=228):                                  # a row of the screen in the emulator's panel (the near clouds: they
        w = int(b.split(None, 2)[1]); o = len(b) - 3 * w * int(b.split(None, 3)[2])      # move in every picture)
        o += 3 * ((42 + 2 * y) * w + 370)
        return b''.join(b[o + 6 * x:o + 6 * x + 3] for x in range(240))
    s = [row(open(x, 'rb').read()) for x in f]
    print(name, '- pictures a second:', sum(a != b for a, b in zip(s, s[1:])) / 2, '| late', json.load(open(d + '/j'))['starvedHalves'] if r.returncode == 0 else r.stderr[-300:], flush=True)
    raw = b''.join(b'\0' + row(open(f[-1], 'rb').read(), y) for y in range(240))
    part = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    png = b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', 240, 240, 8, 2, 0, 0, 0)) + part(b'IDAT', zlib.compress(raw, 9)) + part(b'IEND', b'')
    print('PNG', base64.b64encode(png).decode(), flush=True)
