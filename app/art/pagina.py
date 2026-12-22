#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The web page's pictures, all from the start-up picture's own art: the flower, large, and the headings -> web/"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as nd
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = HERE + '/../../web/'
B = np.array([[0]])
for _ in range(3): B = np.block([[4*B, 4*B+2], [4*B+3, 4*B+1]])
def dith(a): h, w = a.shape; return a > (np.tile(B, (h // 8 + 1, w // 8 + 1))[:h, :w] + .5) / 64
L = open(HERE + '/bianco.txt', encoding='utf8').read().replace('\ufeff', '').split('\n'); R = ' .:-=+*#%@'
fl = L[10:]; w = max(map(len, fl)); a = np.array([[R.find(c) / 9 if c in R else .7 for c in l.ljust(w)] for l in fl], 'f4'); a = np.repeat(a, 2, 0)
ys, xs = np.where(a > .1); a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]; a = np.pad(a, 6)
k = 1.5; im = Image.fromarray((a * 255).astype('u1')); im = im.resize((int(im.width * k), int(im.height * k)), Image.LANCZOS); g = np.asarray(im) / 255.
m = nd.binary_fill_holes(nd.binary_closing(nd.gaussian_filter(g, 1.2) > .07, iterations=5)); m = nd.binary_opening(m, iterations=1); m |= g > .2
s0 = nd.gaussian_filter(g, 1.6) > .035; s0[:380] = 0; m |= nd.binary_closing(s0, iterations=9)   # the stem is faint
n = nd.label(m)[0]; m = np.isin(n, 1 + np.flatnonzero(np.bincount(n.ravel())[1:] > 1500))
on = dith(np.clip(g * 1.25 - .04, 0, 1)) & m; o = np.zeros(g.shape + (4,), 'u1'); o[nd.binary_dilation(m)] = (22, 4, 6, 255); o[on] = (255, 250, 238, 255)
Image.fromarray(o).save(OUT + 'fiore-grande.png'); print('flower', o.shape)
def word(t, name, w):                           # Cinzel (SIL OFL, art/fonts), one bit a pixel, w pixels wide or 25 tall
    F = lambda s: ImageFont.truetype(HERE + '/fonts/Cinzel-ExtraBold.ttf', s)
    b = F(200).getbbox(t); s = 200 * w / (b[2] - b[0]) if w else 200 * 25 / (b[3] - b[1]); f = F(s); b = f.getbbox(t)
    m = Image.new('L', (b[2] - b[0] + 4, b[3] - b[1] + 4)); ImageDraw.Draw(m).text((2 - b[0], 2 - b[1]), t, font=f, fill=255)
    a = np.asarray(m) > 95; o = np.zeros(a.shape + (4,), 'u1'); o[a] = (255, 250, 238, 255); Image.fromarray(o).save(OUT + name); print(name, m.size)
word('BIANCOSARTI', 'titolo.png', 387); word('Eight instruments', 't-strumenti.png', 0); word('The controls', 't-comandi.png', 0); word('Behind the curtain', 't-quinte.png', 0); word('Install it on your FM-1', 't-installa.png', 0)
