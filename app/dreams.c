/* SPDX-License-Identifier: MPL-2.0 */
/* DREAMS. It composes a record at a time (compose: the drums, a bass line, four chords, a phrase that comes back, and the
 * shape of the whole), plays it a sixteenth at a time (step), and makes every sound of it here (dreams_run): analogue
 * drums, a sequenced bass, a picked one, a string machine; or a hard kick, its rumble and an acid line. Audio interrupt */
#ifdef PLAT_HOST
#include <string.h>
#else
void *memset(void *d, int c, unsigned n);
void *memcpy(void *d, const void *s, unsigned n);
#endif
#include <stdint.h>
#include "plat.h"
#include "fastmath.h"
#include "ep.h"
#include "dreams.h"

volatile uint32_t dr_run, dr_next, dr_break, dr_fill, dr_mute, dr_bpm, dr_in_break, dr_count, dr_beat, dr_style, dr_seed;

typedef int8_t i8;
static uint32_t rs = 1, ns = 77;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static int32_t R(int32_t n) { return (int32_t)((rnd() >> 8) % (uint32_t)n); }
static float F(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static inline float noise(void) { ns = ns * 1664525u + 1013904223u; return (float)(int32_t)ns * (1.0f / 2147483648.0f); }
static float inc(int32_t n) { return 440.0f / SR * fm_exp2f((float)(n - 69) * (1.0f / 12.0f)); }
static float dec(float t) { return fm_exp2f(-9.9546f / (t * SR)); }        /* a sample's fall, for 60 dB in t seconds */
static float etau(float t) { return fm_exp2f(-1.442695f / (t * SR)); }     /* ... for a time constant of t */
static float G(float hz) { return 1.0f - fm_exp2f(-9.0647203f * hz / SR); }
static inline float th(float x)
{
    x = fm_clampf(x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
static inline float blep(float p, float d)
{
    if (p < d) { p /= d; return p + p - p * p - 1.0f; }
    if (p > 1.0f - d) { p = (p - 1.0f) / d; return p * p + p + p + 1.0f; }
    return 0.0f;
}
static inline float saw(float *q, float d)
{
    float p = *q + d;
    p = p >= 1.0f ? p - 1.0f : p;
    *q = p;
    return 2.0f * p - 1.0f - blep(p, d);
}
static inline float sqr(float *q, float d, float w)
{
    float p = *q + d, e;
    p = p >= 1.0f ? p - 1.0f : p;
    *q = p;
    e = p + 1.0f - w;
    e = e >= 1.0f ? e - 1.0f : e;
    return (p < w ? 1.0f : -1.0f) + blep(p, d) - blep(e, d);
}
typedef struct { float a, b, c, d; } lad_t;
static inline float lad(lad_t *l, float x, float g, float k)
{
    x = th(x - k * l->d);
    l->a += g * (x - l->a);
    l->b += g * (l->a - l->b);
    l->c += g * (l->b - l->c);
    l->d += g * (l->c - l->d);
    return l->d;
}
static inline float lp1(float *z, float x, float g) { return *z += g * (x - *z); }
static float ladg(float hz, float sr) { return 1.0f - fm_exp2f(-9.0647203f * fm_clampf(hz, 25.0f, 11000.0f) / sr); }
static inline float at(const float *b, uint32_t w, float d)                /* 512 samples: d ago */
{
    uint32_t i = (uint32_t)d;
    float f = d - (float)i;
    return b[(w - i) & 511u] * (1.0f - f) + b[(w - i - 1u) & 511u] * f;
}

/* ------------------------------------------------------------------ the record --- */
enum { KI = 1, HA = 2, OH = 4, CL = 8, RI = 16, BA = 32, RU = 64, ST = 128, LE = 256, PA = 512, TO = 1024, UP = 2048, FI = 4096, ME = 8192 };
#define NSEC 15u
static struct {
    int32_t berlin, root;
    float bpm, kf, kd, sf, tf, ac, ae, ad, ar, sc, pc;
    i8 kp[32], sp[32], hv[32], tp[32], bn[32], bv[32], bs[32], sv[32], ln[128], lv[128], mn[128], md[128], an[8], prog[4];
    uint32_t square;
    uint8_t bars[NSEC];
    uint16_t fl[NSEC];
} t;
static uint32_t major(int32_t p) { return p == 3 || p == -4 || p == -2; }
static int32_t chordy(int32_t n, int32_t pr)     /* the chord's nearest note */
{
    int32_t b = n, bd = 99, d;
    for (d = -3; d <= 3; d++) {
        int32_t pc = (n + d - pr + 48) % 12, q = (d < 0 ? -d : d) * 2 + (d > 0);
        if ((pc == 0 || pc == 7 || pc == (major(pr) ? 4 : 3)) && q < bd)
            bd = q, b = n + d;
    }
    return b;
}
/* the phrase: eight bars, the same gesture over four chords, and an answer that falls */
static void riff(void)
{
    static const i8 C[8][5] = {{7, 8, 7, 3, 2}, {12, 10, 8, 7, 3}, {3, 2, 0, 3, 7}, {7, 3, 8, 7, 2}, {12, 8, 7, 3, 0}, {15, 14, 12, 8, 7}, {0, 3, 8, 7, 3}, {7, 10, 8, 3, 2}};
    static const i8 P[6][5] = {{7, 8, 7, 3, 1}, {12, 8, 7, 3, 1}, {3, 1, 0, 3, 7}, {0, 1, 3, 8, 7}, {12, 13, 12, 8, 7}, {7, 3, 1, 0, 8}};
    static const i8 D[6][6] = {{12, 4, 8, 8, 0}, {6, 6, 4, 16, 0}, {8, 8, 12, 4, 0}, {3, 3, 10, 4, 12}, {14, 2, 8, 8, 0}, {6, 10, 6, 10, 0}};
    const i8 *c = t.berlin ? P[R(6)] : C[R(8)], *d = D[R(6)];
    int32_t h, j, p;
    for (h = 0; h < 4; h++)
        for (p = h * 32, j = 0; j < 5 && d[j] && p < h * 32 + 32; p += d[j++]) {
            int32_t n = c[(j + (h == 3)) % 5];
            if ((h == 1 && j == 3) || (h == 3 && !d[j + 1]))
                n = c[4];
            if (d[j] >= 6)
                n = chordy(n, t.prog[h]);
            if (!(h == 2 && j == 3 && R(2)))
                t.mn[p] = (i8)n, t.md[p] = d[j];
        }
}
static void hits(i8 *o, const char *p, i8 v) { uint32_t i; for (i = 0; i < 32u; i++) o[i] = p[i & 15u] == 'x' ? v : 0; }
static void compose(uint32_t berlin, float bpm)
{
    static const i8 ROOT[7] = {29, 31, 33, 34, 36, 28, 32};
    int32_t i, k, r, last = t.root;
    memset(&t, 0, sizeof t);
    t.berlin = (int32_t)berlin;
    t.bpm = bpm + (F() - 0.5f) * 1.5f;
    do
        t.root = ROOT[R(7)];
    while (t.root == last);
    t.kf = berlin ? 47.0f + 5.0f * F() : 58.0f + 8.0f * F();
    t.kd = berlin ? 0.34f + 0.1f * F() : 0.17f + 0.05f * F();
    t.sf = berlin ? 190.0f + 20.0f * F() : 205.0f + 50.0f * F();
    t.tf = berlin ? 80.0f + 50.0f * F() : 150.0f + 90.0f * F();
    t.ac = 260.0f + 170.0f * F();
    t.ae = 2.5f + F();
    t.ad = 0.22f + 0.25f * F();
    t.ar = 3.55f + 0.35f * F();
    t.sc = 600.0f + 600.0f * F();
    t.pc = 1300.0f + 1400.0f * F();
    t.square = R(3) == 0;
    for (i = 0; i < 32; i++)
        t.sp[i] = (i & 7) == 4 ? 100 : 0;
    if (berlin) {
        static const i8 C[6][4] = {{0, 3, 1, 0}, {0, 0, 8, 7}, {0, 1, 3, 1}, {0, 7, 8, 3}, {0, 3, 7, 8}, {0, 0, 3, 1}};
        static const char *const GR[4] = {"xx.xxx.xxx.xxxx.", "x.xxx.xxx.xxx.xx", "xxx.x.xxxxx.x.xx", "x.xx.xxxx.xx.xxx"};
        const i8 *c = C[R(6)];
        const char *g = GR[R(4)];
        int32_t o1 = R(4), o2 = 8 + R(8), o;
        for (i = 0; i < 32; i++) {
            t.kp[i] = (i & 3) == 0 ? 100 : 0;
            t.hv[i] = (i8)((i & 3) == 2 ? 100 : (i & 1) ? 48 + R(28) : 72);
            t.tp[i] = (i8)(R(100) < 22 && (i & 3) ? 60 + R(50) : 0);
        }
        if (R(2))
            t.kp[31] = 70;
        if (R(3) == 0)
            t.sp[R(16) + 16] = 45;
        for (i = 0; i < 16; i++) {       /* the acid line winds round a few notes; the second bar turns at its end */
            int32_t in = i & 3, a = c[i >> 2];
            t.bv[i] = g[i] == 'x' ? (i == 0 || (in == 2 && R(2)) ? 2 : 1) : 0;
            t.bn[i] = (i8)(in == 0 || (in == 1 && R(3) == 0) ? 0 : a);
            if (i == o1 + 4 || i == o2)
                t.bn[i] = (i8)(12 + (R(2) ? 0 : a));
            t.bs[i] = t.bv[i] && (in == 1 || (in == 3 && R(2)));
        }
        memcpy(t.bn + 16, t.bn, 16);
        memcpy(t.bv + 16, t.bv, 16);
        memcpy(t.bs + 16, t.bs, 16);
        t.bn[30] = t.bn[14] ? 0 : 1;
        t.bn[31] = 12;
        t.bv[31] = 2;
        t.bs[30] = 1;
        if (R(3) == 0)
            t.prog[3] = 1;
        k = 3 + R(3);
        o = R(4);
        for (i = 0; i < 16; i++)
            if (i * k % 16 < k) {
                int32_t j = (i + o) & 15;
                t.sv[j] = t.sv[j + 16] = (i8)(90 + R(30));
            }
    } else {
        static const char *const K[5] = {"x...x...x...x...", "x.....x.x.....x.", "x..x....x.x.....", "x...x...x...x.x.", "x.x...x.x.....x."};
        static const char *const T[4] = {"......x...x.....", "..........x..x..", "...x..x.........", "......x.......xx"};
        static const char *const Q[5] = {"L.LHL.LHL.LHL.LH", "LLHLLLHLLLHLLLHL", "L.HLL.HLL.HLLHLH", "LLL.LLH.LLL.LLHH", "L.LLH.LLL.LLH.HL"};
        static const i8 GG[6][4] = {{0, 0, 3, -2}, {0, -4, 3, -2}, {0, 3, -2, 5}, {0, 0, -4, -2}, {0, 5, -4, -2}, {0, -2, -4, -2}};
        static const i8 B[4][4] = {{7, 7, 3, 0}, {0, 3, 7, 3}, {7, 3, 0, -2}, {12, 7, 3, 7}};
        static const i8 A[4][8] = {{0, 2, 1, 2, 3, 2, 1, 2}, {0, 1, 2, 3, 2, 1, 2, 1}, {3, 2, 1, 2, 0, 2, 1, 2}, {0, 2, 3, 2, 1, 2, 3, 1}};
        const char *p = K[R(2) ? 0 : R(5)], *q;
        const i8 *b;
        k = R(2);
        hits(t.kp, p, 100);
        for (i = 0; i < 32; i++)
            t.hv[i] = (i8)(k ? ((i & 1) ? 45 + R(20) : (i & 3) == 0 ? 100 : 75) : ((i & 1) ? 0 : (i & 3) == 0 ? 80 : 100));
        if (R(2))
            t.sp[30] = 55;
        if (R(3) == 0)
            t.sp[15] = 40;
        q = T[R(4)];
        for (i = 0; i < 16; i++)
            if (q[i] == 'x') {
                t.tp[i + 16] = 95;
                if (R(2))
                    t.tp[i] = 80;
            }
        q = Q[R(5)];
        for (i = 0; i < 32; i++) {
            char c = q[i & 15];
            t.bv[i] = c == '.' ? 0 : (i & 3) ? 1 : 2;
            t.bn[i] = c == 'H' ? 12 : 0;
        }
        memcpy(t.prog, GG[R(6)], 4);
        b = B[R(4)];                     /* the picked bass, up the neck, holds the chord in eighths */
        for (k = 0; k < 4; k++)
            for (i = 0; i < 16; i++) {
                int32_t s = k * 32 + i * 2, n = t.prog[k] + b[(i >> 2) & 3];
                n = n < 0 ? n + 12 : n > 14 ? n - 12 : n;
                n = chordy(n, t.prog[k]);
                if ((i & 3) == 3 && R(3) == 0)
                    n += R(2) ? -2 : 2;
                r = i >= 13 && (k & 1) && R(2);
                t.ln[s] = (i8)n;
                t.lv[s] = (i8)(r ? 0 : (i & 3) == 0 ? 118 : 84 + R(26));
            }
        memcpy(t.an, A[R(4)], 8);
    }
    riff();
    {                                    /* the shape: in, up, a break, higher, a second break, the top, and out */
        static const uint8_t BR[NSEC] = {16, 8, 16, 8, 16, 8, 8, 8, 16, 16, 8, 8, 16, 8, 16};
        static const uint16_t W[NSEC] = {KI | HA, KI | HA | TO | OH | BA, KI | HA | BA | OH | ST, KI | HA | BA | CL | ME | FI, KI | HA | BA | CL | OH | LE | ST,
            KI | HA | BA | CL | OH | PA | LE | ME | FI, PA | ME | LE, PA | ME | BA | UP, KI | HA | BA | CL | OH | RI | ME | PA | LE | ST,
            KI | HA | BA | CL | OH | RI | ST | LE | PA, KI | HA | BA | CL | TO | FI, PA | ME | LE | ST | UP | HA,
            KI | HA | BA | CL | OH | RI | LE | ST | ME | PA, KI | HA | BA | CL | OH | ME | FI, KI | HA | TO | OH};
        static const uint16_t X[NSEC] = {KI | HA | RU, KI | HA | TO | RU | OH, KI | HA | BA | OH | RU, KI | HA | BA | CL | RU | ME | FI, KI | HA | BA | CL | OH | RU | ME,
            KI | HA | BA | CL | OH | RU | PA | ME | FI, PA | ME | HA, PA | ME | BA | UP, KI | HA | BA | CL | OH | RI | RU | ME, KI | HA | BA | CL | OH | RI | RU | ST,
            KI | HA | BA | CL | RU | TO | FI, PA | ME | BA | UP | HA, KI | HA | BA | CL | OH | RI | RU | ST | ME, KI | HA | BA | CL | OH | RU | ME | FI, KI | HA | TO | RU | OH};
        for (i = 0; i < (int32_t)NSEC; i++) {
            t.bars[i] = BR[i];
            t.fl[i] = berlin ? X[i] : W[i];
            if (i > 2 && i < 13 && !(t.fl[i] & UP) && R(4) == 0)
                t.fl[i] ^= (uint16_t)(R(2) ? TO : OH);
        }
    }
}

/* ---------------------------------------------------------------- the hands on it --- */
static int16_t *e0, *e1, *slapb, *rum;
static float *room, *strb, *hkb, *ksb, *khb;
static uint32_t slap_n;
#define ECHO 20300u                      /* the echo's longest, of the memory lent; the rumble's line comes after it, one sample in four */
#define RUM 3480u
static const uint16_t CLN[8] = {1557, 1617, 1491, 1422, 1580, 1640, 1514, 1445}, ALN[4] = {556, 341, 579, 364};
static struct {
    uint32_t on, sec, sb, bar, st, left, len, gate, seed0;        /* where it is; left: samples to the next sixteenth */
    float bpm, frac, inten;
    uint32_t fl, n_tr;
    /* what each voice is doing: envelopes, phases, filters */
    float ke, kph, kc1, kc2, kc3, kn, kv, kd, ka1, ka2;
    uint32_t kt;
    float duck, dk;
    float he, oe, re, hvv, heD, oeD, reD, mp[6];
    float se, sn, sv, sph, sp2, sc, seD, snD, scD, ce, ceD;
    uint32_t cb, ct;
    float te, tp, tv, tf, tc, teD, tcD;
    float bp1, bp2, bf, bft, be, ba, bacc, bcap, kl, aD;
    uint32_t bgate;
    lad_t bl, sl, ll;
    float sp[8], stf[4], sa, sfe, saD, sfD;
    float lp, lf, la, lfe, laD;
    float ksd, ksz, ksa, kexv, kdc;
    int32_t kex;
    float mf, mft, mg, ma, mage, mp1, mp2, mp3, mvb;
    float pp[8], pf[4], pa, l1, l2, tap[5];
    float cL, cB, uL, uB, up, ure;
    float dr[24], z[44], env, vg[7];
    float slow, slow2, slow3, sprog;
    uint32_t w, dw, sw, rw, rq, ci[8], ai[4];
    float ra, dj1[2], dj2[2], djg, fade;
    uint32_t quiet;
} v;

void dreams_mem(int16_t *a, int16_t *b, uint32_t n, float *rm, uint32_t rn, float *small, int16_t *sl, uint32_t sn)
{
    (void)rn;
    (void)n;                             /* (at least ECHO + RUM; the room 14148 floats, small 2048) */
    e0 = a;
    e1 = b;
    rum = a + ECHO;
    room = rm;
    strb = small;
    hkb = small + 512;
    ksb = small + 1024;
    khb = small + 1536;
    slapb = sl;
    slap_n = sn;
}
void dreams_reset(void)
{
    memset(&v, 0, sizeof v);
    v.cb = 9;
    v.ksd = 100.0f;
}

/* a set of sixteen records or so: it warms up, climbs, and lets go; then again */
static void record(uint32_t quick)
{
    uint32_t i = v.n_tr++ % 17u, style = par[P_DSTYLE], b;
    float x = (float)i / 17.0f, en = x < 0.85f ? x / 0.85f : 1.0f - (x - 0.85f) * 3.3f;
    b = style == 0u ? F() < 0.15f + 0.85f * en : style == 2u;
    compose(b, (style == 2u ? 127.0f + 8.0f * en : 122.0f + 13.0f * en));
    dr_style = b;
    dr_count = v.n_tr;
    if (quick)
        t.bars[0] = 4;
    v.sec = v.sb = v.bar = v.st = 0;
}
static uint32_t flags(void)              /* the section's parts, less what the hands took out, by how much is asked for */
{
    uint32_t f = t.fl[v.sec], m = dr_mute, p = par[P_DPOWER];
    if (p < 50u)
        f &= ~(uint32_t)RI;
    if (p < 38u)
        f &= ~(uint32_t)(OH | TO);
    if (p < 24u)
        f &= ~(uint32_t)(CL | ST | LE);
    if (p < 10u)
        f &= ~(uint32_t)(KI | HA | RU);
    if (p > 75u && (f & KI) && (f & BA))
        f |= CL | OH | RI | ST;
    if (p > 90u && (f & KI) && (f & BA))
        f |= ME | (t.berlin ? 0 : LE);
    if (m & DR_KICK)
        f &= ~(uint32_t)(KI | RU);
    if (m & DR_HATS)
        f &= ~(uint32_t)(HA | OH | RI);
    if (m & DR_SNARE)
        f &= ~(uint32_t)(CL | TO);
    if (m & DR_BASS)
        f &= ~(uint32_t)BA;
    if (m & DR_SYNTH)
        f &= ~(uint32_t)(ST | LE);
    if (m & DR_STRINGS)
        f &= ~(uint32_t)PA;
    if (m & DR_RIFF)
        f &= ~(uint32_t)ME;
    return f;
}
static float wave_of(float turns) { return 0.5f + 0.5f * fm_sin_turns(turns - fm_floorf(turns)); }

static void step(void)                   /* the next sixteenth: who plays, and how the slow things have moved */
{
    uint32_t s, s32, s64, fl, B, lastb, cut, roll, tf, i;
    int32_t pr;
    float pos, sp, hum, want, peak, L;
    if (v.st == 0u) {                    /* a bar: the only place where the hands' wishes come true */
        if (dr_next) {
            dr_next = dr_break = 0;
            record(1);
        } else if (dr_break) {
            dr_break = 0;
            if (t.fl[v.sec] & UP)
                v.sec++, v.sb = 0;
            else
                v.sec = v.sec < 8u ? 7u : 11u, v.sb = 0;
            v.bar = 0;
        } else if (v.sb >= t.bars[v.sec]) {
            v.sb = 0;
            if (++v.sec >= NSEC)
                record(0);
        }
        want = t.bpm - v.bpm;
        v.bpm += fm_clampf(want, -0.5f, 0.5f);
        dr_in_break = (t.fl[v.sec] & UP) != 0;
    }
    B = (uint32_t)t.berlin;
    s = v.st;
    s32 = s + 16u * (v.bar & 1u);
    s64 = s + 16u * (v.bar & 7u);
    fl = v.fl = flags();
    L = (float)t.bars[v.sec];
    lastb = v.sb + 1u == t.bars[v.sec];
    cut = lastb && (fl & FI) && s >= 8u;
    sp = v.sprog = ((float)v.sb + (float)s * 0.0625f) / L;
    pr = fl & (BA | ST | PA | LE | ME) ? t.prog[(v.bar >> 1) & 3u] : 0;
    {
        float bpm = v.bpm + ((float)par[P_DTEMPO] - 50.0f) * 0.4f, n = SR * 15.0f / bpm + v.frac + (B ? 0.0f : (F() - 0.5f) * 60.0f);
        v.len = (uint32_t)n;
        v.frac = SR * 15.0f / bpm + v.frac - (float)v.len;
        v.frac = fm_clampf(v.frac, -100.0f, 100.0f);
        dr_bpm = (uint32_t)(bpm + 0.5f);
    }
    if ((s & 3u) == 0u)
        dr_beat++;
    pos = (float)v.bar + (float)s * 0.0625f;
    v.slow = wave_of(pos / 24.0f - 0.159f);
    v.slow2 = wave_of(pos / 14.0f + 0.318f);
    v.slow3 = wave_of(pos / 10.0f);
    peak = fl & RI ? 1.0f : 0.0f;
    for (i = 0; i < 24u; i++)            /* nothing stays quite in tune */
        v.dr[i] = v.dr[i] * 0.985f + (F() - 0.5f) * 0.0011f;
    hum = 1.0f + 0.10f * (F() - 0.5f);

    if ((fl & KI) && !cut && t.kp[s32]) {
        v.ke = v.kn = v.kc1 = v.kc2 = v.duck = 1.0f;
        v.kt = 0;
        v.kph = 0.0f;
        v.kv = (float)t.kp[s32] * 0.01f * (B ? 1.0f : hum);
        v.kd = dec(t.kd * 2.3f);
        v.ka1 = etau(B ? 0.009f : 0.011f);
        v.ka2 = etau(0.042f);
    }
    if ((fl & HA) && t.hv[s32]) {
        v.hvv = (float)t.hv[s32] * 0.01f * hum * (0.8f + 0.2f * v.slow2);
        v.he = B && (s & 3u) == 2u && (fl & OH) ? 0.0f : 1.0f;
    }
    if ((fl & OH) && (B ? (s & 3u) == 2u : (s == 14u || (s == 6u && (v.bar & 1u)))))
        v.oe = 1.0f, v.he = 0.0f;
    if ((fl & RI) && (s & (B ? 1u : 3u)) == 0u)
        v.re = (s & 3u) == 2u ? 1.0f : 0.62f;
    roll = ((fl & UP) && sp > 0.3f && !(dr_mute & DR_SNARE) && (sp < 0.55f ? (s & 3u) == 0u : sp < 0.8f ? (s & 1u) == 0u : 1u)) || dr_fill;
    if (((fl & CL) && t.sp[s32] && !cut) || roll) {
        v.se = v.sn = v.sc = 1.0f;
        v.sph = 0.0f;
        v.sv = (roll ? (dr_fill ? 0.55f + 0.3f * (float)(s & 3u) * 0.33f : 0.25f + 0.5f * sp) : (float)t.sp[s32] * 0.01f) * hum;
        if (B && !roll)
            v.ce = 1.0f, v.cb = v.ct = 0;
        else
            v.cb = 9;
    }
    tf = lastb && (fl & FI) && s >= 8u && !(dr_mute & DR_SNARE);
    if (((fl & TO) && t.tp[s32] && !cut) || (tf && (!B || (s & 1u)))) {
        v.te = v.tc = 1.0f;
        v.tp = 0.0f;
        v.tv = (tf ? 1.0f : (float)t.tp[s32] * 0.01f) * hum;
        v.tf = t.tf * (tf ? 1.5f - 0.085f * (float)(s - 8u) : (s & 3u) == 2u ? 1.0f : 0.8f);
    }
    {
        uint32_t pv = (s32 + 31u) & 31u, tied = B && t.bs[pv] && t.bv[pv];
        if ((fl & BA) && t.bv[s32] && !cut) {
            v.bft = inc(t.root + t.bn[s32] + pr);
            if (!tied)
                v.be = 1.0f, v.bf = v.bft;
            v.bgate = 1;
            v.bacc = t.bv[s32] == 2 ? 1.0f : 0.0f;
            v.bcap += 0.35f * (1.0f - v.bcap) * v.bacc;
        } else
            v.bgate = tied && (fl & BA) && !cut;
        v.gate = B ? (t.bs[s32] && t.bv[s32] ? v.len : v.len * 9u / 16u) : t.bv[(s32 + 1u) & 31u] ? v.len * 9u / 10u : v.len * 2u;
    }
    if (B && (fl & ST) && t.sv[s32]) {
        static const i8 c[4] = {0, 3, 7, 10};
        for (i = 0; i < 4u; i++)
            v.stf[i] = inc(t.root + 24 + pr + c[i]);
        v.sa = (float)t.sv[s32] * hum * (1.0f / 115.0f);
        v.sfe = 1.0f;
    }
    if (!B && (fl & ST) && (s & 3u) != ((v.bar & 1u) ? 3u : 9u)) {
        const i8 c[4] = {0, (i8)(major(pr) ? 4 : 3), 7, 12};
        v.lf = inc(t.root + 36 + pr + c[(uint32_t)t.an[s & 7u] & 3u]);
        v.la = v.lfe = (s & 3u) == 0u ? 1.0f : 0.72f;
    }
    if ((fl & ME) && t.md[s64]) {
        v.mft = inc(t.root + 36 + t.mn[s64]);
        if (v.mg <= 0.0f)
            v.mf = v.mft * 0.97f;
        v.mg = (float)t.md[s64] * (float)v.len * 0.92f;
        v.mage = 0.0f;
    }
    if (!B && (fl & LE) && t.lv[s64]) {
        v.ksd = fm_clampf(1.0f / inc(t.root + 24 + t.ln[s64]) * (1.0f - v.dr[20]) - 1.0f, 20.0f, 500.0f);
        v.kexv = (float)t.lv[s64] * hum * (1.0f / 118.0f);
        v.kex = (int32_t)v.ksd;
        v.ksa = 1.0f;
    }
    if ((fl & PA) && s == 0u && (v.bar & 1u) == 0u) {
        const i8 c[4] = {0, 7, (i8)(major(pr) ? 16 : 15), (i8)(B ? 22 : 19)};
        for (i = 0; i < 4u; i++)
            v.pf[i] = inc(t.root + 24 + pr + c[i]);
    }
    v.heD = dec(B ? 0.07f : 0.05f);
    v.oeD = dec(B ? 0.34f : 0.24f);
    v.reD = dec(0.8f);
    v.snD = dec(B ? 0.24f : 0.19f);
    v.seD = dec(B ? 0.16f : 0.12f);
    v.scD = etau(0.008f);
    v.teD = dec(B ? 0.34f : 0.42f);
    v.tcD = etau(B ? 0.03f : 0.075f);
    v.aD = B ? dec((v.bacc > 0.0f ? 0.2f : t.ad) * (1.0f + 0.8f * v.slow2 + 0.25f * peak) * 2.2f) : dec(0.34f);
    v.sfD = dec(0.3f + 0.4f * v.slow);
    v.saD = dec(0.4f + 0.5f * v.slow);
    v.laD = dec(0.3f);
    v.dk = etau(B ? 0.095f : 0.05f);
    v.left = v.len;
    if (++v.st >= 16u) {
        v.st = 0;
        v.sb++;
        v.bar++;
    }
}

/* ------------------------------------------------------------------- the sound --- */
#define FOR for (i = 0; i < n; i++)
static float wn[32], wm[32], du[32], cen[32], xl[32], xr[32], ec[32], rv[32], kk[32], rl[32], rr[32];

static void drums(uint32_t n, uint32_t B)
{
    uint32_t i, j;
    float gk = B ? 0.66f : 0.76f, lo = G(B ? 5200.0f : 1500.0f);
    {                                    /* the kick, and the room it makes for itself */
        float ke = v.ke, ph = v.kph, c1 = v.kc1, c2 = v.kc2, kn = v.kn, z = v.z[0], d = v.duck, dd = v.dk, a1 = v.ka1, a2 = v.ka2, kd = v.kd;
        float f0 = t.kf / SR, f1 = (B ? 230.0f : 120.0f) / SR, f2 = B ? 75.0f / SR : 0.0f;
        uint32_t kt = v.kt, hold = B ? 2425u : 882u;
        FOR {
            float x, k;
            if (ke > 1e-4f) {
                ph += f0 + f1 * c1 + f2 * c2;
                ph = ph >= 1.0f ? ph - 1.0f : ph;
                c1 *= a1;
                c2 *= a2;
                if (++kt > hold)
                    ke *= kd;
                x = fm_sin_turns(ph) * ke;
                z += lo * (wn[i] * kn - z);
                if (B) {
                    kn *= 0.985f;
                    k = th(th(x * 3.4f + 0.25f * x * x) * 1.225f + z * 0.69f);
                } else {
                    kn *= 0.992f;
                    k = th(x * 1.9f) * 0.95f + z * 0.8f;
                }
                k *= v.kv;
            } else
                k = 0.0f;
            d *= dd;
            du[i] = d;
            kk[i] = k;
            cen[i] = k * gk;
        }
        v.ke = ke; v.kph = ph; v.kc1 = c1; v.kc2 = c2; v.kn = kn; v.z[0] = z; v.duck = d + 1e-20f; v.kt = kt;
    }
    if (v.he + v.oe + v.re > 1e-4f) {    /* metal: six squares and noise */
        static const float M[6] = {2050.0f / SR, 3010.0f / SR, 4150.0f / SR, 5390.0f / SR, 6230.0f / SR, 8030.0f / SR};
        float g1 = G(3600.0f), g2 = G(5200.0f), sc = B ? 0.82f : 0.7f, he = v.he, oe = v.oe, re = v.re, z1 = v.z[1], z2 = v.z[2];
        float hl = B ? 2.0f : 2.3f, hr = B ? 2.2f : 1.9f, ql = B ? 2.0f : 2.4f, qr = B ? 1.7f : 2.8f, m[32], hv = v.hvv;
        memset(m, 0, sizeof m);
        for (j = 0; j < 6u; j++) {
            float p = v.mp[j], q = M[j] * sc;
            FOR {
                p += q;
                p = p >= 1.0f ? p - 1.0f : p;
                m[i] += p < 0.5f ? 0.17f : -0.17f;
            }
            v.mp[j] = p;
        }
        FOR {
            float s = B ? m[i] * 0.9f + wn[i] * 0.45f : wn[i] * 0.75f + m[i] * 0.25f, h, q;
            z1 += g1 * (s - z1);
            s -= z1;
            z2 += g2 * (s - z2);
            s -= z2;
            if (B)
                s = (float)(int32_t)(s * 28.0f + (s < 0.0f ? -0.5f : 0.5f)) * (1.0f / 28.0f);
            he *= v.heD;
            oe *= v.oeD;
            re *= v.reD;
            h = th(s * (he * hv + oe * 0.8f) * 1.6f) * 0.62f;
            q = (s * 0.5f + m[i] * 0.25f) * re * 0.5f;
            xl[i] += h * hl + q * ql;
            xr[i] += h * hr + q * qr;
            rv[i] += B ? 0.0f : h * 0.08f;
        }
        v.he = he; v.oe = oe; v.re = re; v.z[1] = z1; v.z[2] = z2;
    }
    {                                    /* snare, clap; toms, or the synth drum; the short digital echo after them */
        float hi = G(B ? 1400.0f : 900.0f), top = G(B ? 9000.0f : 6500.0f), f0 = t.sf / SR, tq = v.tf / SR, cg = 2.0f * fm_sin_turns(0.25f * 1250.0f / SR);
        float g38 = G(3800.0f), dA = dec(0.03f), dB_ = dec(0.27f);
        uint32_t sd = 3660u, on = v.sn > 1e-4f || v.te > 1e-4f || (v.cb < 9u && v.ce > 1e-4f);
        if (on || !B)
            FOR {
                float nz, sn = 0.0f, cl = 0.0f, tom = 0.0f, e = 0.0f;
                if (v.sn > 1e-4f) {
                    v.se *= v.seD;
                    v.sn *= v.snD;
                    v.sc *= v.scD;
                    v.sph += f0 * (1.0f + 0.55f * v.sc);
                    v.sph = v.sph >= 1.0f ? v.sph - 1.0f : v.sph;
                    v.sp2 += f0 * 1.62f;
                    v.sp2 = v.sp2 >= 1.0f ? v.sp2 - 1.0f : v.sp2;
                    nz = wm[i] - lp1(&v.z[3], wm[i], hi);
                    nz = lp1(&v.z[4], nz, top);
                    sn = th((fm_sin_turns(v.sph) * 0.75f + fm_sin_turns(v.sp2) * 0.35f) * v.se * (B ? 1.3f : 1.5f) + nz * v.sn * (B ? 1.5f : 1.25f)) * v.sv;
                }
                if (v.cb < 9u && v.ce > 1e-4f) {
                    float x;
                    if (v.cb < 3u && ++v.ct > 463u)
                        v.ct = 0, v.cb++, v.ce = 1.0f;
                    v.ce *= v.cb < 3u ? dA : dB_;
                    for (j = 0; j < 2u; j++) {
                        v.cL += cg * v.cB;
                        x = wn[i] - v.cL - 0.65f * v.cB;
                        v.cB += cg * x;
                    }
                    cl = v.cB * v.ce * 0.9f;
                }
                if (v.te > 1e-4f) {
                    v.te *= v.teD;
                    v.tc *= v.tcD;
                    v.tp += tq * (B ? 1.0f + 0.8f * v.tc : 0.55f + 2.1f * v.tc);
                    v.tp = v.tp >= 1.0f ? v.tp - 1.0f : v.tp;
                    tom = th((fm_sin_turns(v.tp) * 1.4f + (B ? 0.0f : wm[i] * 0.16f)) * v.te) * v.tv;
                }
                if (!B) {
                    uint32_t q = v.sw >= sd ? v.sw - sd : v.sw + slap_n - sd;
                    float y = (float)slapb[q] * (1.0f / 16384.0f);
                    slapb[v.sw] = (int16_t)(fm_clampf((sn + tom * 0.7f) * 0.55f + y * 0.18f, -1.9f, 1.9f) * 16384.0f);
                    v.sw = v.sw + 1u >= slap_n ? 0u : v.sw + 1u;
                    e = lp1(&v.z[10], y, g38);
                    cen[i] += sn * 0.84f;
                    xl[i] += e * 0.35f + tom * 0.55f;
                    xr[i] += e * 0.75f + tom * 0.35f;
                    ec[i] += tom * 0.15f;
                    rv[i] += sn * 0.5f + tom * 0.5f;
                } else {
                    cen[i] += sn * 0.46f + cl * 1.05f + tom * 0.5f;
                    ec[i] += cl * 0.05f;
                    rv[i] += sn * 0.28f + cl * 0.45f + tom * 0.25f;
                }
            }
    }
    if (B || v.ure > 1e-4f) {            /* the rumble: the kick through its own echoes, one sample in four, dark, out of its way */
        uint32_t r16 = v.len / 4u, far = 2u * r16 + 75u, a, b, on = (v.fl & RU) != 0;
        float g95 = G(95.0f), g33 = G(33.0f), lv = 0.0f;
        far = far > RUM - 2u ? RUM - 2u : far;
        a = (v.rw + RUM - (r16 < RUM ? r16 : RUM - 2u)) % RUM;
        b = (v.rw + RUM - far) % RUM;
        FOR {
            float r1 = (float)rum[a] * (1.0f / 16384.0f), r2 = (float)rum[b] * (1.0f / 16384.0f), u;
            v.ra += on ? kk[i] : 0.0f;
            if (++v.rq >= 4u) {
                rum[v.rw] = (int16_t)(th(v.ra * 0.25f * 0.7f + r1 * 0.42f + r2 * 0.26f) * 16384.0f);
                v.rq = 0;
                v.ra = 0.0f;
                v.rw = v.rw + 1u >= RUM ? 0u : v.rw + 1u;
                a = a + 1u >= RUM ? 0u : a + 1u;
                b = b + 1u >= RUM ? 0u : b + 1u;
            }
            lp1(&v.z[11], r1 + r2, g95);
            lp1(&v.z[12], v.z[11], g95);
            u = v.z[12] - lp1(&v.z[13], v.z[12], g33);
            u = th(u * 4.0f) * 0.55f * (1.0f - 0.98f * du[i]);
            lv = fm_maxf(lv, fm_fabsf(u));
            cen[i] += u * 0.30f;
        }
        v.ure = fm_maxf(lv, v.ure * 0.99f);
    }
}

static void synths(uint32_t n, uint32_t B, float cutm, float drv, float open)
{
    uint32_t i, j, k;
    float peak = v.fl & RI ? 1.0f : 0.0f;
    v.bcap *= 0.9987f;
    if (v.ba > 1e-4f || v.bgate) {
        float g60 = etau(0.022f);
        if (B) {                         /* the acid line: a saw or a square through four poles close to singing, then dirt */
            float ac = t.ac * (peak > 0.0f ? 0.9f + 0.9f * v.slow3 : 0.7f + v.slow * v.slow) * cutm * (v.fl & UP ? 0.8f + 1.8f * v.sprog : 1.0f);
            float ar = t.ar + 0.12f * v.slow3 + 0.12f + 0.30f * peak, g36 = G(36.0f), g = 0.0f, pre = 2.0f + 3.0f * drv, gl = 1.0f - g60;
            FOR {
                float x, o = 0.0f, d;
                if (v.gate <= v.len - v.left + i)
                    v.bgate = 0;
                v.bf += (v.bft * (1.0f + v.dr[0]) - v.bf) * gl;
                v.be *= v.aD;
                v.ba += ((v.bgate ? 1.0f : 0.0f) - v.ba) * (v.bgate ? 0.02f : 0.004f);
                v.kl += 0.02f * (v.bacc - v.kl);
                if (!(i & 7u))
                    g = ladg(ac * fm_exp2f(v.be * (t.ae + v.kl * 0.9f) + v.bcap * 0.9f), 2.0f * SR);
                for (j = 0; j < 2u; j++) {
                    x = t.square ? sqr(&v.bp1, v.bf * 0.5f, 0.48f) : saw(&v.bp1, v.bf * 0.5f);
                    o = lad(&v.bl, x * 0.30f, g, ar + v.kl * 0.12f);
                }
                o *= 5.2f * (1.0f + 0.5f * v.kl);
                o -= lp1(&v.z[5], o, g36);
                d = th(o * pre);
                cen[i] += (d * 0.85f + o * 0.2f) * v.ba * (0.72f + 0.42f * v.kl) * (1.0f + 0.18f * peak) * (1.0f - 0.55f * du[i]) * 0.53f;
            }
        } else {                         /* the sequenced bass */
            float f0 = (240.0f + 260.0f * v.slow) * cutm, f1 = 2300.0f + 1500.0f * v.bacc, g = 0.0f;
            FOR {
                float x, o;
                if (v.gate <= v.len - v.left + i)
                    v.bgate = 0;
                v.bf += (v.bft * (1.0f + v.dr[0]) - v.bf) * 0.01f;
                v.be *= v.aD;
                v.ba += ((v.bgate ? 1.0f : 0.0f) - v.ba) * (v.bgate ? 0.03f : 0.0025f);
                if (!(i & 7u))
                    g = ladg(f0 + v.be * v.be * v.be * f1, SR);
                x = saw(&v.bp1, v.bf) * 0.6f + sqr(&v.bp2, v.bf * (1.003f + v.dr[1]), 0.44f) * 0.5f;
                o = lad(&v.bl, x * 1.3f, g, 1.9f) * 2.5f;
                cen[i] += th(o * 1.4f) * v.ba * (1.0f - 0.35f * du[i]) * 0.38f;
            }
        }
    }
    if (v.sa > 1e-4f) {                  /* the stab */
        float a[32], g = 0.0f;
        memset(a, 0, sizeof a);
        for (k = 0; k < 8u; k++) {
            float p = v.sp[k], d = v.stf[k & 3u] * (k < 4u ? 1.0f + v.dr[2u + k] : 1.009f + v.dr[2u + k]);
            FOR
                a[i] += saw(&p, d);
            v.sp[k] = p;
        }
        FOR {
            float s;
            v.sa *= v.saD;
            v.sfe *= v.sfD;
            if (!(i & 7u))
                g = ladg((t.sc * (0.7f + 1.2f * v.slow2) + v.sfe * v.sfe * t.sc * 4.5f) * open * cutm, SR);
            s = lad(&v.sl, a[i] * 0.3f, g, 1.7f) * 2.2f * v.sa;
            s = th(s * 1.5f) * (1.0f - 0.5f * du[i]);
            xl[i] += s * 0.40f;
            xr[i] += s * 0.44f;
            ec[i] += s * 0.42f;
            rv[i] += s * 0.3f;
        }
    }
    if (v.la > 1e-3f) {                  /* the sequencer's pluck */
        float g = 0.0f, f = v.lf * (1.0f + v.dr[10]);
        FOR {
            float s;
            v.la *= v.laD;
            v.lfe *= v.laD;
            if (!(i & 7u))
                g = ladg((600.0f + 900.0f * v.slow) * cutm + v.lfe * v.lfe * (1600.0f + 1800.0f * v.slow3), SR);
            s = lad(&v.ll, sqr(&v.lp, f, 0.32f) * 0.7f, g, 1.9f) * 2.0f * v.la * v.la;
            s = th(s * 1.6f) * (1.0f - 0.4f * du[i]);
            xl[i] += s * 0.80f;
            xr[i] += s * 0.58f;
            ec[i] += s * 0.42f;
            rv[i] += s * 0.22f;
        }
    }
}

static void strings(uint32_t n, uint32_t B, float cutm, float open, float rg)
{
    static const float TH[3] = {0.0f, 1.0f / 3.0f, 2.0f / 3.0f};
    uint32_t i, j;
    float a[32], in = 1.0f / (float)n, tap[5], lfo;
    memset(a, 0, sizeof a);
    v.pa += ((v.fl & PA ? 1.0f : 0.0f) - v.pa) * 0.00005f * (float)n;
    if (v.pa > 1e-3f) {                  /* the string machine: four notes and their octaves */
        float g7 = G(fm_minf(t.pc * (1.0f + 1.2f * v.slow) * open * cutm, 12000.0f)), g8 = G(6000.0f), g9 = G(200.0f), dd = B ? 0.55f : 0.15f;
        for (j = 0; j < 4u; j++) {
            float p = v.pp[j], q = v.pp[j + 4u], d = v.pf[j] * (1.0f + v.dr[12u + j]);
            FOR
                a[i] += saw(&p, d) * 0.12f + saw(&q, d * 2.0f) * 0.09f;
            v.pp[j] = p;
            v.pp[j + 4u] = q;
        }
        FOR {
            float x = lp1(&v.z[7], a[i], g7);
            x = lp1(&v.z[8], x, g8);
            x -= lp1(&v.z[9], x, g9);
            a[i] = x * v.pa * (1.0f - dd * du[i]);
        }
    }
    v.mg -= (float)n;
    v.mage += (float)n;
    if (v.mg > 0.0f || v.ma > 1e-3f) {   /* the voice that haunts it: slow, gliding, a little out of true */
        float up = v.mg > 0.0f ? 1.0f : 0.0f, ga = up > 0.0f ? (B ? 0.00016f : 0.00022f) : 0.00009f, gf = B ? 0.00045f : 0.0009f;
        float vb = v.mage > 9000.0f ? fm_minf((v.mage - 9000.0f) * (1.0f / 16000.0f), 1.0f) * 0.0055f : 0.0f, m;
        float g1 = G((B ? 1100.0f : 2300.0f) * (0.7f + 0.6f * v.slow2) * fm_minf(open * cutm, 3.0f)), g2 = G(B ? 1800.0f : 4200.0f);
        v.mvb += 5.1f * (float)n / SR;
        v.mvb = v.mvb >= 1.0f ? v.mvb - 1.0f : v.mvb;
        m = 1.0f + vb * fm_sin_turns(v.mvb) + v.dr[21] * 1.4f;
        FOR {
            float f, x;
            v.ma += (up - v.ma) * ga;
            v.mf += (v.mft - v.mf) * gf;
            f = v.mf * m;
            if (B) {
                v.mp1 += f;
                v.mp1 = v.mp1 >= 1.0f ? v.mp1 - 1.0f : v.mp1;
                x = fm_sin_turns(v.mp1) * 0.75f + saw(&v.mp2, f * 0.5f * (1.0f + v.dr[22])) * 0.35f;
            } else
                x = saw(&v.mp2, f * (1.0f + v.dr[22])) * 0.45f + saw(&v.mp3, f * 0.5f * (1.002f + v.dr[23])) * 0.40f;
            x = lp1(&v.z[33], x, g1);
            x = lp1(&v.z[34], x, g2) * v.ma * (1.0f - (B ? 0.35f : 0.1f) * du[i]) * rg;
            if (B) {
                a[i] += x * 0.20f;
                xl[i] += x * 0.19f;
                xr[i] += x * 0.17f;
                ec[i] += x * 0.50f;
                rv[i] += x * 0.5f;
            } else {
                a[i] += x * 0.62f;
                ec[i] += x * 0.4f;
                rv[i] += x * 0.35f;
            }
        }
    }
    v.l1 += 0.63f * (float)n / SR;
    v.l1 = v.l1 >= 1.0f ? v.l1 - 1.0f : v.l1;
    v.l2 += 5.9f * (float)n / SR;
    v.l2 = v.l2 >= 1.0f ? v.l2 - 1.0f : v.l2;
    for (j = 0; j < 3u; j++) {
        float p = v.l1 + TH[j], q = v.l2 + TH[j];
        tap[j] = 230.0f + 95.0f * fm_sin_turns(p >= 1.0f ? p - 1.0f : p) + 13.0f * fm_sin_turns(q >= 1.0f ? q - 1.0f : q);
    }
    lfo = 60.0f * fm_sin_turns(v.l1);
    tap[3] = 330.0f + lfo;
    tap[4] = 400.0f - lfo;
    if (v.tap[0] == 0.0f)
        memcpy(v.tap, tap, sizeof tap);
    {                                    /* its three lines of chorus */
        float pw = B ? 0.7f : 0.95f, rw = B ? 0.3f : 0.22f, d[3], s[3];
        for (j = 0; j < 3u; j++)
            d[j] = v.tap[j], s[j] = (tap[j] - v.tap[j]) * in;
        FOR {
            float x, y, z;
            strb[(v.w + i) & 511u] = a[i];
            x = at(strb, v.w + i, d[0]);
            y = at(strb, v.w + i, d[1]) * 0.55f;
            z = at(strb, v.w + i, d[2]);
            d[0] += s[0];
            d[1] += s[1];
            d[2] += s[2];
            xl[i] += (x + y) * pw;
            xr[i] += (z + y) * pw;
            rv[i] += (x + z + y + y) * rw;
        }
    }
    if (v.ksa > 1e-3f) {                 /* the picked string: a pick, a delay line, a bright pickup, a chorus */
        float g3 = G(3000.0f), dl = v.ksd + 0.5f, d3 = v.tap[3], d4 = v.tap[4], s3 = (tap[3] - d3) * in, s4 = (tap[4] - d4) * in, off = v.fl & LE ? 1.0f : 0.9998f;
        uint32_t pk = (uint32_t)(v.ksd * 0.13f) + 1u;
        FOR {
            uint32_t w = v.w + i;
            float ex = 0.0f, y, o, h, c, hl, hr;
            if (v.kex > 0) {
                v.kex--;
                ex = (wn[i] * 0.55f + (wn[i] - wm[i]) * 0.3f) * v.kexv - 0.8f * khb[(w - pk) & 127u];
                khb[w & 127u] = wn[i] * 0.55f * v.kexv;
            } else
                khb[w & 127u] = 0.0f;
            y = at(ksb, w, dl);
            v.ksz += 0.62f * (y - v.ksz);
            o = lp1(&v.z[6], ex, g3) + ex * 0.25f + v.ksz * 0.9935f;
            v.kdc += 0.0016f * (o - v.kdc);
            ksb[w & 511u] = o - v.kdc;
            v.ksa *= off;
            h = th(y * 2.6f) * v.ksa;
            hkb[w & 511u] = h;
            c = h * 0.7f;
            hl = c + 0.6f * at(hkb, w, d3);
            hr = c + 0.6f * at(hkb, w, d4);
            d3 += s3;
            d4 += s4;
            xl[i] += hl * 0.50f;
            xr[i] += hr * 0.50f;
            ec[i] += (hl + hr) * 0.06f;
            rv[i] += (hl + hr) * 0.08f;
        }
    } else
        FOR
            hkb[(v.w + i) & 511u] = ksb[(v.w + i) & 511u] = 0.0f;
    memcpy(v.tap, tap, sizeof tap);
    v.w += n;
}

static void space(uint32_t n, uint32_t B, float sg)
{
    uint32_t i, j, c, d3 = v.len * 3u, d3b;
    float g3 = G(3000.0f), g26 = G(260.0f), dk = B ? 0.55f : 0.15f, fb = B ? 0.85f : 0.80f, dm = B ? 0.4f : 0.32f, rg = (B ? 0.75f : 0.8f) * sg, eg = 0.8f * sg;
    uint32_t a, b, base = 0;
    d3 = d3 > ECHO - 440u ? ECHO - 440u : d3;
    d3b = d3 + 430u;
    a = v.dw >= d3 ? v.dw - d3 : v.dw + ECHO - d3;
    b = v.dw >= d3b ? v.dw - d3b : v.dw + ECHO - d3b;
    FOR {                                /* the echo: three sixteenths, from side to side */
        float x = lp1(&v.z[14], (float)e0[a] * (1.0f / 16384.0f), g3), y = lp1(&v.z[15], (float)e1[b] * (1.0f / 16384.0f), g3), q = 1.0f - dk * du[i];
        x -= lp1(&v.z[16], x, g26);
        y -= lp1(&v.z[17], y, g26);
        e0[v.dw] = (int16_t)(th(ec[i] + y * 0.58f) * 16384.0f);
        e1[v.dw] = (int16_t)(th(x * 0.58f) * 16384.0f);
        v.dw = v.dw + 1u >= ECHO ? 0u : v.dw + 1u;
        a = a + 1u >= ECHO ? 0u : a + 1u;
        b = b + 1u >= ECHO ? 0u : b + 1u;
        xl[i] += x * eg * q;
        xr[i] += y * eg * q;
        rl[i] = rr[i] = 0.0f;
    }
    for (c = 0; c < 2u; c++) {           /* the room */
        float *o = c ? rr : rl, *x = c ? xr : xl;
        for (j = 0; j < 4u; j++) {
            uint32_t q = c * 4u + j, p = v.ci[q], len = CLN[q];
            float *m = room + base, z = v.z[24u + q];
            FOR {
                float y = m[p];
                o[i] += y;
                z += dm * (y - z);
                m[p] = rv[i] * 0.22f + z * fb + 1e-18f;
                if (++p >= len)
                    p = 0;
            }
            v.ci[q] = p;
            v.z[24u + q] = z;
            base += len;
        }
        for (j = 0; j < 2u; j++) {
            uint32_t q = c * 2u + j, p = v.ai[q], len = ALN[q];
            float *m = room + base;
            FOR {
                float s = o[i], y = m[p] - s * 0.5f;
                m[p] = s + m[p] * 0.5f;
                o[i] = y;
                if (++p >= len)
                    p = 0;
            }
            v.ai[q] = p;
            base += len;
        }
        FOR
            x[i] += o[i] * rg * (1.0f - dk * du[i]);
    }
}

static void desk(float *l, float *r, uint32_t n, uint32_t B, float drv)    /* riser, hiss, glue, tape, and the DJ's filter */
{
    uint32_t i, j;
    float upT = v.fl & UP ? v.sprog : 0.0f, top = G(B ? 12500.0f : 10500.0f), g14 = G(14.0f), hp = upT > 0.0f ? G(30.0f + 320.0f * upT * upT) : 0.0f, dg = (B ? 1.35f : 1.2f) * (1.0f + 0.4f * drv);
    float ug = 2.0f * fm_sin_turns(0.25f * fm_minf(500.0f + 6500.0f * v.up * v.up, 9000.0f) / SR), dj = ((float)par[P_DCUT] - 50.0f) * 0.02f, want;
    /* below the middle it closes from the top, above it from the bottom */
    want = fm_fabsf(dj) < 0.03f ? 0.0f : dj < 0.0f ? -G(fm_minf(16000.0f * fm_exp2f(dj * 6.8f), 16000.0f)) : G(25.0f * fm_exp2f(dj * 5.8f));
    FOR {
        float a = xl[i] + cen[i], b = xr[i] + cen[i], p, g;
        v.up += (upT - v.up) * 0.0005f;
        if (v.up > 1e-3f) {
            for (j = 0; j < 2u; j++) {
                v.uL += ug * v.uB;
                v.uB += ug * (wn[i] - v.uL - 0.3f * v.uB);
            }
            p = v.uB * v.up * v.up * 0.28f;
            a += p;
            b += p;
        }
        a += wn[i] * 0.0009f;
        b += wm[i] * 0.0009f;
        if (hp > 0.0f) {
            a -= lp1(&v.z[18], a, hp);
            b -= lp1(&v.z[19], b, hp);
        }
        p = fm_maxf(fm_fabsf(a), fm_fabsf(b));
        v.env += (p - v.env) * (p > v.env ? 0.004f : 0.00018f);
        g = v.env > 0.55f ? dg / (1.0f + (v.env - 0.55f) * 0.75f) : dg;
        a *= g;
        b *= g;
        a = th(a + 0.05f * a * a);
        b = th(b + 0.05f * b * b);
        a -= lp1(&v.z[20], a, g14);
        b -= lp1(&v.z[21], b, g14);
        a = lp1(&v.z[22], a, top);
        b = lp1(&v.z[23], b, top);
        v.djg += (want - v.djg) * 0.002f;
        if (v.djg < -1e-4f) {
            a = lp1(&v.dj2[0], lp1(&v.dj1[0], a, -v.djg), -v.djg);
            b = lp1(&v.dj2[1], lp1(&v.dj1[1], b, -v.djg), -v.djg);
        } else if (v.djg > 1e-4f) {
            a -= lp1(&v.dj1[0], a, v.djg);
            b -= lp1(&v.dj1[1], b, v.djg);
            a -= lp1(&v.dj2[0], a, v.djg);
            b -= lp1(&v.dj2[1], b, v.djg);
        } else {
            v.dj1[0] = v.dj2[0] = want < 0.0f ? a : 0.0f;
            v.dj1[1] = v.dj2[1] = want < 0.0f ? b : 0.0f;
        }
        l[i] = a;
        r[i] = b;
    }
}

int dreams_run(float *l, float *r, uint32_t n)
{
    uint32_t i, m, B;
    float lev = 0.0f;
    if (dr_run && !v.on) {               /* off it goes: another set each time */
        uint32_t k;
        rs = dr_seed * 2654435761u + 99u;
        rs = rs ? rs : 1u;
        for (k = 0; k < 40u; k++)
            rnd();
        v.on = 1;
        v.n_tr = 0;
        dr_next = dr_break = 0;
        record(1);
        v.bpm = t.bpm;
        v.left = 0;
        v.quiet = 0;
    } else if (!dr_run && v.on) {        /* it stops where it is, and the room rings on */
        v.on = 0;
        v.fl = 0;
        v.bgate = 0;
        v.mg = 0.0f;
        v.left = 0;
        dr_in_break = 0;
    }
    if (!v.on && v.quiet > 1400u) {
        memset(l, 0, n * sizeof *l);
        memset(r, 0, n * sizeof *r);
        return 0;
    }
    for (; n; n -= m, l += m, r += m) {
        float drv = (float)par[P_DDRIVE] * 0.01f, cutm = 1.0f, open;
        if (v.on && !v.left)
            step();
        m = v.on && v.left < n ? v.left : n;
        if (!v.len)
            v.len = 5000;
        B = (uint32_t)t.berlin;
        open = v.fl & UP ? 0.5f + 0.9f * v.sprog : 1.0f;
        for (i = 0; i < m; i++) {
            wn[i] = noise();
            wm[i] = noise();
            xl[i] = xr[i] = ec[i] = rv[i] = 0.0f;
        }
        drums(m, B);
        synths(m, B, cutm, drv, open);
        strings(m, B, cutm, open, (float)par[P_DRIFF] * 0.02f);
        space(m, B, (float)par[P_DSPACE] * 0.02f);
        desk(l, r, m, B, drv);
        if (v.on)
            v.left -= m;
        for (i = 0; i < m; i++)
            lev = fm_maxf(lev, fm_fabsf(l[i]));
    }
    v.quiet = v.on || lev > 0.003f ? 0u : v.quiet + 1u;
    return 1;
}
