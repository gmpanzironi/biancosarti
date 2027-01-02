#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Runs a package in fm1-emu's strict mode (the FM-1's chip, each instruction at its measured cycles) and says whether
the sound keeps up: tests/chip.py FM1-LIVE PACKAGE. "late" counts the audio blocks the firmware did not finish in time"""
import json, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
LIVE, PKG = sys.argv[1:3]
INST = ['Rhodes', 'organ', 'strings', 'voices', 'guitar', 'synth']
CC = lambda c, v: 'B0%02X%02X' % (c, v)
PLAY = CC(113, 127)
UP = [CC(22, 127), CC(23, 127), CC(24, 127), CC(25, 127), CC(27, 127)]      # more notes, open, far, wobbly, fast
def run(name, inst, notes, first=(), ms=8000, mhz=240, chip='p25q80', every=0):
    d = tempfile.mkdtemp(); keys, t = ['2600:mC0%02X' % inst], 2620
    for m in first: keys.append(f'{t}:m{m}'); t += 5
    t = 3000
    for r in range(1 if not every else (ms - 3000) // every):
        t = 3000 + r * every
        for n in notes: keys.append(f'{t}:m90{n:02X}64'); t += 12
        if every: keys += [f'{t + every // 2}:m80{n:02X}00' for n in notes]
    keys.sort(key=lambda k: int(k.split(':')[0]))
    e = dict(os.environ, FM1_STRICT='1', FM1_BENCH_KEYS=','.join(keys), FM1_BENCH_WAV=d + '/a.raw', FM1_BENCH_JSON=d + '/j')
    r = subprocess.run([LIVE, '--fwsc', PKG, '--bench', str(ms), '--mhz', str(mhz), '--flash-chip', chip], env=e, capture_output=True, text=True)
    if r.returncode: return name, 'STOPPED: ' + (r.stderr or r.stdout)[-600:], None, None, ''
    j = json.load(open(d + '/j'))
    b = open(d + '/a.raw', 'rb').read(); a = struct.unpack('<%dh' % (len(b) // 2), b); tail = a[-2 * 44100 * 2:]
    return name, j['starvedHalves'], (sum(x * x for x in tail) / len(tail)) ** .5, max(map(abs, tail)), json.dumps({k: v for k, v in j.items() if isinstance(v, (int, float))})
CHORD, FULL = [50, 57, 62, 65, 69], [38, 45, 50, 53, 57, 62, 65, 69, 72, 74, 77, 81]
jobs = [('silence', 0, []), ('PLAY, a minute', 0, [], [PLAY], 60000)]
for i, n in enumerate(INST): jobs += [(n + ', 5 notes', i, CHORD), (n + ', 12 notes over PLAY', i, FULL, [PLAY, CC(64, 127)], 14000)]
for b, n in ((60, 'motorik'), (120, 'kosmische')):
    for i in (0, 2, 3, 5): jobs.append((f'{n}, {INST[i]}, 12 notes, all up', i, FULL, [PLAY, CC(21, b), CC(64, 127)] + UP, 24000, 240, 'p25q80', 2500))
    jobs.append((n + ', as it comes', 0, [], [PLAY, CC(21, b)], 40000))
jobs.append(('the newer flash part, motorik', 2, CHORD, [PLAY, CC(21, 60)], 14000, 240, 'uc25hq80'))
with ThreadPoolExecutor(os.cpu_count()) as p: out = list(p.map(lambda j: run(*j), jobs))
for n, late, rms, pk, j in out: print(f'{n:44} late {late}  level {rms:.0f}  peak {pk}' if rms is not None else f'{n:44} {late}', flush=True)
print('the emulator says:', out[1][4])
