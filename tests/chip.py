#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Runs a package in fm1-emu's strict mode (the FM-1's chip, each instruction at its measured cycles) and says whether
the sound keeps up: tests/chip.py FM1-LIVE PACKAGE. "late" counts the audio blocks the firmware did not finish in time"""
import json, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
LIVE, PKG = sys.argv[1:3]
NAMES = ['CP70', 'Juno-106', 'Rhodes', 'Wurlitzer', 'Pianet T', 'Hammond B-3', 'Minimoog', 'Prophet-5']
CHORD, FULL = [48, 55, 60, 64, 67], [36, 40, 43, 48, 52, 55, 60, 64, 67, 72, 76, 79]
CC = lambda c, v: 'B0%02X%02X' % (c, v)
ALL = [CC(81, 80), CC(17, 60), CC(18, 90), CC(85, 60), CC(86, 90), CC(88, 60), CC(89, 90), CC(91, 100)]   # every effect on
def run(name, voice, notes, first=(), mhz=240, ms=6000, chip='p25q80'):
    d = tempfile.mkdtemp(); keys, t = ['2600:mC0%02X' % voice], 2620
    for m in first: keys.append(f'{t}:m{m}'); t += 5
    t = 3000
    for n in notes: keys.append(f'{t}:m90{n:02X}64'); t += 12
    def go(keys):
        e = dict(os.environ, FM1_STRICT='1', FM1_BENCH_KEYS=','.join(keys), FM1_BENCH_WAV=d + '/a.raw', FM1_BENCH_JSON=d + '/j')
        r = subprocess.run([LIVE, '--fwsc', PKG, '--bench', str(ms), '--mhz', str(mhz), '--flash-chip', chip], env=e, capture_output=True, text=True)
        return r, json.load(open(d + '/j'))['starvedHalves'] if r.returncode == 0 else None
    r, late = go(keys)
    if late is None: return name, mhz, 'STOPPED: ' + (r.stderr or r.stdout)[-600:], None, None
    b = open(d + '/a.raw', 'rb').read(); a = struct.unpack('<%dh' % (len(b) // 2), b); tail = a[-2 * 44100 * 2:]
    rms = (sum(x * x for x in tail) / len(tail)) ** .5
    return name, mhz, late, rms, max(map(abs, tail))
jobs = [('silence', 0, []), ('silence, 200 MHz', 0, [], (), 200)]
for i, n in enumerate(NAMES): jobs += [(n + ', 5 notes', i, CHORD), (n + ', 12 notes, all effects', i, FULL, ALL)]
# all 24 voices held by the pedal, every effect on: more than two hands; and the flash part of units sold since autumn 2026
for i in (0, 1, 2, 3, 4): jobs += [(f'{NAMES[i]}, {k} notes, all effects', i, list(range(36, 36 + 2 * k, 2)), ALL + [CC(64, 127)]) for k in (16, 20, 24)]
for i in (1, 6, 7): jobs.append((NAMES[i] + ', arpeggio, all effects', i, FULL, ALL + [CC(102, 127), CC(103, 127), CC(104, 127), CC(105, 127)]))
# DREAMS playing by itself, everything in: a minute of each style, through a break, a drop and a change of record; then with every sound at its fullest
SET = lambda style: [CC(110, style), CC(106, 127), CC(108, 127), CC(112, 127), CC(113, 127)]
for n, st in (('wave', 64), ('Berlin', 127)):
    jobs.append((f'DREAMS {n}, power 60', 8, [], [CC(110, st), CC(113, 127)], 240, 60000))
    jobs.append((f'DREAMS {n}, all the way up', 8, [], SET(st), 240, 60000))
jobs.append(('the newer flash part, 5 notes', 0, CHORD, (), 240, 6000, 'uc25hq80'))
with ThreadPoolExecutor(os.cpu_count()) as p: out = list(p.map(lambda j: run(*j), jobs))
base = out[0][2]
for n, mhz, late, rms, pk in out:
    print(f'{n:38} late {late}  level {rms:.0f}  peak {pk}' if rms is not None else f'{n:38} {late}', flush=True)
