/* SPDX-License-Identifier: MPL-2.0 */
/* The sound of FERNWEH: loops of different lengths that go round by themselves, what you play over them, a drummer, and
 * the long room they are all in. Everything here runs in the audio interrupt, 32 samples at a time. */
#ifdef PLAT_HOST
#include <string.h>
#else
void *memset(void *d, int c, unsigned n);
#endif
#include <stdint.h>
#include "plat.h"
#include "fastmath.h"
#include "eng.h"
#include "pcm.h"
#include "kit.h"

#define BK 32u
#define HOT PLAT_RAM_CODE __attribute__((noinline))      /* (out of the flash: the picture's code and ours would fight over its cache) */
#define AI inline __attribute__((always_inline))
volatile uint8_t par[NPAR];
volatile uint32_t eng_run, eng_kicks, seen[NSEEN], seen_w;
uint32_t pedal;
const int8_t HOME_ROOT[NHOME] = {3, 5, -5, -3, -2, 0, 2};        /* F G A B C D E, the white keys from the left */
static uint32_t rng = 0x1234567u, now;                           /* now: samples since the start, wraps */
static uint32_t rnd(void) { return rng = rng * 1664525u + 1013904223u; }
static inline float frand(void) { return (float)(int32_t)rnd() * (1.0f / 2147483648.0f); }
static inline float urand(void) { return 0.5f + 0.5f * frand(); }
static float hz(float n) { return 440.0f * fm_exp2f((n - 69.0f) / 12.0f); }
static float lp_of(float f) { return 1.0f - fm_exp2f(-9.0647203f * fm_minf(f, 19000.0f) / SR); }
static float fall(float tau) { return fm_exp2f(-1.442695f * (float)BK / (tau * SR)); }   /* e^(-block / tau) */
static inline float knob(uint32_t p) { return ((float)par[p] - 50.0f) * 0.02f; }         /* -1..1 */

/* ------------------------------------------------------------------ voices --- */
#define NP 12u                           /* Rhodes */
#define NS 7u                            /* organ, strings, voices, synth */
#define NG 5u                            /* guitar */
#define GL 1300u
typedef struct {                         /* a recording: its start, then a loop, let down as the instrument's own decay */
    uint8_t on, held, mine, fade;
    int16_t note, key;
    uint32_t age, done, ix, blk;
    const pcm_reg_t *r;
    float buf[35], fr, inc, l1, l2, lev, amp, env, pan, lp, lq, cut, pk;
} pv_t;
typedef struct { float ic1, ic2; } svf_t;
typedef struct {
    uint8_t on, held, mine, kind;
    int16_t note, key;
    uint32_t age, t, end;
    float ph[4], dt[4], lf[4], env, lev, amp, pan, f0, vel, cf;
    svf_t f[3];
} sv_t;
typedef struct {
    uint8_t on, held, mine;
    int16_t note;
    uint32_t age, n, w, left;
    float z[GL], y, a1, o1, c, k, amp, pan, lp, lp2, hp;
} gv_t;
static pv_t pv[NP] PLAT_POOL;
static sv_t sv[NS] PLAT_POOL;
static gv_t gv[NG] PLAT_POOL;
static uint32_t age;
static int32_t key;                      /* the key being played: its note may have been moved onto the scale */
static float bl[BK], br[BK], in_[BK], dr_[BK], ba_[BK], ec_[BK];  /* (in: what goes to the room) */
static float pl, pr;                     /* a stolen voice's last value, let down gently */

