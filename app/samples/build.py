#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Real recordings -> pcm.h: a few notes and strengths of each instrument, the start as recorded, then a loop that the
player lets down along the recording's own decay (level and brightness). usage: build.py DIR (the sample sets, CREDITS.md)"""
import numpy as np, subprocess, ctypes, sys, glob, re, os
from scipy.signal import resample_poly, butter, sosfiltfilt
D = sys.argv[1]; HERE = os.path.dirname(os.path.abspath(__file__)); SR = 44100
T = np.array([.1, .3, .7, 1.5, 3., 6.])
lib = ctypes.CDLL('/tmp/enc.so'); FP = ctypes.POINTER(ctypes.c_float); P = lambda a: a.ctypes.data_as(FP)
def load(f):
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', f, '-ac', '1', '-ar', str(SR), '-f', 'f32le', '-'], capture_output=True).stdout
    x = np.frombuffer(r, 'f4').astype(float); x = sosfiltfilt(butter(2, 20, 'hp', fs=SR, output='sos'), x)
    on = np.argmax(abs(x) > abs(x).max() * .02); return x[max(0, on - 60):]
def f0of(x, note, wide=1.2):
    f = 440 * 2 ** ((note - 69) / 12); s = x[int(.08*SR):int(.08*SR) + 65536]; s = s * np.hanning(len(s)); S = abs(np.fft.rfft(s, 1 << 20)); fr = np.arange(len(S)) * SR / (1 << 20)
    m = (fr > f * 2 ** (-wide/12)) & (fr < f * 2 ** (wide/12)); return fr[np.argmax(S * m)]
def envdb(x):
    w = int(.03 * SR); e = np.sqrt(np.convolve(x**2, np.hanning(w) / np.hanning(w).sum(), 'same')); return 20 * np.log10(e + 1e-7)
def lvl(e, t): i = int(t * SR); return e[max(0, i-400):i+400].mean() if i + 400 < len(e) else None
SETS = {}
def rhodes(n, l):
    for k in (l, l-1, l+1, l-2, l+2):
        g = glob.glob(f'{D}/jr/jRhodes3d-mono/A_{n:03d}__*_{k}.flac')
        if g: return g[0]
SETS['rhodes'] = dict(sr=22050, kb=126, regs=[(n, i, rhodes(n, l)) for n in (35, 45, 50, 55, 62, 71, 81) for i, l in enumerate((5, 3, 1))])
def cp(n, l):
    c = []
    for f in glob.glob(f'{D}/ep/CP80/Samples/*-{l}.flac'): k = int(os.path.basename(f)[:3]); c.append((abs(k - n), k, f))
    return min(c)
SETS['cp'] = dict(sr=29400, kb=130, regs=[(cp(n, l)[1], i, cp(n, l)[2]) for n in (34, 42, 50, 57, 65, 72, 80, 91) for i, l in enumerate(('PP', 'MP', 'FF'))])
NN = dict(c=0, db=1, d=2, eb=3, e=4, f=5, gb=6, g=7, ab=8, a=9, bb=10, b=11)
def wr(n, l):
    c = []
    for f in glob.glob(f'{D}/ep/Wurlitzer EP200/Samples/*.flac'):
        m = re.match(r'([a-g]b?)(\d)(pp|mp|ff|f)\.flac', os.path.basename(f)); k = NN[m[1]] + 12 * int(m[2]) + 12
        c.append((abs(k - n) + (0 if m[3] == l else 1.5 if {m[3], l} == {'f', 'ff'} else 9), k, f))
    return min(c)
SETS['wurli'] = dict(sr=22050, kb=84, regs=[(wr(n, l)[1], i, wr(n, l)[2]) for n in (36, 47, 56, 64, 73, 85) for i, l in enumerate(('pp', 'mp', 'ff'))])
def pia(n, l):
    c = [(abs(int(os.path.basename(f)[:2]) - n), int(os.path.basename(f)[:2]), f) for f in glob.glob(f'{D}/ep/Pianet T/Samples/*_{l}.flac')]
    return min(c)
