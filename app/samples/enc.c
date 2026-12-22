/* SPDX-License-Identifier: MPL-2.0
 * blocks of 32 samples, 1 + 4 * bits bytes: predictor << 4 | shift, then the codes (2, 3 or 4 bits each, low bits first).
 * s = code * 2^shift + a1 s1 + a2 s2. Every predictor and shift is tried on each block, over the decoder's own history */
#include <math.h>
#include <stdint.h>
void encode(int bits, const float *x, int nb, const float *co, uint8_t *out, float *dec, float *hist, int loopb, float *loopst)
{
    float p1 = 0, p2 = 0; const int lo = -(1 << (bits - 1)), hi = -lo - 1, mask = 2 * hi + 1;
    for (int b = 0; b < nb; b++, x += 32, out += 1 + 4 * bits, dec += 32) {
        double best = 1e300; float bp1 = 0, bp2 = 0;
        if (b == loopb) loopst[0] = p1, loopst[1] = p2;
        for (int k = 0; k < 16; k++) for (int s = 0; s < 15; s++) {
            float q1 = p1, q2 = p2, m = (float)(1 << s), d[32]; uint8_t c[32]; double e = 0;
            for (int i = 0; i < 32; i++) {
                float pr = co[2*k]*q1 + co[2*k+1]*q2, r = (x[i] - pr) / m; int v = (int)lrintf(r);
                v = v < lo ? lo : v > hi ? hi : v; c[i] = v & mask; pr += v * m; d[i] = pr; e += (pr-x[i])*(double)(pr-x[i]);
                if (e > best) break; q2 = q1; q1 = pr;
            }
            if (e < best) { best = e; bp1 = q1; bp2 = q2; out[0] = k << 4 | s; for (int i = 0; i < 4 * bits; i++) out[1+i] = 0; for (int i = 0; i < 32 * bits; i++) out[1 + i / 8] |= (c[i / bits] >> (i % bits) & 1) << (i % 8); for (int i = 0; i < 32; i++) dec[i] = d[i]; }
        }
        p1 = bp1; p2 = bp2;
    }
    hist[0] = p1; hist[1] = p2;
}
