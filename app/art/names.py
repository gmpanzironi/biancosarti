#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The instruments' names and the start-up picture: the flower and
its name (art/bianco.txt) -> names.h, 2 bits a pixel. Needs numpy and Pillow"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFont
HERE = os.path.dirname(os.path.abspath(__file__)); W, H = 240, 40
N = ['YAMAHA CP70', 'JUNO-106', 'RHODES MK I', 'WURLITZER', 'PIANET T', 'HAMMOND B-3', 'MINIMOOG', 'PROPHET-5', 'DECA-DANSE']
def font(s): return ImageFont.truetype(HERE + '/fonts/Cinzel-ExtraBold.ttf', s)   # SIL OFL
def letters(t, s):                              # white on black, its hairlines strengthened
    f = font(s * 4); b = f.getbbox(t, stroke_width=1); m = Image.new('L', ((b[2] - b[0] + 7) // 4 * 4, (b[3] - b[1] + 3) // 4 * 4)); ImageDraw.Draw(m).text((-b[0], -b[1]), t, font=f, fill=255, stroke_width=1, stroke_fill=255)
    return m.resize((m.width // 4, m.height // 4), Image.BOX).point(lambda v: min(255, int(v * 1.25)))
def pack(a): q = np.clip(np.round(a / 85.), 0, 3).astype('u1'); return (q[:, 0::4] << 6 | q[:, 1::4] << 4 | q[:, 2::4] << 2 | q[:, 3::4]).ravel()
rows, sheet = [], Image.new('L', (W * 2, H * 5 + 240))
S = next(s / 4 for s in range(160, 40, -1) if max(letters(t, s / 4).width for t in N) <= 226)   # one size for all: the longest name's
for i, t in enumerate(N):
    im = Image.new('L', (W, H)); m = letters(t, S); im.paste(m, (8, 7 + max(0, 26 - m.height) // 2)); sheet.paste(im, (i % 2 * W, i // 2 * H)); rows.append(pack(np.asarray(im).astype(float)))
L = open(HERE + '/bianco.txt', encoding='utf8').read().split('\n'); R = ' .:-=+*#%@'
lt = letters('BIANCOSARTI', next(s / 4 for s in range(200, 40, -1) if letters('BIANCOSARTI', s / 4).width <= 226))
fl = L[10:]; w = max(map(len, fl)); a = np.array([[R.find(c) / 9 if c in R else .7 for c in l.ljust(w)] for l in fl]); a = np.repeat(a, 2, 0)
ys, xs = np.where(a[:270] > .12); a = a[0:330, max(0, xs.min() - 2):]; im = Image.fromarray((np.clip(a * 1.15, 0, 1) * 255).astype('u1')); k = 192 / im.height; im = im.resize((int(im.width * k), 192), Image.LANCZOS)
sp = Image.new('L', (240, 240)); sp.paste(im, ((240 - im.width) // 2, 4)); sp.paste(lt, ((240 - lt.width) // 2, 203)); sheet.paste(sp, (0, H * 5))
g = np.asarray(sp).astype(float); B = np.array([[0]])
for _ in range(2): B = np.block([[4*B, 4*B+2], [4*B+3, 4*B+1]])
th = (np.tile(B, (60, 60)) + .5) / 16; q = g / 85.; lo = np.floor(q); q = np.where(np.arange(240)[:, None] < 200, lo + (q - lo > th), np.round(q)).clip(0, 3) * 85
c = lambda b: '{' + ','.join(map(str, b)) + '}'
open(HERE + '/../names.h', 'w').write('/* made by art/names.py: 2 bits a pixel, the left one high */\n#pragma once\nstatic const uint8_t NAMEPIC[%d][40 * 60] = {\n' % len(N) + ',\n'.join(map(c, rows)) + '};\nstatic const uint8_t FLOWER[240 * 60] = ' + c(pack(q)) + ';\n')
