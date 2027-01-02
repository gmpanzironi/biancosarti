#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""How many pictures a second the chip draws, in fm1-emu: tests/film.py FM1-LIVE PACKAGE"""
import glob, json, os, subprocess, sys, tempfile
LIVE, PKG = sys.argv[1:3]
for name, keys in (('at rest', ''), ('PLAY', ',2640:mB0717F'), ('motorik, strings, 7 notes', ',2640:mB0153C,2650:mC002,2660:mB0717F,' + ','.join(f'{6000 + 20 * i}:m90{n:02X}64' for i, n in enumerate((38, 45, 50, 53, 57, 62, 65))))):
    d = tempfile.mkdtemp(); ms = 9000
    e = dict(os.environ, FM1_STRICT='1', FM1_BENCH_KEYS='2600:mC000' + keys, FM1_BENCH_FRAMES=d + ',5', FM1_BENCH_JSON=d + '/j')
    r = subprocess.run([LIVE, '--fwsc', PKG, '--bench', str(ms), '--mhz', '240'], env=e, capture_output=True, text=True)
    f = sorted(glob.glob(d + '/*.ppm'))[-400:]          # the last two seconds
    row = lambda b: b[-240 * 3 * 12:-240 * 3 * 6]       # near the foot of the screen: the near clouds, moving in every picture
    s = [row(open(x, 'rb').read()) for x in f]
    print(name, '- pictures a second:', sum(a != b for a, b in zip(s, s[1:])) / 2, '| late', json.load(open(d + '/j'))['starvedHalves'] if r.returncode == 0 else r.stderr[-300:], flush=True)