static HOT void pcm_block(pv_t *p)           /* the next 32 samples: 2 to 4 bits each, over one of 16 predictors */
{
    const pcm_reg_t *r = p->r;
    const uint8_t *d;
    float a1, a2, m, s1 = p->l1, s2 = p->l2;
    uint32_t i, bits, acc = 0, have = 0;
    p->buf[0] = p->buf[32];
    p->buf[1] = p->buf[33];
    p->buf[2] = p->buf[34];
    if (p->blk >= r->nb) {
        p->blk = r->lb;
        s1 = r->l1;
        s2 = r->l2;
    }
    bits = r->lay >> 4;
    d = PCM + r->off + p->blk++ * (1u + 4u * bits);
    a1 = PCM_CO[d[0] >> 4][0];
    a2 = PCM_CO[d[0] >> 4][1];
    m = (float)(1u << (d[0] & 15u));
    d++;
    for (i = 0; i < 32u; i++) {
        int32_t c;
        float x;
        if (have < bits)
            acc |= (uint32_t)*d++ << have, have += 8u;
        c = (int32_t)(acc & ((1u << bits) - 1u));
        acc >>= bits;
        have -= bits;
        if (c >> (bits - 1u))
            c -= 1 << bits;
        x = (a1 * s1 + a2 * s2) + (float)c * m;
        s2 = s1;
        s1 = x;
        p->buf[3u + i] = x;
    }
    p->l1 = s1;
    p->l2 = s2;
}
static float pcm_db(const pcm_reg_t *r, float t)
{
    static const float T[6] = {0.1f, 0.3f, 0.7f, 1.5f, 3.0f, 6.0f};
    uint32_t i = 1;
    float a, b;
    if (t <= T[0])
        return 0.0f;
    while (i < 5u && t > T[i])
        i++;
    a = i > 1u ? r->env[i - 2u] : 0.0f;
    b = r->env[i - 1u];
    return a + (b - a) * (t - T[i - 1u]) / (T[i] - T[i - 1u]);
}
static AI float th(float x)
{
    x = fm_clampf(x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
static AI float blep(float t, float dt)
{
    if (t < dt) {
        t = t / dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static void rhodes_on(int32_t n, float v, float pan, uint32_t mine)
{
    uint32_t i, best = 0;
    float s, bs = -1.0f, f = hz((float)n);
    int32_t lay = mine ? (v < 0.5f ? 0 : 1) : v < 0.7f ? 0 : 1;      /* soft: this machine never bangs */
    const pcm_reg_t *r = PCM_REG;
    pv_t *p;
    for (i = 0; i < NP; i++) {
        s = !pv[i].on ? 1e9f : (pv[i].held ? 0.0f : 1e6f) + (float)(age - pv[i].age);
        if (s > bs)
            bs = s, best = i;
    }
    p = &pv[best];
    if (p->on)
        pl += p->lp * (1.0f - p->pan), pr += p->lp * (1.0f + p->pan);
    for (bs = 1e9f, i = 0; i < PCM_N; i++) {
        const pcm_reg_t *q = &PCM_REG[i];
        s = fm_fabsf(12.0f * fm_log2f(f * q->k * (SR * q->isr))) + 3.1f * fm_fabsf((float)(lay - (int32_t)(q->lay & 15u)));
        if (s < bs)
            bs = s, r = q;
    }
    p->r = r;
    p->note = (int16_t)n;
    p->key = (int16_t)key;
    p->inc = f * r->k;
    p->fr = p->l1 = p->l2 = p->lp = p->lq = 0.0f;
    p->ix = p->blk = p->done = 0;
    for (i = 0; i < 35u; i++)
        p->buf[i] = 0.0f;
    PLAT_FAR(pcm_block)(p);
    p->amp = v * 0.42f * (n > 76 ? 1.5f : n > 62 ? 1.25f : 0.85f) * r->gain * 1.85f / 32768.0f;
    p->env = 1.0f;
    p->lev = p->amp;
    p->pan = (pan * 2.0f - 1.0f) * 0.8f;
    p->cut = mine ? 5200.0f : 3800.0f;
    p->held = p->mine = (uint8_t)mine;
    p->fade = 0;
    p->age = ++age;
    p->on = 1;
}
static HOT void rhodes_mix(pv_t *p, float lv, float dl, float c)
{
    float pk = 0.0f, fr = p->fr, inc = p->inc, lp = p->lp, lq = p->lq, l = 1.0f - p->pan, r = 1.0f + p->pan;
    uint32_t i, ix = p->ix;
    for (i = 0; i < BK; i++) {
        const float *b = p->buf + ix;
        float b0 = b[0], b1 = b[1], b2 = b[2], b3 = b[3], d = b1 - b2, d1 = 0.5f * (b2 - b0), d3 = 0.5f * (b3 - b0) + 1.5f * d;
        float d2 = -d - d1 - d3, y;
        lv += dl;
        y = (((d3 * fr + d2) * fr + d1) * fr + b1) * lv;
        lq += (y - lq) * c;
        lp += (lq - lp) * c;
        bl[i] += lp * l;
        br[i] += lp * r;
        y = lp < 0.0f ? -lp : lp;
        pk = y > pk ? y : pk;
        for (fr += inc; fr >= 1.0f; fr -= 1.0f) {
            p->done++;
            if (++ix >= 32u) {
                ix = 0;
                pcm_block(p);
            }
        }
    }
    p->pk = pk;
    p->lev = lv;
    p->fr = fr;
    p->lp = lp;
    p->lq = lq;
    p->ix = ix;
}
static void rhodes_run(pv_t *p)
{
    float t = (float)p->done * p->r->isr, lev, lv = p->lev;
    if (p->mine && !p->held && !pedal)   /* let go: a long, soft damper */
        p->env *= fall(0.9f);
    else if (t > 14.0f)                  /* a low note would ring for a minute */
        p->env *= fall(5.0f);
    lev = fm_db2lin(pcm_db(p->r, t)) * p->amp * p->env;
    if (!p->done)
        lv = lev;
    PLAT_FAR(rhodes_mix)(p, lv, (lev - lv) * (1.0f / (float)BK), lp_of(p->cut * fm_exp2f(knob(P_LIGHT) * 1.9f)));
    if (t > 0.3f && p->pk < 2e-5f)
        p->on = 0;
}

static const struct { float a, r, g, d; } SUS[NINST] = {{0, 0, 0, 0}, {.05f, .5f, .10f, 4.5f}, {.7f, 2.2f, .060f, 6}, {1.1f, 2.6f, .2f, 6.5f}, {0, 0, 0, 0}, {.012f, .7f, .078f, 1.1f}};
static void sus_on(uint32_t kind, int32_t n, float v, float pan, uint32_t mine)
{
    static const float DET[NINST][4] = {{0}, {0, 4, 0, 0}, {-9, 2, 10, 5}, {-11, -3, 5, 12}, {0}, {-4, 5, 0, 0}};
    uint32_t i, best = 0;
    float s, bs = -1.0f;
    sv_t *p;
    for (i = 0; i < NS; i++) {
        s = !sv[i].on ? 1e9f : sv[i].held ? 1e-3f * (float)(age - sv[i].age) : 1e4f + (1.0f - sv[i].env) * 1e3f;
        if (s > bs)
            bs = s, best = i;
    }
    p = &sv[best];
    if (p->on)
        pl += p->lev * (1.0f - p->pan), pr += p->lev * (1.0f + p->pan);
    memset(p, 0, sizeof *p);
    p->kind = (uint8_t)kind;
    p->note = (int16_t)n;
    p->key = (int16_t)key;
    p->f0 = hz((float)n);
    p->vel = v;
    p->amp = SUS[kind].g * v * (mine ? 1.15f : 1.0f) * 0.68f;
    p->pan = (pan * 2.0f - 1.0f) * 0.6f;
    for (i = 0; i < 4u; i++) {
        p->dt[i] = p->f0 * (((kind == I_STRINGS && i == 3u) || (kind == I_ORGAN && i == 1u)) ? 2.0f : 1.0f) * fm_exp2f(DET[kind][i] / 1200.0f) / SR;
        p->ph[i] = urand();
        p->lf[i] = urand();
    }
    p->end = mine ? 20u * 44100u : (uint32_t)(SUS[kind].d * (0.8f + 0.5f * urand()) * SR);
    p->held = 1;
    p->mine = (uint8_t)mine;
    p->cf = 300.0f + p->f0;
    p->age = ++age;
    p->on = 1;
}
typedef struct { float a1, a2, a3, k; } svc_t;
static svc_t svc(float f, float q)
{
    svc_t c;
    float g = fm_tanf(3.1415927f * fm_clampf(f, 20.0f, 15000.0f) / SR);
    c.k = 1.0f / q;
    c.a1 = 1.0f / (1.0f + g * (g + c.k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}
static inline float svl(svf_t *s, const svc_t *c, float x, float *bp)
{
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    *bp = v1;
    return v2;
}
static HOT float saws(float *x, float ph, float dt, float w)
{
    uint32_t i;
    for (i = 0; i < BK; i++) {
        x[i] += w * (2.0f * ph - 1.0f - blep(ph, dt));
        ph += dt;
        ph -= ph >= 1.0f ? 1.0f : 0.0f;
    }
    return ph;
}
static void sus_run(sv_t *p)
{
    static const float LFO[NINST][4] = {{0}, {5.9f, 5.9f}, {.51f, .63f, .57f, .6f}, {4.6f, 4.95f, 5.3f, 5.65f}, {0}, {0}};
    static const float DEP[NINST] = {0, 9, 6, 11, 0, 0};
    float x[BK], tone = fm_exp2f(knob(P_LIGHT) * 1.9f), t = (float)p->t / SR, e0 = p->env, e1, g, l = 1.0f - p->pan, r = 1.0f + p->pan, y = 0.0f, bp;
    uint32_t i, k, no = p->kind == I_ORGAN || p->kind == I_SYNTH ? 2u : 4u;
    svf_t f0 = p->f[0], f1 = p->f[1], f2 = p->f[2];
    svc_t c0, c1, c2;
    if (p->held && p->t >= p->end)
        p->held = 0;
    if (p->held || (p->mine && pedal && p->t < 40u * 44100u))
        e1 = fm_minf(e0 + (float)BK / (SUS[p->kind].a * SR), 1.0f);
    else
        e1 = e0 * fall(SUS[p->kind].r * 0.4f);
    for (i = 0; i < BK; i++)
        x[i] = 0.0f;
    for (k = 0; k < no; k++) {
        float ph = p->ph[k], dt = p->dt[k], w = k == 3u && p->kind == I_STRINGS ? 0.4f : 1.0f;
        if (DEP[p->kind] != 0.0f) {
            p->lf[k] += LFO[p->kind][k] * (float)BK / SR;
            p->lf[k] -= p->lf[k] >= 1.0f ? 1.0f : 0.0f;
            dt *= 1.0f + 5.78e-4f * DEP[p->kind] * fm_sin_turns(p->lf[k]);
        }
        if (p->kind == I_ORGAN) {
            w = k ? 0.35f : 1.0f;
            for (i = 0; i < BK; i++) {
                float q = ph * 512.0f;
                uint32_t j = (uint32_t)q;
                x[i] += w * (ORGT[j] + (ORGT[j + 1u] - ORGT[j]) * (q - (float)j));
                ph += dt;
                ph -= ph >= 1.0f ? 1.0f : 0.0f;
            }
        } else if (p->kind == I_SYNTH && k) {
            for (i = 0; i < BK; i++) {
                float h = ph + 0.5f;
                h -= h >= 1.0f ? 1.0f : 0.0f;
                x[i] += 0.5f * ((ph < 0.5f ? 1.0f : -1.0f) + blep(ph, dt) - blep(h, dt));
                ph += dt;
                ph -= ph >= 1.0f ? 1.0f : 0.0f;
            }
        } else
            ph = PLAT_FAR(saws)(x, ph, dt, w);
        p->ph[k] = ph;
    }
    g = e0 * p->amp;
    bp = (e1 * p->amp - g) / (float)BK;
    e0 = bp;                             /* (the gain's step) */
    switch (p->kind) {
    case I_ORGAN:
        c0 = svc((900.0f + 560.0f * fm_minf(t, 2.5f)) * tone, 1.25f);
        for (i = 0; i < BK; i++) {
            y = svl(&f0, &c0, x[i], &bp) * (g += e0);
            bl[i] += y * l;
            br[i] += y * r;
        }
        break;
    case I_STRINGS:
        c0 = svc(3100.0f * tone, 0.8f);
        c1 = svc(260.0f, 0.8f);
        for (i = 0; i < BK; i++) {
            float q = svl(&f0, &c0, x[i], &bp), lo = svl(&f1, &c1, q, &bp);
            y = (q - lo - c1.k * bp) * (g += e0);
            bl[i] += y * l;
            br[i] += y * r;
        }
        break;
    case I_VOICES:
        c0 = svc(460.0f * (0.7f + 0.3f * tone), 7.0f);
        c1 = svc(950.0f * (0.7f + 0.3f * tone), 9.0f);
        c2 = svc(2600.0f, 12.0f);
        for (i = 0; i < BK; i++) {
            float a, b, c;
            svl(&f0, &c0, x[i], &a);
            svl(&f1, &c1, x[i], &b);
            svl(&f2, &c2, x[i], &c);
            y = 0.6f * (a * c0.k + b * c1.k * 0.6f + c * c2.k * 0.28f) * (g += e0);
            bl[i] += y * l;
            br[i] += y * r;
        }
        break;
    default: {
        float want = t < 0.03f ? 800.0f + p->f0 * 3.5f * p->vel : 350.0f + p->f0;
        p->cf += (want - p->cf) * (t < 0.03f ? 0.12f : 1.0f - fall(0.35f));
        c0 = svc(p->cf * tone, 2.2f);
        for (i = 0; i < BK; i++) {
            y = svl(&f0, &c0, x[i], &bp) * (g += e0);
            bl[i] += y * l;
            br[i] += y * r;
            ec_[i] += y;
        }
    }
    }
    p->f[0] = f0;
    p->f[1] = f1;
    p->f[2] = f2;
    p->lev = y;
    p->env = e1;
    p->t += BK;
    if (!p->held && e1 < 0.0008f)
        p->on = 0;
}

static void gtr_on(int32_t n, float v, float pan, uint32_t mine)
{
    uint32_t i, best = 0, q;
    float s, bs = -1.0f, P, fr, l = 0.0f;
    gv_t *p;
    while (n < 40)
        n += 12;
    for (i = 0; i < NG; i++) {
        s = !gv[i].on ? 1e9f : (gv[i].note == n ? 1e8f : 0.0f) + (float)(age - gv[i].age);
        if (s > bs)
            bs = s, best = i;
    }
    p = &gv[best];
    if (p->on)
        pl += p->lp2 * (1.0f - p->pan), pr += p->lp2 * (1.0f + p->pan);
    P = SR / hz((float)n);
    q = (uint32_t)(P - 0.6f);
    for (i = 0; i < q; i++) {
        uint32_t b = q / 5u;
        l += (frand() - l) * 0.45f;
        p->z[i] = l - (i > b ? p->z[i - b] * 0.5f : 0.0f);
    }
    fr = P - (float)q - 0.5f;
    p->c = (1.0f - fr) / (1.0f + fr);
    p->k = 0.9992f - 0.0011f * fm_maxf(0.0f, (float)(n - 50)) / 30.0f;
    p->n = q;
    p->w = 0;
    p->y = p->a1 = p->o1 = p->lp = p->lp2 = p->hp = 0.0f;
    p->note = (int16_t)n;
    p->amp = v * 0.17f;
    p->pan = (pan * 2.0f - 1.0f) * 0.8f;
    p->left = 6u * 44100u;
    p->held = p->mine = (uint8_t)mine;
    p->age = ++age;
    p->on = 1;
}
static void gtr_run(gv_t *p)
{
    float c = lp_of(2600.0f * fm_exp2f(knob(P_LIGHT) * 1.6f)), l = 1.0f - p->pan, r = 1.0f + p->pan, g = p->amp * fm_minf(1.0f, (float)p->left / 8000.0f);
    uint32_t i, w = p->w, n = p->n;
    float y = p->y, a1 = p->a1, o1 = p->o1, lp = p->lp, l2 = p->lp2, hp = p->hp;
    for (i = 0; i < BK; i++) {
        float v = p->z[w], m = (v + y) * 0.5f * p->k, o = p->c * (m - o1) + a1;
        y = v;
        a1 = m;
        o1 = o;
        p->z[w] = o;
        if (++w >= n)
            w = 0;
        lp += (th(v * 3.2f) - lp) * c;
        hp += (lp - hp) * 0.0211f;
        l2 = (lp - hp) * g;
        bl[i] += l2 * l;
        br[i] += l2 * r;
        ec_[i] += l2;
    }
    p->y = y;
    p->a1 = a1;
    p->o1 = o1;
    p->lp = lp;
    p->lp2 = l2;
    p->hp = hp;
    p->w = w;
    if (p->left <= BK)
        p->on = 0;
    p->left -= BK;
}

static void sound(uint32_t inst, int32_t n, float v, float pan, uint32_t mine)
{
    if (inst == I_RHODES)
        rhodes_on(n, v, pan, mine);
    else if (inst == I_GUITAR)
        gtr_on(n, v, pan, mine);
    else
        sus_on(inst, n, v, pan, mine);
    seen[seen_w % NSEEN] = (uint32_t)n | (uint32_t)(v * 127.0f) << 8 | mine << 16;
    __asm__ volatile("" ::: "memory");
    seen_w++;
}

/* ------------------------------------------------- the loops and the drummer --- */
static const struct { float per, start, pan; uint8_t n; struct { float d; uint8_t note; float v; } e[4]; } LP[6] = {
    {19.1f, .3f, .42f, 2, {{0, 50, .8f}, {.05f, 57, .6f}}},
    {23.9f, 5.5f, .62f, 2, {{0, 65, .6f}, {1.4f, 64, .6f}}},
    {16.3f, 2.6f, .30f, 1, {{0, 69, .45f}}},
    {28.7f, 12.5f, .70f, 3, {{0, 72, .5f}, {1.1f, 69, .45f}, {2.6f, 67, .5f}}},
    {34.1f, 8.2f, .50f, 4, {{0, 62, .55f}, {.06f, 65, .45f}, {.12f, 69, .4f}, {.18f, 76, .35f}}},
    {13.3f, 16.0f, .20f, 1, {{0, 81, .3f}}},
};
#define NQ 48u
static struct { uint32_t at; int16_t note; uint8_t used, inst, back; float v, pan; } q[NQ];   /* notes to come */
static struct {
    uint32_t next[6], was, bn, beat, step_at;
    float dg, bg, drone;                 /* the drums', the bass's and the drone's fades */
} seqr;
static uint32_t smp(float s) { return (uint32_t)(s * SR); }
static int32_t due(uint32_t t) { return (int32_t)(now - t) >= 0; }
static void later(uint32_t at, int32_t note, float v, float pan, uint32_t inst, uint32_t back)
{
    uint32_t i;
    for (i = 0; i < NQ; i++)
        if (!q[i].used) {
            q[i].at = at;
            q[i].note = (int16_t)note;
            q[i].v = v;
            q[i].pan = pan;
            q[i].inst = (uint8_t)inst;
            q[i].back = (uint8_t)back;
            q[i].used = 1;
            return;
        }
}
static int32_t root(void) { return HOME_ROOT[par[P_HOME] % NHOME]; }
static int32_t snap(int32_t n)           /* onto D minor without its sixth, moved home */
{
    static const int8_t TO[12] = {0, -1, 0, 0, -1, 0, -1, 0, -1, 1, 0, -1};
    return n + TO[(uint32_t)(n - 62 - root() + 120) % 12u];
}
uint32_t eng_bpm(void)
{
    uint32_t b = par[P_DRUM] ? par[P_DRUM] : seqr.beat;
    return (b == D_KOSMISCHE ? 92u : 124u) * (150u + par[P_TEMPO]) / 200u;    /* three quarters .. a quarter more */
}
static float s16(void) { return SR * 15.0f / (float)eng_bpm(); }

static struct { uint8_t on, k; float pos, inc, l, r; } dv[10];
static void hit(uint32_t k, float v, float pan, float rate)
{
    uint32_t i, b = 0;
    float m = -1.0f;
    for (i = 0; i < 10u; i++) {
        float s = !dv[i].on ? 1e9f : dv[i].pos;
        if (s > m)
            m = s, b = i;
    }
    dv[b].on = 1;
    dv[b].k = (uint8_t)k;
    dv[b].pos = 0.0f;
    dv[b].inc = KIT[k].inc * rate;
    v *= 0.62f * 0.85f / 32768.0f;
    dv[b].l = v * (1.0f - pan);
    dv[b].r = v * (1.0f + pan);
    if (k == K_KICK)
        eng_kicks++;
}
static struct { uint32_t left, len, t; float ph, dt, v, c, env; svf_t f; } bs;
static void bass(int32_t n, float d, float v)
{
    bs.dt = hz((float)n) / SR;
    bs.len = bs.left = (uint32_t)d;
    bs.t = 0;
    bs.v = v * 0.72f * 1.1f;
}
static struct { float ph, ph2, dt, v, c, env, pan; uint32_t t; svf_t f; } sq;
static void kraut(void)                  /* a sixteenth */
{
    static const uint8_t SQ[16] = {0, 12, 7, 10, 0, 15, 12, 7, 0, 12, 10, 7, 3, 10, 7, 12};
    uint32_t s = seqr.bn % 16u, bar = seqr.bn >> 4;
    int32_t r38 = 38 + root();
    float S = s16(), hum = 0.90f + 0.16f * urand();
    if (seqr.beat == D_MOTORIK) {
        uint32_t fill = bar % 16u == 15u && s >= 8u;
        if ((((1u << s) & (1u << 0 | 1u << 2 | 1u << 6 | 1u << 8 | 1u << 10)) && !fill) || (s == 14u && bar % 4u == 3u))
            hit(K_KICK, (s % 8u == 0 ? .72f : .55f) * hum, 0, 1);
        if ((s == 4u || s == 12u) && !fill)
            hit(K_SNARE, .70f * hum, .05f, 1);
        if (fill)
            hit(s % 4u < 2u ? K_SNARE : s < 12u ? K_HIGH : K_MID, (.28f + .03f * (float)(s - 8u)) * hum, ((float)s - 12.0f) * .07f, 1);
        if (!(s & 1u))
            hit(s == 14u && bar % 2u ? K_OPEN : K_HAT, (s % 4u == 0 ? .46f : .32f) * hum, .28f, 1);
        else if (urand() < .10f)
            hit(K_HAT, .08f, .28f, 1);
        if (s == 0 && bar % 16u == 0)
            hit(K_CRASH, .30f, -.3f, 1);
        if (!(s & 1u) && par[P_BASS]) {
            uint32_t b = bar % 8u;
            bass(r38 + (s == 14u ? (bar & 1u ? -2 : 0) : s == 6u && bar % 4u == 2u ? 12 : 0) + (b == 6u ? -4 : b == 7u ? -2 : 0), S * 1.7f, .20f * hum);
        }
    } else {
        float n = (float)seqr.bn, sw = 480.0f + 420.0f * fm_sinf(n * .021f) + 260.0f * fm_sinf(n * .0083f + 2.0f);
        if (s == 0 || s == 10u)
            hit(K_KICK, .74f * hum, 0, 1);
        if (s == 4u || s == 12u)
            hit(K_SNARE, .16f * hum, 0, 1);
        if (s == 3u || s == 14u)
            hit(K_MID, .42f * hum, s == 3u ? .3f : .2f, 1);
        if (s == 6u || s == 7u)
            hit(K_LOW, .42f * hum, -.3f, 1);
        if (s == 11u)
            hit(K_HIGH, .42f * hum, .4f, 1);
        if (!(s & 3u))
            hit(K_HAT, .13f * hum, .3f, 1);
        if (s == 0 && bar % 8u == 0)
            hit(K_CRASH, .18f, -.3f, 1);
        if (par[P_BASS]) {
            sq.dt = hz((float)(r38 + 12 + SQ[(s + (bar % 8u > 5u ? 4u : 0)) & 15u] + (urand() < .04f ? 12 : 0))) / SR;
            sq.v = (s % 4u == 0 ? .085f : .060f) * 1.2f;
            sq.c = fm_maxf(190.0f, sw) * fm_exp2f(knob(P_LIGHT) * 1.2f);
            sq.pan = fm_sinf(n * .11f) * .45f;
            sq.t = 0;
            if (s == 0 || s == 8u)
                bass(r38, S * 5.0f, .17f);
        }
    }
    seqr.bn++;
    seqr.step_at += (uint32_t)S;
}
static void clockwork(void)              /* once a block */
{
    uint32_t i, k, want = par[P_DRUM];
    if (eng_run && !seqr.was) {          /* PLAY */
        for (i = 0; i < 6u; i++)
            seqr.next[i] = now + smp(LP[i].start);
        seqr.beat = 0;
    }
    if (!eng_run && seqr.was)
        for (i = 0; i < NQ; i++)
            q[i].used = 0;
    seqr.was = eng_run;
    if (!eng_run)
        want = 0;
    /* the drummer comes and goes gradually; from one beat to the other he waits for the bar */
    if (want && !seqr.beat) {
        seqr.beat = want;
        seqr.bn = 0;
        seqr.step_at = now + smp(.25f);
        seqr.dg = seqr.bg = 0.0f;
    } else if (want && want != seqr.beat && seqr.bn % 16u == 0) {
        seqr.beat = want;
        seqr.bn = 0;
    }
    seqr.dg += ((want ? 1.0f : 0.0f) - seqr.dg) * (1.0f - fall(want ? 1.6f : .8f));
    seqr.bg += ((want ? 1.0f : 0.0f) - seqr.bg) * (1.0f - fall(want ? 2.4f : .9f));
    if (!want && seqr.dg < 0.01f)
        seqr.beat = 0;
    seqr.drone += ((eng_run ? 1.0f : 0.0f) - seqr.drone) * (1.0f - fall(eng_run ? 3.0f : 2.0f));
    if (seqr.beat && due(seqr.step_at))
        kraut();
    if (eng_run)
        for (i = 0; i < 6u; i++)
            if (due(seqr.next[i])) {
                uint32_t ins = par[P_INST], b = seqr.next[i], e8 = (uint32_t)(2.0f * s16()), w;
                float dens = knob(P_NOTES);
                w = ins && i % 2u == (ins == I_GUITAR ? 0u : 1u) ? ins : (ins == I_ORGAN || ins == I_STRINGS) && i == 4u ? ins : I_RHODES;
                if (seqr.beat)           /* with the drums, on the next eighth */
                    b = seqr.step_at + (seqr.bn & 1u ? e8 / 2u : 0u);
                if (dens >= 0.0f || urand() > -dens * 0.9f)
                    for (k = 0; k < LP[i].n; k++) {
                        float d = LP[i].e[k].d;
                        uint32_t dd = smp(d);
                        if (seqr.beat && d > .3f)
                            dd = (dd + e8 / 2u) / e8 * e8;
                        later(b + dd, LP[i].e[k].note + root(), LP[i].e[k].v, LP[i].pan, w, 0);
                    }
                if (dens > 0.0f && urand() < dens) {     /* more notes: an answer halfway, higher or lower */
                    uint32_t at = b + smp(LP[i].per * (.35f + .3f * urand()));
                    if (seqr.beat)
                        at = b + (at - b) / e8 * e8;
                    for (k = 0; k < LP[i].n; k++)
                        later(at + k * (seqr.beat ? e8 : smp(.7f)), snap(LP[i].e[k].note + root() + (i == 5u ? -5 : 7)), LP[i].e[k].v * .8f, 1.0f - LP[i].pan, w, 0);
                }
                seqr.next[i] += smp(LP[i].per);
            }
    for (i = 0; i < NQ; i++)
        if (q[i].used && due(q[i].at)) {
            q[i].used = 0;
            sound(q[i].inst, q[i].note, q[i].v, q[i].pan, 0);
            if (q[i].back && q[i].v > .16f)
                later(q[i].at + smp(11.7f), q[i].note, q[i].v * .55f, .3f + .4f * urand(), q[i].inst, 1);
        }
}
void eng_on(int32_t note, uint32_t vel127)
{
    int32_t n = snap(note);
    float v = .35f + .62f * (float)vel127 / 127.0f;
    eng_off(note);
    key = note;
    sound(par[P_INST], n, v, .5f, 1);
    if (eng_run && par[P_BACK])
        later(now + smp(11.7f), n, v * .47f, .3f + .4f * urand(), par[P_INST], 1);
}
void eng_off(int32_t note)
{
    uint32_t i;
    for (i = 0; i < NP; i++)
        if (pv[i].mine && pv[i].held && pv[i].key == note)
            pv[i].held = 0;
    for (i = 0; i < NS; i++)
        if (sv[i].mine && sv[i].held && sv[i].key == note)
            sv[i].held = 0;
}
void eng_pedal(uint32_t on) { pedal = on; }
void eng_alloff(void)
{
    uint32_t i;
    for (i = 0; i < NP; i++)
        pv[i].held = 0;
    for (i = 0; i < NS; i++)
        sv[i].held = 0;
    pedal = 0;
}

/* -------------------------------------------------------------------- the room --- */
/* All of it at half the rate: it is dark in there, and everything lasts twice as long for the same memory */
#define E1 15000u                        /* .68 s */
#define E2 20728u                        /* .94 s */
#define KE 15000u                        /* the other echo, in time with the drums: three sixteenths */
#define FD 20480u
static int16_t e1[E1] PLAT_POOL, e2[E2] PLAT_POOL, k1[KE] PLAT_POOL, k2[KE] PLAT_POOL;
static float fdn[FD] PLAT_POOL, tap[2][1024] PLAT_POOL;
static const uint16_t FL[8] = {1693, 1999, 2203, 2423, 2657, 2843, 3067, 3323};
static const uint16_t AP[2] = {113, 281};
static float apb[2][512] PLAT_POOL;
static struct {
    uint32_t w1, w2, kw, fw[8], aw, tw;
    float lp1, lp2, kf, fl[8], hpl, ol, or_, hold, wl, wr;
    float t1, t2, t3, topl, topr, env, dcx[2], dcy[2], master, kd, wet, echo, tape, dl, dr;
    float dp[6], df[3], da[3];
} fx;
static AI float i16(float x) { x *= 24000.0f; return x < -32700.0f ? -32700.0f : x > 32700.0f ? 32700.0f : x; }
#define UN (1.0f / 24000.0f)
static HOT void room_run(float *l, float *r, float g, uint32_t d)
{
    uint32_t i, k;
    float ew = 0.3f * (0.4f + 0.6f * fx.wet), wet = 0.20f * fx.wet;
    for (i = 0; i < BK; i += 2u) {
        float x = (in_[i] + in_[i + 1u]) * 0.5f, e = (ec_[i] + ec_[i + 1u]) * 0.5f * 0.55f, a, b, c, kl, kr, rv, o[8], s, L, R;
        /* the first echo: left, then right, round again */
        fx.lp1 += (x + 0.4f * (float)e2[fx.w2] * UN - fx.lp1) * 0.35f;
        a = (float)e1[fx.w1] * UN;
        b = (float)e2[fx.w2] * UN;
        e1[fx.w1] = (int16_t)i16(fx.lp1);
        e2[fx.w2] = (int16_t)i16(a);
        fx.w1 = fx.w1 + 1u >= E1 ? 0u : fx.w1 + 1u;
        fx.w2 = fx.w2 + 1u >= E2 ? 0u : fx.w2 + 1u;
        /* the second */
        k = fx.kw >= d ? fx.kw - d : fx.kw + KE - d;
        kl = (float)k1[k] * UN;
        kr = (float)k2[k] * UN;
        fx.kf += (e + 0.5f * kr - fx.kf) * 0.46f;
        k1[fx.kw] = (int16_t)i16(fx.kf);
        k2[fx.kw] = (int16_t)i16(kl);
        fx.kw = fx.kw + 1u >= KE ? 0u : fx.kw + 1u;
        /* the reverb: eight lines that feed each other, each darker every time round */
        rv = x + (a + b) * 0.3f + (kl + kr) * 0.12f;
        for (k = 0; k < 2u; k++) {
            float z = apb[k][(fx.aw - AP[k]) & 511u], v = rv + 0.6f * z;
            apb[k][fx.aw & 511u] = v;
            rv = z - 0.6f * v;
        }
        fx.aw++;
        {
            float *p = fdn;
            s = 0.0f;
            for (k = 0; k < 8u; k++) {
                fx.fl[k] += (p[fx.fw[k]] - fx.fl[k]) * 0.46f;
                o[k] = fx.fl[k] * g;
                s += o[k];
                p += FL[k];
            }
            s *= 0.25f;
            p = fdn;
            for (k = 0; k < 8u; k++) {   /* (a householder mix) */
                p[fx.fw[k]] = (k & 1u ? -rv : rv) + o[k] - s;
                fx.fw[k] = fx.fw[k] + 1u >= FL[k] ? 0u : fx.fw[k] + 1u;
                p += FL[k];
            }
        }
        L = o[0] + o[2] - o[4] + o[6];
        R = o[1] - o[3] + o[5] + o[7];
        c = (L + R) * 0.5f;
        fx.hpl += (c - fx.hpl) * 0.022f;                         /* no mud */
        L = (L - fx.hpl) * wet;
        R = (R - fx.hpl) * wet;
        L += (a * 1.25f + b * 0.55f) * ew + (kl * 1.2f + kr * 0.6f) * 0.8f;
        R += (b * 1.25f + a * 0.55f) * ew + (kr * 1.2f + kl * 0.6f) * 0.8f;
        l[i] += 0.5f * (fx.wl + L);
        r[i] += 0.5f * (fx.wr + R);
        l[i + 1u] += L;
        r[i + 1u] += R;
        fx.wl = L;
        fx.wr = R;
    }
}
static void room(float *l, float *r)     /* in_: what it hears; ec_: the other echo; adds to l and r */
{
    float T = 9.5f * fm_exp2f(knob(P_SPACE) * 0.9f);
    fx.wet += (par[P_SPACE] * 0.02f - fx.wet) * 0.01f;
    fx.kd += (fm_minf(s16() * 1.5f, (float)KE - 2.0f) - fx.kd) * 0.004f;     /* (three sixteenths at half the rate) */
    PLAT_FAR(room_run)(l, r, fm_exp2f(-9.9657843f * 2526.0f / (T * 22050.0f)), (uint32_t)fx.kd);
}
static HOT float strike(float *l, float *r, const int16_t *d, float p, float n, float inc, float gl, float gr)
{
    uint32_t i, j;
    for (i = 0; i < BK && p < n; i++, p += inc) {
        float y;
        j = (uint32_t)p;
        y = (float)d[j] + (float)(d[j + 1u] - d[j]) * (p - (float)j);
        l[i] += y * gl;
        r[i] += y * gr;
    }
    return p;
}
static void drums(float *l, float *r)
{
    uint32_t i, k;
    float g = seqr.dg * (float)par[P_LEVEL] * 0.02f, s[2][BK], bg = seqr.bg * (0.3f + (float)par[P_LEVEL] * 0.014f);
    for (i = 0; i < BK; i++)
        s[0][i] = s[1][i] = 0.0f;
    for (k = 0; k < 10u; k++)
        if (dv[k].on) {
            float n = (float)KIT[dv[k].k].n - 2.0f;
            dv[k].pos = PLAT_FAR(strike)(s[0], s[1], KITD + KIT[dv[k].k].off, dv[k].pos, n, dv[k].inc, dv[k].l, dv[k].r);
            dv[k].on = dv[k].pos < n;
        }
    for (i = 0; i < BK; i++) {
        float a = s[0][i] * g, b = s[1][i] * g;
        l[i] += a;
        r[i] += b;
        in_[i] += (a + b) * 0.07f;
    }
    if (bs.left) {
        float u = 1.0f - (float)bs.left / (float)bs.len;
        svc_t c = svc(820.0f * fm_exp2f(-2.11f * fm_minf(u / 0.9f, 1.0f)), 1.45f);
        for (i = 0; i < BK; i++) {
            float w = u < 0.7f ? 1.0f : fm_maxf(0.0f, (1.0f - u) / 0.3f), y, bp;
            bs.env += (w * bs.v - bs.env) * 0.008f;
            y = (svl(&bs.f, &c, 2.0f * bs.ph - 1.0f - blep(bs.ph, bs.dt), &bp) + fm_sin_turns(bs.ph)) * bs.env * bg;
            bs.ph += bs.dt;
            bs.ph -= bs.ph >= 1.0f ? 1.0f : 0.0f;
            l[i] += y;
            r[i] += y;
            in_[i] += y * 0.07f;
        }
        bs.left = bs.left > BK ? bs.left - BK : 0u;
    }
    if (sq.v > 0.0f) {
        float t = (float)sq.t / SR, w = t < .05f ? sq.v : sq.v * fm_exp2f((t - .05f) * -26.2f);
        svc_t c = svc(sq.c * 2.6f * fm_exp2f(-14.0f * fm_minf(t, .16f)), 2.5f);
        for (i = 0; i < BK; i++) {
            float y, bp, h = sq.ph2 + 0.5f;
            h -= h >= 1.0f ? 1.0f : 0.0f;
            sq.env += (w - sq.env) * 0.01f;
            y = 2.0f * sq.ph - 1.0f - blep(sq.ph, sq.dt) + (sq.ph2 < 0.5f ? 1.0f : -1.0f) + blep(sq.ph2, sq.dt) - blep(h, sq.dt);
            y = svl(&sq.f, &c, y, &bp) * sq.env * bg;
            sq.ph += sq.dt;
            sq.ph -= sq.ph >= 1.0f ? 1.0f : 0.0f;
            sq.ph2 += sq.dt * 1.00405f;
            sq.ph2 -= sq.ph2 >= 1.0f ? 1.0f : 0.0f;
            l[i] += y * (1.0f - sq.pan) * 0.85f;
            r[i] += y * (1.0f + sq.pan) * 0.85f;
            ec_[i] += y;
            in_[i] += y * 0.1f;
        }
        sq.t += BK;
        if (t > .6f)
            sq.v = 0.0f;
    }
}
static float cos1(float a) { a += 0.25f; return fm_sin_turns(a - fm_floorf(a)); }
static HOT void arrows(float *l, float *r, float s, float c, float ds, float dc)     /* a sine, from its angle and its step */
{
    uint32_t i;
    for (i = 0; i < BK; i++) {
        float q = c * dc - s * ds;
        l[i] += s;
        r[i] += s;
        s = s * dc + c * ds;
        c = q;
    }
}
static void drone(float *l, float *r)
{
    static const uint8_t N[3] = {38, 45, 53};
    static const float PER[3] = {19.3f, 27.1f, 31.7f};
    uint32_t k;
    if (seqr.drone < 0.0005f)
        return;
    for (k = 0; k < 3u; k++) {
        float want = hz((float)(N[k] + root())) / SR, a = fx.dp[2u * k], b = fx.dp[2u * k + 1u], g, f;
        fx.df[k] = fx.df[k] == 0.0f ? want : fx.df[k] + (want - fx.df[k]) * (1.0f - fall(1.6f));
        fx.da[k] += (float)BK / (PER[k] * SR);
        fx.da[k] -= fx.da[k] >= 1.0f ? 1.0f : 0.0f;
        g = (.022f + .018f * fm_sin_turns(fx.da[k])) * seqr.drone;
        f = fx.df[k];
        PLAT_FAR(arrows)(l, r, fm_sin_turns(a) * g, cos1(a) * g, fm_sin_turns(f), cos1(f));
        PLAT_FAR(arrows)(l, r, fm_sin_turns(b) * g, cos1(b) * g, fm_sin_turns(f * 1.00289f), cos1(f * 1.00289f));
        a += f * (float)BK;
        b += f * 1.00289f * (float)BK;
        fx.dp[2u * k] = a - fm_floorf(a);
        fx.dp[2u * k + 1u] = b - fm_floorf(b);
    }
}
static inline float knee(float x)
{
    float a = fm_fabsf(x);
    if (a < 0.7f)
        return x;
    a = 0.7f + 0.25f * th((a - 0.7f) * 4.0f);
    return x < 0.0f ? -a : a;
}
static HOT float tape(float *l, float *r, float w0, float dw, float c)   /* gives the loudest sample */
{
    float pk = 0.0f;
    uint32_t k;
    for (k = 0; k < BK; k++) {
        uint32_t a = fx.tw & 1023u, j;
        float fr, x;
        tap[0][a] = l[k];
        tap[1][a] = r[k];
        w0 += dw;
        j = (uint32_t)w0;
        fr = w0 - (float)j;
        x = tap[0][(a - j) & 1023u] * (1.0f - fr) + tap[0][(a - j - 1u) & 1023u] * fr;
        fx.topl += (x - fx.topl) * c;
        l[k] = fx.topl;
        x = tap[1][(a - j) & 1023u] * (1.0f - fr) + tap[1][(a - j - 1u) & 1023u] * fr;
        fx.topr += (x - fx.topr) * c;
        r[k] = fx.topr;
        fx.tw++;
        x = l[k] < 0.0f ? -l[k] : l[k];
        pk = x > pk ? x : pk;
        x = r[k] < 0.0f ? -r[k] : r[k];
        pk = x > pk ? x : pk;
    }
    return pk;
}
void eng_render(int32_t *lr, uint32_t n, float gain)
{
    static float ol[BK], or_[BK];
    static uint32_t have = BK;
    uint32_t i, k;
    for (i = 0; i < n; i++) {
        if (have >= BK) {                /* the next 32 */
            float pk = 0.0f, tp, c, m, w0, w1, dw, wow;
            have = 0;
            for (k = 0; k < BK; k++) {
                bl[k] = pl;
                br[k] = pr;
                ec_[k] = 0.0f;
                pl *= 0.985f;
                pr *= 0.985f;
            }
            clockwork();
            for (k = 0; k < NP; k++)
                if (pv[k].on)
                    rhodes_run(&pv[k]);
            for (k = 0; k < NS; k++)
                if (sv[k].on)
                    sus_run(&sv[k]);
            for (k = 0; k < NG; k++)
                if (gv[k].on)
                    gtr_run(&gv[k]);
            for (k = 0; k < BK; k++) {
                in_[k] = (bl[k] + br[k]) * 0.5f;
                ol[k] = bl[k] * 0.62f;
                or_[k] = br[k] * 0.62f;
            }
            drums(ol, or_);
            room(ol, or_);
            drone(ol, or_);
            /* an old tape: it never runs quite straight. Then the level kept in hand */
            tp = (float)par[P_TAPE] * 0.02f;
            tp = tp * tp;
            fx.t1 += .31f * (float)BK / SR;
            fx.t2 += 5.3f * (float)BK / SR;
            fx.t3 += .11f * (float)BK / SR;
            fx.t1 -= fx.t1 >= 1.0f ? 1.0f : 0.0f;
            fx.t2 -= fx.t2 >= 1.0f ? 1.0f : 0.0f;
            fx.t3 -= fx.t3 >= 1.0f ? 1.0f : 0.0f;
            wow = 441.0f + fm_minf(tp, 3.3f) * (48.0f * fm_sin_turns(fx.t1) + 1.0f * fm_sin_turns(fx.t2) * fm_maxf(tp, 1.0f) + 62.0f * fm_sin_turns(fx.t3));
            w0 = fx.tape == 0.0f ? wow : fx.tape;
            w1 = w0 + fm_clampf(wow - w0, -0.35f, 0.35f);
            dw = (w1 - w0) / (float)BK;
            fx.tape = w1;
            c = lp_of(8500.0f - 2600.0f * fm_maxf(0.0f, tp - 1.0f) * 0.5f);
            pk = PLAT_FAR(tape)(ol, or_, w0, dw, c);
            fx.env += (pk - fx.env) * (pk > fx.env ? 0.2f : 0.003f);
            m = fx.env > 0.2f ? fm_exp2f(-0.6667f * fm_log2f(fx.env * 5.0f)) : 1.0f;     /* 3 : 1 over -14 dB */
            m *= 1.9f;
            fx.hold = fx.hold == 0.0f ? m : fx.hold;
            dw = (m - fx.hold) / (float)BK;
            for (k = 0; k < BK; k++) {
                fx.hold += dw;
                ol[k] = knee(ol[k] * fx.hold);
                or_[k] = knee(or_[k] * fx.hold);
            }
            now += BK;
        }
        {
            float x, a = ol[have], b = or_[have];
            have++;
            fx.master += (gain - fx.master) * 0.004f;
            x = a - fx.dcx[0] + 0.9985f * fx.dcy[0];
            fx.dcx[0] = a;
            fx.dcy[0] = x;
            lr[2u * i] = (int32_t)(fm_clampf(x, -1.0f, 1.0f) * fx.master * 8300000.0f);
            x = b - fx.dcx[1] + 0.9985f * fx.dcy[1];
            fx.dcx[1] = b;
            fx.dcy[1] = x;
            lr[2u * i + 1u] = (int32_t)(fm_clampf(x, -1.0f, 1.0f) * fx.master * 8300000.0f);
        }
    }
}
uint32_t eng_voices(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < NP; i++)
        n += pv[i].on;
    for (i = 0; i < NS; i++)
        n += sv[i].on;
    for (i = 0; i < NG; i++)
        n += gv[i].on;
    return n;
}
void eng_reset(void)
{
    uint32_t i;
    memset(&fx, 0, sizeof fx);
    memset(e1, 0, sizeof e1);
    memset(e2, 0, sizeof e2);
    memset(k1, 0, sizeof k1);
    memset(k2, 0, sizeof k2);
    memset(fdn, 0, sizeof fdn);
    memset(tap, 0, sizeof tap);
    memset(apb, 0, sizeof apb);
    memset(&seqr, 0, sizeof seqr);
    memset(q, 0, sizeof q);
    memset(dv, 0, sizeof dv);
    bs.left = 0;
    sq.v = 0.0f;
    for (i = 0; i < NP; i++)
        pv[i].on = 0;
    for (i = 0; i < NS; i++)
        sv[i].on = 0;
    for (i = 0; i < NG; i++)
        gv[i].on = 0;
    fx.kd = 7900.0f;
    fx.wet = 1.0f;
}
void eng_panic(void)
{
    eng_run = 0;
    pedal = 0;
    eng_reset();
}