SETS['pianet'] = dict(sr=22050, kb=60, regs=[(pia(n, l)[1], i, pia(n, l)[2]) for n in (33, 41, 49, 57, 65, 73, 81, 88) for i, l in enumerate(('P', 'FF'))])
# the Juno's bass: one note, nearly to its end ('tail': where its last slope is measured, before the recording lets go)
# (three times, at a half and a quarter of the rate: for the keys that run through it so fast that the rest is past hearing)
for q, name in enumerate(('juno', 'juno2', 'juno4')):
    SETS[name] = dict(sr=29400 >> q, kb=200, tail=2.2, regs=[(36, 0, f'{D}/juno/Legowelt Juno 106 Samples/106 Synth Chorus 80s.wav')])
# (a set with 'syn' is a synthesizer that stands still: as recorded up to there, then a long loop, level)
for S in SETS.values():                       # a note with one recording for two strengths: once
    seen = set(); S['regs'] = [r for r in S['regs'] if not (r[2] in seen or seen.add(r[2]))]
BITS = {}
def go(final):
 regs, coeff_blocks = [], []
 for name, S in SETS.items():
     sr = S['sr']; w = [1.35 if (n or 80) < 50 else 1. if (n or 80) < 75 else .62 for n, _, _ in S['regs']]
     for (n, lay, f), ww in zip(S['regs'], w):
         x = load(f)
         if n is None:
             s = x[2000:2000+32768]; s = abs(np.fft.rfft(s * np.hanning(len(s)), 1 << 20)); f0 = np.argmax(s[2000:]) + 2000; f0 = f0 * SR / (1 << 20); n = round(69 + 12 * np.log2(f0 / 440))
         else: f0 = f0of(x, n)
         bt = BITS.get(f, 4); tot = sum(a * (1 + 4 * BITS.get(q[2], 4)) / 32 for a, q in zip(w, S['regs']))
         ln = S['syn'] if 'syn' in S else min(S['kb'] * 1024 * ww / tot / sr, 2.2) if final else .7   # seconds of data
         e = envdb(x); pts = [lvl(e, t) for t in T]; top = 24. * 2 ** (-(n - 48) / 12 * .62)   # the longest t60 believed
         if 'tail' in S: sl = (lvl(e, S['tail']) - pts[3]) / (S['tail'] - T[3]); pts[4], pts[5] = pts[3] + sl * (T[4] - T[3]), pts[3] + sl * (T[5] - T[3])
         for i in range(1, 6):
             if pts[i] is None or 'tail' not in S and pts[i] < e.max() - 62:
                 sl = (pts[i-1] - pts[i-2]) / (T[i-1] - T[i-2]) if i > 1 else -20; sl = min(sl * .8, -60 / top); pts[i] = pts[i-1] + sl * (T[i] - T[i-1])
             pts[i] = min(pts[i], pts[i-1] - .01)
         pts = np.array(pts); pts = pts * 0 if 'syn' in S else pts; rel = pts - pts[0]; t = np.arange(len(x)) / SR; x = x * 10 ** (-np.interp(t, T, rel) / 20)
         # brightness (energy over 3 f0) in the loop, and later
         def hf(a, b):
             s = x[int(a*SR):int(b*SR)]
             if len(s) < SR * .15 or b * SR > len(x): return None
             X = abs(np.fft.rfft(s * np.hanning(len(s))))**2; fr = np.arange(len(X)) * SR / len(s); return X, fr
         from math import gcd
         g = gcd(int(sr), SR); y = resample_poly(x, sr // g, SR // g); per = sr / f0
         nb = int(ln * sr / 32); nb = min(nb, len(y) // 32 - 2); nl = None
         want = int(min(.55 * nb * 32, max(.10 * sr, .30 * sr))) // 32; best = 9
         for q in range(max(3, want // 2), want + 1):               # a whole number of cycles
             c = q * 32 / per; er = abs(c - round(c)) + .02 * (want - q) / want
             if er < best: best, nl = er, q
         L = nl * 32; end = nb * 32; xf = min(L - 32, int(.12 * sr), end - L - 64) // 1; ls = end - L
         if 'syn' in S:                            # the loop: where its two ends agree best, over a longer crossfade
          q0 = int(S['loop'] * sr / 32); xf = int(.22 * sr); sm = int(.35 * sr); e2 = np.sqrt(np.convolve(y**2, np.hanning(sm) / np.hanning(sm).sum(), 'same')); y = y.copy()
          k0 = end - q0 * 32 - xf; g2 = np.ones(len(y)); g2[k0:] = e2[k0] / e2[k0:]; y = y * np.clip(g2, .3, 3); bestc = -9
          for e0 in range(nb - int(.45 * sr / 32), min(nb + int(.15 * sr / 32), len(y) // 32 - 2), 2):   # and where it may best end
            for q in range(int(q0 * .7), q0 + 1):
              t2, p2 = y[e0*32-xf:e0*32], y[(e0-q)*32-xf:(e0-q)*32]; cc = np.dot(t2, p2) / np.sqrt((t2**2).sum() * (p2**2).sum())
              if cc > bestc: bestc, nl, be = cc, q, e0
          nb = be; end = nb * 32
          L = nl * 32; ls = end - L; print('  loop', name, n, round(L / sr, 2), 's, ends agree', round(bestc, 3))
         if xf > 32:
             a = np.linspace(0, 1, xf); y = y.copy(); tail = y[end-xf:end].copy(); pre = y[ls-xf:ls]
             c = np.dot(tail, pre) / np.sqrt((tail**2).sum() * (pre**2).sum() + 1e-12); c = max(c, 0)
             nrm = 1 / np.sqrt((1-a)**2 + a**2 + 2*a*(1-a)*c); y[end-xf:end] = (tail * (1-a) + pre * a) * nrm
         cuts = []
         ref = hf(ls / sr, end / sr)
         for ta, tb in ((1.4, 1.9), (3., 3.5)):
             r = hf(ta, tb); fc = 20000.
             if ref and r and ta > end / sr:
                 X, fr = ref; Y, fy = r; R = lambda X, fr: X[(fr > 2.5*f0) & (fr < 9000)].sum() / X[(fr > .5*f0) & (fr <= 1.5*f0)].sum(); tgt = R(Y, fy)
                 for fc in np.geomspace(20000, max(1.5*f0, 180), 70):
                     if R(X / (1 + (fr/fc)**2)**2, fr) <= tgt * 1.02: break
             cuts.append(fc)
         cuts = [20000., 20000.] if 'syn' in S else [cuts[0], min(cuts)]; y = y[:end]; k = abs(y).max(); y = y * 30000 / k
         # loudness: the first fifth of a second, weighted to where the ear listens
         w0, w1 = (int(.25*sr), int(.8*sr)) if 'syn' in S else (0, int(.2*sr)); z = sosfiltfilt(butter(1, 350, 'hp', fs=sr, output='sos'), y[w0:w1]) + (1.1 if 'syn' in S else .45) * y[w0:w1]; loud = np.sqrt((z**2).mean()) / 32768
         regs.append(dict(f=f, bits=bt, set=name, note=n, lay=lay, f0=f0, sr=sr, y=y.astype('f4').copy(), nb=nb, lb=nb-nl, env=rel, cut=cuts, gain=.11 / loud, src=os.path.basename(f)))
         for b in range(0, nb, 5):
             s = y[max(0, b*32-2):b*32+32]
             A = np.stack([s[1:-1], s[:-2]], 1); r = np.linalg.lstsq(A.T @ A + 1e3 * np.eye(2), A.T @ s[2:], rcond=None)[0]; coeff_blocks.append(r)
 C = np.array(coeff_blocks); C = C[np.isfinite(C).all(1)]; rng = np.random.RandomState(1); K = C[rng.choice(len(C), 14, False)]   # 16 predictors, learnt
 for _ in range(40):
     d = ((C[:, None] - K) @ np.array([[1, .97], [.97, 1]]) * (C[:, None] - K)).sum(2).argmin(1); K = np.array([C[d == i].mean(0) if (d == i).any() else C[rng.randint(len(C))] for i in range(14)])
 K = np.vstack([[0, 0], [.96, 0], K]); K[:, 1] = np.clip(K[:, 1], -.985, .9); K[:, 0] = np.clip(K[:, 0], -.998 * (1 - K[:, 1]), .998 * (1 - K[:, 1]));   # never a runaway
 K = np.ascontiguousarray(K, 'f4')
 if not final:
  for r in regs:
    for bits in (2, 3, 4):
      dec = np.zeros(r['nb'] * 32, 'f4'); out = np.zeros(r['nb'] * 17, 'u1'); h = np.zeros(2, 'f4'); lib.encode(bits, P(r['y']), r['nb'], P(K), out.ctypes.data_as(ctypes.c_void_p), P(dec), P(h), r['lb'], P(h.copy()))
      if 10 * np.log10((r['y']**2).sum() / ((r['y'] - dec)**2).sum()) >= 47: break
    BITS[r['f']] = bits
  return
 return regs, K
go(False); regs, K = go(True)
blob, rows, off, first = [], [], 0, {}
for r in regs:
    out = np.zeros(r['nb'] * (1 + 4 * r['bits']), 'u1'); dec = np.zeros(r['nb'] * 32, 'f4'); h = np.zeros(2, 'f4'); ls = np.zeros(2, 'f4')
    lib.encode(r['bits'], P(r['y']), r['nb'], P(K), out.ctypes.data_as(ctypes.c_void_p), P(dec), P(h), r['lb'], P(ls))
    snr = 10 * np.log10((r['y']**2).sum() / ((r['y'] - dec)**2).sum())
    print(f"{r['set']:6} {r['note']:3} v{r['lay']} {r['bits']}b {r['src'][:22]:22} {r['nb']*32/r['sr']:.2f}s loop {(r['nb']-r['lb'])*32/r['sr']:.2f} snr {snr:4.1f} g {r['gain']:.2f} env {np.round(r['env'],0)[1:]} cut {np.round(r['cut'])}")
    first.setdefault(r['set'], len(rows))
    rows.append('{%d, %d, %d, %d, %d, %.9ff, %.5ff, %sf, %sf, {%s}, {%d, %d}, %.8ff}' % (off, r['nb'], r['lb'], r['note'], r['lay'] | r['bits'] << 4, r['sr'] / (r['f0'] * SR), r['gain'], np.format_float_scientific(ls[0], unique=True), np.format_float_scientific(ls[1], unique=True), ', '.join('%.2ff' % v for v in r['env'][1:]), r['cut'][0], r['cut'][1], 1 / r['sr']))
    blob.append(out); off += len(out)
b = np.concatenate(blob); names = list(SETS); cnt = [sum(r['set'] == n for r in regs) for n in names]
open(HERE + '/../pcm.h', 'w').write('/* made by samples/build.py from real recordings: see samples/CREDITS.md for whose, and their licences */\n#pragma once\n'
  'typedef struct { uint32_t off; /* bytes */ uint16_t nb, lb; uint8_t note, lay; /* | bits << 4 */ float k, gain, l1, l2; float env[5]; uint16_t cut[2]; float isr; } pcm_reg_t;\n'
  'enum { ' + ', '.join('PCM_' + n.upper() for n in names) + ', NPCM };\n'
  f'static const uint8_t PCM_FIRST[NPCM] = {{{", ".join(str(first[n]) for n in names)}}}, PCM_N[NPCM] = {{{", ".join(map(str, cnt))}}};\n'
  'static const float PCM_CO[16][2] = {' + ', '.join('{%sf, %sf}' % tuple(np.format_float_scientific(v, unique=True) for v in k) for k in K) + '};\n'
  'static const pcm_reg_t PCM_REG[] = {\n' + ',\n'.join(rows) + '};\n'
  f'static const uint8_t PCM[{len(b)}] = {{' + ','.join(map(str, b)) + '};\n'); print(len(b), 'bytes')
