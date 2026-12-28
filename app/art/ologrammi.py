#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The page's instruments: holo.h's models drawn alone, no name and no values -> web/schermo0-8.png. FM1_BASE: fm1-base's folder"""
import os, re, subprocess, tempfile, numpy as np
from PIL import Image
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); d = tempfile.mkdtemp(); s = open(P + '/holo.h').read()
for a, b in (('#define HH 147', '#define HH 196'), ('(rnd >> 24) < 7u || born < 0.9f', '0'), ('hv.py = MY[v]', 'hv.py = MY[v] + 22'), ('hv.scale = SZ[v]', 'hv.scale = SZ[v] * .9f'), ('% 4 == 0 ? 9 : 0', '% 4 == 0 ? 0 : 0'), ('? 14 : 0, dim', '? 0 : 0, dim')):
    assert a in s, a; s = s.replace(a, b)
open(d + '/holo2.h', 'w').write(s); fm = subprocess.run(['find', os.environ.get('FM1_BASE', P + '/../base'), '-name', 'fastmath.h'], capture_output=True, text=True).stdout.split()[0]
subprocess.run(['gcc', '-O2', '-w', '-I' + P, '-I' + d, '-I' + os.path.dirname(fm), P + '/art/holo_png.c', '-o', d + '/h', '-lm'], check=True)
for i, t in enumerate((12.6, 12.6, 12.4, 12.6, 12.6, 12.6, .9, 12.6, 12.6)):     # each at its best angle: seconds of its slow turn
    a = np.frombuffer(subprocess.run([d + '/h', str(i), str(t)], capture_output=True).stdout, '<u2').reshape(196, 240); o = np.zeros((196, 240, 4), 'u1'); o[a > 0] = (255, 250, 238, 255)
    ys, xs = np.where(a); print(i, xs.min(), xs.max(), ys.min(), ys.max()); Image.fromarray(o).save(P + f'/../web/schermo{i}.png')
