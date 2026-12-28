/* SPDX-License-Identifier: MPL-2.0 */
/* The sound of BIANCOSARTI: recordings of the real instruments (pcm.h) for five of the eight, a tonewheel organ with its
 * rotating loudspeaker, two analogue synthesizers (one of a single voice, one of five), and the effects after them.
 * Everything here runs in the audio interrupt. The main loop talks to it through ev_push and the P_* parameters. */
#ifdef PLAT_HOST
#include <string.h>
#else
void *memset(void *d, int c, unsigned n);                   /* felucca-bsp's (chip/libc.c) */
#endif
#include <stdint.h>
#include "plat.h"
#include "fastmath.h"
#include "ep.h"
#include "dreams.h"

volatile uint8_t par[NPAR];
voice_t vo[NV];
static uint32_t v_age;
uint32_t pedal;
static float popl, popr;                 /* a stolen voice's last value, let down gently */
static uint32_t ep_rng = 0x1234567u;
volatile float ep_level;          /* for the screen */
static float fx_slow;                    /* the modelled synth's slow oscillator: its pulse's width */

static inline float frand(void)
{
    ep_rng = ep_rng * 1664525u + 1013904223u;
    return (float)(int32_t)ep_rng * (1.0f / 2147483648.0f);
}
static float t60(float t) { return fm_exp2f(-9.9657843f / (t * SR)); }   /* a sample's fall, for 60 dB in t seconds */
static float lp_of(float hz) { return 1.0f - fm_exp2f(-9.0647203f * fm_minf(hz, 19000.0f) / SR); }

/* the next 32 samples: 2 to 4 bits each, over one of 16 predictors */
static void pcm_block(voice_t *p)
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
/* the recording's level (dB) t seconds in, over its level at 0.1 s; its brightness after the loop begins */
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
static float pcm_cut(const pcm_reg_t *r, float t)
{
    float t0 = (float)r->nb * 32.0f * r->isr, a = 14.3f, b = fm_log2f((float)r->cut[0]), c = fm_log2f((float)r->cut[1]);
    if (t <= t0)
        return 20000.0f;
    if (t < 1.65f)
        return fm_exp2f(a + (b - a) * (t - t0) / (1.65f - t0));
    return fm_exp2f(t < 3.25f ? b + (c - b) * (t - 1.65f) / 1.6f : c);
}

/* a saw's or a pulse's corner, rounded over the two samples around it, so that it doesn't alias */
static inline float blep(float t, float dt)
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
static inline float saw(float t, float dt) { return 2.0f * t - 1.0f - blep(t, dt); }
static inline float th(float x)          /* tanh, near enough */
{
    x = fm_clampf(x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
/* ---- the Minimoog plays one note: the last key pressed; letting it go returns to the one before */
static struct { uint8_t held[10]; uint32_t n, vel; } mono;

/* ---- the tonewheel organ: 91 wheels, always in step with each other; each key joins nine of them through the drawbars */
#define NW 91u
static struct {
    float c[NW], s[NW], rc[NW], rs[NW], g[NW];
    float perc, click, clp, tune;
    int32_t pn;
    float vb[256], vp;                   /* the scanner vibrato's line and its angle */
    float buf[512], lp[2], hs[2], hp, dp, hv, dv;   /* the rotor: its line, crossover, the horn's and the drum's angle and speed */
    uint32_t w;
} ham;
static uint32_t ham_wheel(int32_t note)  /* past either end the wheels fold back an octave, as they do */
{
    note -= 24;
    while (note < 0)
        note += 12;
    while (note >= (int32_t)NW)
        note -= 12;
    return (uint32_t)note;
}
static void ham_run(float *l, float *r, uint32_t n)
{
    static const int8_t BAR[9] = {-12, 7, 0, 12, 19, 24, 28, 31, 36};
    static const float LOW[9] = {1, 1, 1, .12f, 0, 0, 0, 0, 0}, MID[9] = {1, .9f, 1, .50f, .22f, .16f, .12f, .16f, .30f}, TOP[9] = {1, 1, 1, 1, .9f, .9f, .8f, .8f, .9f};
    static float o[32];
    float to[NW], bar[9], t = (float)par[P_TONE] / 50.0f, sum = 0.0f, want;
    uint32_t i, k, any = 0;
    int32_t fast = pedal != 0;
    memset(to, 0, sizeof to);
    for (k = 0; k < 9u; k++)
        bar[k] = t < 1.0f ? LOW[k] + (MID[k] - LOW[k]) * t : MID[k] + (TOP[k] - MID[k]) * (t - 1.0f);
    for (i = 0; i < NV; i++)
        if (vo[i].on && vo[i].type == V_HAM && vo[i].held) {
            any = 1;
            for (k = 0; k < 9u; k++)     /* nine contacts under a key: a soft touch closes them slowly, never together */
                if ((float)vo[i].done >= (float)((k * 5u + (uint32_t)vo[i].note * 3u) % 9u) * (1.5f - 1.1f * vo[i].lev)) {
                    uint32_t w = ham_wheel(vo[i].note + BAR[k]);
                    to[w] += bar[k];
                    if (w + 7u < NW)     /* wheels that share a shaft or a wire leak into each other */
                        to[w + 7u] += 0.011f * bar[k];
                    if (w >= 12u)
                        to[w - 12u] += 0.007f * bar[k];
                }
        }
    ham.perc *= fm_exp2f(-(float)n / (0.055f * SR * fm_exp2f(((float)par[P_DECAY] - 50.0f) / 25.0f)));
    if (any && ham.perc > 0.002f)
        to[ham_wheel(ham.pn)] += 1.5f * ham.perc;
    if (ham.tune != (float)par[P_TUNE] || ham.rc[0] == 0.0f) {
        ham.tune = (float)par[P_TUNE];
        for (k = 0; k < NW; k++) {
            float w = 6.2831853f * 32.703196f * fm_exp2f(((float)k + (ham.tune - 50.0f) / 50.0f) / 12.0f) / SR;
            ham.rc[k] = fm_cosf(w);
            ham.rs[k] = fm_sinf(w);
            if (ham.c[k] == 0.0f && ham.s[k] == 0.0f)
                ham.c[k] = fm_cosf((float)k * 2.4f), ham.s[k] = fm_sinf((float)k * 2.4f);
        }
    }
    for (i = 0; i < n; i++)
        o[i] = 0.0f;
    for (k = 0; k < NW; k++) {
        float g = ham.g[k], c, s, rc, rs, q;
        if (to[k] == 0.0f && g < 1e-5f) {
            ham.g[k] = 0.0f;
            continue;
        }
        sum = 1.0f;
        c = ham.c[k]; s = ham.s[k]; rc = ham.rc[k]; rs = ham.rs[k];
        for (i = 0; i < n; i++) {
            q = c * rc - s * rs;
            s = s * rc + c * rs;
            c = q;
            g += (to[k] - g) * 0.060f;   /* a contact: fast enough to click */
            o[i] += s * g;
        }
        q = 1.5f - 0.5f * (c * c + s * s);
        ham.c[k] = c * q;
        ham.s[k] = s * q;
        ham.g[k] = g;
    }
    if (sum == 0.0f && ham.lp[1] * ham.lp[1] < 1e-10f && ham.click < 1e-4f)
        return;
    want = fast ? 6.8f : 0.82f;
    ham.hv += (want - ham.hv) * (float)n / (SR * (fast ? 0.55f : 0.9f));
    want = fast ? 5.9f : 0.70f;
    ham.dv += (want - ham.dv) * (float)n / (SR * (fast ? 2.2f : 1.8f));
    {
        float h0 = ham.hp, h1 = h0 + ham.hv * (float)n / SR, d = ham.dp, D[2][2], A[2][2], B[2], in = 1.0f / (float)n;
        for (k = 0; k < 2u; k++) {       /* each ear, a third of a turn apart: how far the horn is, and which way it points */
            float off = k ? 0.17f : -0.17f;
            for (i = 0; i < 2u; i++) {
                float a = (i ? h1 : h0) + off;
                a -= fm_floorf(a);
                D[k][i] = 60.0f + 23.0f * fm_sin_turns(a);
                a += 0.25f;
                A[k][i] = 0.66f + 0.34f * fm_sin_turns(a - fm_floorf(a));
            }
            d = ham.dp + off;
            B[k] = 0.84f + 0.16f * fm_sin_turns(d - fm_floorf(d));
        }
        for (i = 0; i < n; i++) {
            float x = o[i] * 0.12f, f = (float)i * in, y[2], vt, vf;
            uint32_t vq;
            /* the scanner: C-3, the line swept seven times a second and mixed with what goes in */
            ham.vb[ham.w & 255u] = x;
            ham.vp += 6.87f / SR;
            ham.vp -= ham.vp >= 1.0f ? 1.0f : 0.0f;
            vt = 26.0f + 21.0f * (4.0f * fm_fabsf(ham.vp - 0.5f) - 1.0f);
            vq = (uint32_t)vt;
            vf = vt - (float)vq;
            x = 0.62f * x + 0.55f * (ham.vb[(ham.w - vq) & 255u] * (1.0f - vf) + ham.vb[(ham.w - vq - 1u) & 255u] * vf);
            ham.click *= 0.9965f;
            ham.clp += (frand() * ham.click * 0.10f - ham.clp) * 0.35f;
            x += ham.clp;
            x += 0.05f;                  /* its valves: a little lopsided */
            x = x * 1.7f / (1.0f + 0.7f * fm_fabsf(x)) * 0.75f - 0.0616f;
            ham.lp[0] += (x - ham.lp[0]) * 0.108f;
            ham.lp[1] += (ham.lp[0] - ham.lp[1]) * 0.108f;
            ham.buf[ham.w & 511u] = x - ham.lp[1];
            for (k = 0; k < 2u; k++) {
                float t0 = D[k][0] + (D[k][1] - D[k][0]) * f, fr;
                uint32_t q = (uint32_t)t0;
                fr = t0 - (float)q;
                y[k] = (ham.buf[(ham.w - q) & 511u] * (1.0f - fr) + ham.buf[(ham.w - q - 1u) & 511u] * fr) * (A[k][0] + (A[k][1] - A[k][0]) * f);
                /* the cabinet: the horn's own peak near 2 kHz, its end at 6, and the far wall answering a little later */
                y[k] += 0.22f * ham.buf[(ham.w - 190u - k * 47u - (uint32_t)(120.0f - t0)) & 511u];
                ham.hs[k] += (y[k] - ham.hs[k]) * 0.55f;
                y[k] = ham.hs[k] * 1.35f + ham.lp[1] * B[k];
            }
            ham.w++;
            l[i] += y[0];
            r[i] += y[1];
        }
        ham.hp = h1 - fm_floorf(h1);
        ham.dp += ham.dv * (float)n / SR;
        ham.dp -= fm_floorf(ham.dp);
    }
}
static void voice_new(int32_t note, uint32_t vel127, uint32_t type)
{
    uint32_t n = type == V_PROPH ? 5u : NV, i, best = 0;
    float v, score = -1.0f, key, t;
    voice_t *p;
    for (i = 0; i < n; i++) {
        float s = !vo[i].on ? 1e9f : vo[i].note == note && !vo[i].held ? 1e8f
                  : (vo[i].held ? 0.0f : 1e6f) + (float)(v_age - vo[i].age);
        if (s > score) {
            score = s;
            best = i;
        }
    }
    p = &vo[best];
    if (p->on) {
        popl += p->peak * (1.0f - p->pan);
        popr += p->peak * (1.0f + p->pan);
    }
    v = fm_powf(fm_maxf((float)vel127 / 127.0f, 0.01f), fm_exp2f(((float)par[P_TOUCH] - 50.0f) / 42.0f));
    p->f = 440.0f * fm_exp2f(((float)(note - 69) + ((float)par[P_TUNE] - 50.0f) / 50.0f) / 12.0f);
    key = (float)(note - 60) / 12.0f;
    t = fm_exp2f(((float)par[P_TONE] - 50.0f) / 24.0f);
    p->on = 0;
    p->type = (uint8_t)type;
    p->note = (int16_t)note;
    p->held = 1;
    p->sus = 0;
    p->age = ++v_age;
    p->env = p->envg = 1.0f;
    p->pan = fm_clampf(key * 0.13f, -0.35f, 0.35f);
    p->lp = p->lq[0] = p->lq[1] = p->nzlp = p->peak = p->nz = 0.0f;
    p->nzg = t60(0.05f);
    p->nza = 0.12f;
    p->quiet = 0;
    p->done = 0;
    p->gl = 1.0f;
    p->lev = v;
    p->dec = fm_exp2f((50.0f - (float)par[P_DECAY]) / 33.0f);
    if (type == V_HAM) {                                    /* the wheels turn all the time: the key only joins them */
        uint32_t others = 0;
        for (i = 0; i < NV; i++)
            others += i != best && vo[i].on && vo[i].type == V_HAM && vo[i].held;
        if (!others) {
            ham.perc = 1.0f;
            ham.pn = note + 19;
        }
        ham.click += 0.22f;
    } else if (type == V_MOOG) {                            /* down an octave: where it lives */
        static const float C[3] = {-1.5f, 4.5f, 0.6f};
        p->f *= 0.5f;
        for (i = 0; i < 3u; i++) {
            p->dt[i] = (i == 2u ? 0.5f : 1.0f) * fm_exp2f(C[i] / 1200.0f) / (2.0f * SR);
            p->ph[i] = 0.5f + 0.5f * frand();
        }
        for (i = 0; i < 4u; i++)
            p->fs[i] = 0.0f;
        p->a = p->fe = p->gc = p->pan = p->drift = 0.0f;
        p->ix = 0;
        p->amp = 0.30f * (0.70f + 0.30f * v);               /* (the original has no touch at all) */
    } else if (type == V_PROPH) {
        p->drift = frand();                                 /* no two voices are quite alike */
        for (i = 0; i < 3u; i++) {
            float cents = (i == 0u ? -3.0f : i == 1u ? 3.4f : 0.0f) + 1.6f * frand();
            p->dt[i] = p->f * (i == 2u ? 0.5f : 1.0f) * fm_exp2f(cents / 1200.0f) / (2.0f * SR);
            p->ph[i] = 0.5f + 0.5f * frand();
        }
        for (i = 0; i < 4u; i++)
            p->fs[i] = 0.0f;
        p->a = p->fe = p->gc = 0.0f;
        p->ix = 0;
        p->pan = ((float)best - 2.0f) * 0.13f;
        p->amp = 0.27f * (0.45f + 0.55f * v);
    } else {
        /*                                  CP     Juno    Rhodes   Wurli    Pianet  -  -  - */
        static const uint8_t SET[NVOICES] = {PCM_CP, PCM_JUNO, PCM_RHODES, PCM_WURLI, PCM_PIANET, 0, 0, 0};
        static const float LP[NVOICES] = {16000.0f, 19000.0f, 9000.0f, 13000.0f, 13000.0f, 0.0f, 0.0f, 0.0f};
        static const float AMP[NVOICES] = {1.0f, 0.66f, 1.0f, 1.0f, 0.95f, 0.0f, 0.0f, 0.0f};
        const pcm_reg_t *r = 0, *q;
        uint32_t set = SET[type];
        float in, bs = 1e9f;
        int synth = type == V_JUNO, two = type == V_PIANET;
        int32_t lay = synth ? 0 : two ? (v < 0.62f ? 0 : 1) : v < 0.42f ? 0 : v < 0.78f ? 1 : 2;
        if (synth) {                     /* a bass: down an octave, where it lives; higher up, its lighter copies */
            p->f *= 0.5f;
            set = p->f < 131.0f ? PCM_JUNO : p->f < 330.0f ? PCM_JUNO2 : PCM_JUNO4;
        }
        q = &PCM_REG[PCM_FIRST[set]];
        in = synth ? 0.45f + 0.55f * v : two ? (lay ? (v - 0.62f) / 0.38f : v / 0.62f)
             : lay == 0 ? v / 0.42f : lay == 1 ? (v - 0.42f) / 0.36f : (v - 0.78f) / 0.22f;
        for (i = 0; i < PCM_N[set]; i++) {            /* the nearest note, then the nearest strength */
            float st = 12.0f * fm_log2f(p->f * q[i].k * (SR * q[i].isr)), s = fm_fabsf(st) + 3.1f * fm_fabsf((float)(lay - (int32_t)(q[i].lay & 15u)));
            if (s < bs) {
                bs = s;
                r = &q[i];
            }
        }
        p->r = r;
        p->inc = p->f * r->k;
        p->fr = 0.0f;
        p->ix = 0;
        p->blk = 0;
        p->l1 = p->l2 = 0.0f;
        for (i = 0; i < 35u; i++)
            p->buf[i] = 0.0f;
        pcm_block(p);
        p->amp = AMP[type] * r->gain * (synth ? 0.55f + 0.45f * v : v * (0.35f + 0.65f * v)) * (1.0f / 32768.0f) * 3.2f;
        /* within a strength the touch still opens the sound: its lower edge meets the next softer recording */
        p->lpc = LP[type] * t * (0.42f + 0.58f * in) * (lay || synth ? 1.0f : 0.8f);
        if (synth) {                     /* one recording for the whole keyboard: higher up it runs faster, but may ring on */
            p->pan = 0.0f;
            p->dec *= fm_exp2f(-0.5f * fm_maxf(fm_log2f(p->f / 65.4f), 0.0f));
        }
    }
    p->on = 1;
}
/* one voice, the last key's. Tied notes only move its pitch, gliding: the contours run on, as the original's do */
static void mono_play(uint32_t tied)
{
    uint32_t i, note = mono.held[mono.n - 1u];
    for (i = 0; i < NV; i++) {
        voice_t *p = &vo[i];
        if (!p->on || p->type != V_MOOG)
            continue;
        if (tied && p->held) {
            float f = 220.0f * fm_exp2f(((float)((int32_t)note - 69) + ((float)par[P_TUNE] - 50.0f) / 50.0f) / 12.0f);
            p->gl *= p->f / f;
            p->f = f;
            p->note = (int16_t)note;
            return;
        }
        p->held = p->sus = 0;            /* the note before gives way */
        p->envg = t60(0.035f);
    }
    voice_new((int32_t)note, mono.vel, V_MOOG);
}
static int32_t note_fold(int32_t note)
{
    note = clamp(note, 0, 127);
    while (note < MINNOTE)
        note += 12;
    while (note > 103)
        note -= 12;
    return note;
}
static void play_start(int32_t note, uint32_t vel127)
{
    note = note_fold(note);
    if (par[P_VOICE] == V_MOOG) {
        uint32_t i;
        if (mono.n >= 10u) {
            for (i = 1; i < 10u; i++)
                mono.held[i - 1u] = mono.held[i];
            mono.n = 9;
        }
        mono.held[mono.n++] = (uint8_t)note;
        mono.vel = vel127;
        mono_play(mono.n > 1u);
    } else
        voice_new(note, vel127, par[P_VOICE]);
}
static void voice_damp(voice_t *p)
{
    /* how long each takes to fall silent, and its mechanics coming back: felt on the string, a reed's or a tine's damper */
    static const float T[NVOICES] = {0.30f, 0.38f, 0.28f, 0.18f, 0.13f, 0.01f, 0.16f, 0.9f};
    static const float N[NVOICES] = {0.025f, 0, 0.030f, 0.045f, 0.040f, 0, 0, 0};
    p->envg = t60(T[p->type]);
    p->held = p->sus = 0;
    p->nz += N[p->type] * p->env;
    p->nza = 0.10f;
    p->nzg = t60(0.035f);
}
static void play_up(int32_t note, uint32_t ped)
{
    uint32_t i, k = 0, top;
    note = note_fold(note);
    if (mono.n) {
        top = mono.held[mono.n - 1u] == (uint8_t)note;
        for (i = 0; i < mono.n; i++)
            if (mono.held[i] != (uint8_t)note)
                mono.held[k++] = mono.held[i];
        mono.n = k;
        if (top && k)
            mono_play(1);
    }
    for (i = 0; i < NV; i++)
        if (vo[i].on && vo[i].held && vo[i].note == note) {
            vo[i].held = 0;
            if (ped && vo[i].type != V_HAM)               /* (the organ's pedal is its rotor's speed) */
                vo[i].sus = 1;
            else
                voice_damp(&vo[i]);
        }
}

/* ---- the synthesizers' arpeggiator: the keys held, from the lowest, over one to three octaves. The pedal
 * keeps them when the hands go, until the next chord. A gate wide open ties the notes, and the Minimoog glides */
static struct {
    uint8_t note[16], vel[16], down[16];
    uint32_t n, pos, on;                 /* on: the voice it plays + 1 */
    int32_t cur;                         /* the note sounding; -1 none */
    float t, off;                        /* samples to the next step, and to this note's end */
} arp = {.cur = -1};
static void arp_hush(void)
{
    if (arp.cur >= 0)
        play_up(arp.cur, 0);
    arp.cur = -1;
}
static void arp_trim(void)               /* forget the notes no finger holds */
{
    uint32_t i, k = 0;
    for (i = 0; i < arp.n; i++)
        if (arp.down[i]) {
            arp.note[k] = arp.note[i];
            arp.vel[k] = arp.vel[i];
            arp.down[k++] = 1;
        }
    arp.n = k;
}
static void arp_key(int32_t note, uint32_t vel)
{
    uint32_t i, j, any = 0;
    for (i = 0; i < arp.n; i++)
        any |= arp.down[i];
    if (!any)                            /* a new chord, from its first note */
        arp.n = arp.pos = 0, arp.t = 0.0f;
    for (i = 0; i < arp.n && arp.note[i] < note; i++)
        ;
    if (i < arp.n && arp.note[i] == note) {
        arp.vel[i] = (uint8_t)vel;
        arp.down[i] = 1;
        return;
    }
    if (arp.n >= 16u)
        return;
    for (j = arp.n++; j > i; j--) {
        arp.note[j] = arp.note[j - 1u];
        arp.vel[j] = arp.vel[j - 1u];
        arp.down[j] = arp.down[j - 1u];
    }
    arp.note[i] = (uint8_t)note;
    arp.vel[i] = (uint8_t)vel;
    arp.down[i] = 1;
}
static void arp_run(uint32_t n)          /* before each n samples */
{
    uint32_t want = par[P_ARP] && has_arp(par[P_VOICE]) ? par[P_VOICE] + 1u : 0u, len, p, i;
    float step;
    int32_t note;
    if (want != arp.on) {                /* switched, or another instrument */
        arp_hush();
        if (want) {                      /* what the keys were holding goes to the arpeggio */
            for (i = 0; i < NV; i++)
                if (vo[i].on && (vo[i].held || vo[i].sus))
                    voice_damp(&vo[i]);
            mono.n = 0;
        }
        if (!arp.on || !want)
            arp_trim();
        arp.on = want;
        arp.pos = 0;
        arp.t = 0.0f;
    }
    if (!want)
        return;
    if (!arp.n) {
        arp_hush();
        return;
    }
    arp.t -= (float)n;
    arp.off -= (float)n;
    if (arp.cur >= 0 && arp.off <= 0.0f && par[P_AGATE] < 100u)
        arp_hush();
    if (arp.t > 0.0f)
        return;
    step = SR * 15.0f / (float)(BPM0 + par[P_ATEMPO]);
    arp.t = arp.t < -(float)n ? step : arp.t + step;        /* (the fraction carries on: the tempo is exact) */
    arp.off = step * (0.08f + 0.0085f * (float)par[P_AGATE]);
    len = arp.n * (par[P_AOCT] + 1u);
    if (par[P_ARP] == ARP_RANDOM) {
        p = (uint32_t)((0.5f + 0.4999f * frand()) * (float)len);
        if (len > 1u && p == arp.pos)    /* never the same one twice running */
            p = (p + 1u) % len;
        arp.pos = p;
    } else {
        uint32_t turn = par[P_ARP] == ARP_UPDOWN && len > 1u ? 2u * len - 2u : len;
        p = arp.pos % turn;
        arp.pos = p + 1u;
        p = p >= len ? turn - p : p;
        p = par[P_ARP] == ARP_DOWN ? len - 1u - p : p;
    }
    note = note_fold(arp.note[p % arp.n] + 12 * (int32_t)(p / arp.n));
    if (arp.cur == note)
        arp_hush();
    play_start(note, arp.vel[p % arp.n]);
    if (arp.cur >= 0)
        play_up(arp.cur, 0);             /* tied: the old one goes once the new one has come */
    arp.cur = note;
}
void voice_start(int32_t note, uint32_t vel127)
{
    if (par[P_VOICE] == V_DREAMS)        /* (its keys take parts out: app.c) */
        return;
    arp_key(note, vel127);
    if (!arp.on)
        play_start(note, vel127);
}
void voice_up(int32_t note)
{
    uint32_t i;
    for (i = 0; i < arp.n; i++)
        if (arp.note[i] == note)
            arp.down[i] = 0;
    if (!arp.on || !pedal)
        arp_trim();
    if (!arp.on)
        play_up(note, pedal);
}
void pedal_set(uint32_t on)
{
    uint32_t i;
    pedal = on;
    if (!on)
        arp_trim();
    if (!on)
        for (i = 0; i < NV; i++)
            if (vo[i].on && vo[i].sus)
                voice_damp(&vo[i]);
}
void voices_off(void)
{
    uint32_t i;
    for (i = 0; i < NV; i++)
        if (vo[i].on)
            voice_damp(&vo[i]);
    mono.n = 0;
    arp.n = 0;
    arp.cur = -1;
    pedal = 0;
}

/* (the state in locals: l and r may point anywhere, so the compiler would write p back at every sample) */
static void voice_run(voice_t *p, float *restrict l, float *restrict r, uint32_t n)
{
    const pcm_reg_t *q = p->r;
    uint32_t i, ix = p->ix;
    float gl = 1.0f - p->pan, gr = 1.0f + p->pan, pk = 0.0f, y = 0.0f, inc;
    float t = (float)p->done * q->isr, lev = fm_db2lin(pcm_db(q, t) * p->dec), dl, fc = pcm_cut(q, t), c, ct, a;
    float fr = p->fr, lv, l0 = p->lq[0], l1 = p->lq[1], lp = p->lp, env = p->env, envg = p->envg, nz = p->nz, nl = p->nzlp;
    c = lp_of(fc);
    ct = lp_of(p->lpc);
    a = p->f / fc;
    lev *= p->amp * (1.0f + fm_minf(a * a, 1.0f));          /* the filters' loss on the note itself, given back */
    if (!p->done)
        p->lev = lev;
    lv = p->lev;
    dl = (lev - lv) / (float)n;
    p->gl += (1.0f - p->gl) * fm_minf((float)n / (0.022f * SR), 1.0f);
    inc = p->inc * p->gl;
    if (nz < 1e-6f && fm_fabsf(nl) < 1e-6f)                 /* its mechanics are quiet most of the time */
        nz = nl = 0.0f;
    for (i = 0; i < n; i++) {
        const float *b = p->buf + ix;
        float b0 = b[0], b1 = b[1], b2 = b[2], b3 = b[3], d = b1 - b2, d1 = 0.5f * (b2 - b0), d3 = 0.5f * (b3 - b0) + 1.5f * d;
        float d2 = -d - d1 - d3, f;                          /* (the same cubic as before, with fewer products) */
        lv += dl;
        y = (((d3 * fr + d2) * fr + d1) * fr + b1) * lv;
        l0 += (y - l0) * c;
        l1 += (l0 - l1) * c;
        lp += (l1 - lp) * ct;
        env *= envg;
        y = lp * env;
        if (nz != 0.0f) {
            nz *= p->nzg;
            nl += (frand() * nz - nl) * p->nza;
            y += nl * 0.5f;
        }
        l[i] += y * gl;
        r[i] += y * gr;
        f = fm_fabsf(y);
        pk = f > pk ? f : pk;
        for (fr += inc; fr >= 1.0f; fr -= 1.0f) {
            p->done++;
            if (++ix >= 32u) {
                ix = 0;
                pcm_block(p);
            }
        }
    }
    p->ix = ix;
    p->fr = fr;
    p->lev = lv;
    p->lq[0] = l0;
    p->lq[1] = l1;
    p->lp = lp;
    p->env = env;
    p->nz = nz;
    p->nzlp = nl;
    p->peak = y;
    p->quiet = pk < 2e-5f ? p->quiet + n : 0u;              /* over once it has been quiet for a while */
    if (p->quiet > 4096u)
        p->on = 0;
}

/* the modelled five-voice synth: two oscillators and one an octave down, into a four-pole filter whose every stage
 * rounds off a little, all at twice the rate */
static void proph_run(voice_t *p, float *l, float *r, uint32_t n)
{
    uint32_t i, j, z;
    float dec = 0.60f * fm_exp2f(((float)par[P_DECAY] - 50.0f) / 25.0f), fc, g, dg, k = 1.25f, gl = p->amp * (1.0f - p->pan), gr = p->amp * (1.0f + p->pan), y = 0.0f;
    float pw = 0.5f + 0.20f * fm_sin_turns(fx_slow), at = 1.0f / (0.022f * SR);
    if (p->ix == 0u) {                   /* the filter's envelope: up in 55 ms, then down to its sustain */
        p->fe += (float)n / (0.055f * SR);
        if (p->fe >= 1.0f)
            p->fe = 1.0f, p->ix = 1;
    } else
        p->fe += ((p->held || p->sus ? 0.40f : 0.0f) - p->fe) * fm_minf((float)n / (dec * SR), 1.0f);
    fc = 330.0f * fm_exp2f(((float)par[P_TONE] - 50.0f) / 17.0f + p->fe * (1.6f + 2.4f * p->lev) + 0.55f * fm_log2f(p->f / 261.0f) + 0.07f * p->drift);
    g = 1.0f - fm_exp2f(-9.0647203f * fm_clampf(fc, 60.0f, 16000.0f) / (2.0f * SR));
    if (p->gc == 0.0f)
        p->gc = g;
    dg = (g - p->gc) / (float)n;
    for (i = 0; i < n; i++) {
        float o = 0.0f;
        p->gc += dg;
        for (z = 0; z < 2u; z++) {
            float x, h;
            for (j = 0; j < 3u; j++) {
                p->ph[j] += p->dt[j];
                p->ph[j] -= p->ph[j] >= 1.0f ? 1.0f : 0.0f;
            }
            h = p->ph[1] + pw;
            h -= h >= 1.0f ? 1.0f : 0.0f;
            x = 0.80f * saw(p->ph[0], p->dt[0]) + 0.55f * (saw(p->ph[1], p->dt[1]) - saw(h, p->dt[1])) + 0.22f * saw(p->ph[2], p->dt[2]);
            x = th(0.85f * x - k * p->fs[3]);
            for (j = 0; j < 4u; j++) {
                float d = x - p->fs[j];
                p->fs[j] += p->gc * d * (1.0f - 0.06f * d * d);
                x = p->fs[j];
            }
            o += 0.5f * x;
        }
        p->a = p->a < 1.0f ? p->a + at : 1.0f;
        p->env *= p->envg;
        y = o * (1.0f + k * 0.6f) * p->a * p->env * 1.6f;
        l[i] += y * gl;
        r[i] += y * gr;
    }
    p->peak = y * p->amp;
    if (p->env < 1e-4f)
        p->on = 0;
}

/* the modelled one-voice synth: three oscillators (two a hair apart, one an octave under) pushed into a ladder of four
 * poles that saturate, its resonance up a little, at twice the rate */
static void moog_run(voice_t *p, float *l, float *r, uint32_t n)
{
    uint32_t i, j, z;
    float dec = 0.42f * fm_exp2f(((float)par[P_DECAY] - 50.0f) / 25.0f), k = 1.7f, fc, g, dg, y = 0.0f, d[3], up = 1.0f / (0.003f * SR);
    p->gl += (1.0f - p->gl) * (float)n / (0.022f * SR);
    p->drift += (frand() - p->drift) * 0.002f;
    for (j = 0; j < 3u; j++)
        d[j] = p->dt[j] * p->f * p->gl * (1.0f + (j ? 0.012f : -0.012f) * p->drift);
    if (p->ix == 0u) {                   /* the filter's contour: up in 6 ms, down to its sustain */
        p->fe += (float)n / (0.006f * SR);
        if (p->fe >= 1.0f)
            p->fe = 1.0f, p->ix = 1;
    } else
        p->fe += (0.42f - p->fe) * fm_minf((float)n / (dec * SR), 1.0f);
    fc = 260.0f * fm_exp2f(((float)par[P_TONE] - 50.0f) / 17.0f + p->fe * (3.3f + 1.5f * p->lev) + 0.67f * fm_log2f(p->f * p->gl / 130.8f));
    g = 1.0f - fm_exp2f(-9.0647203f * fm_clampf(fc, 40.0f, 15000.0f) / (2.0f * SR));
    if (p->gc == 0.0f)
        p->gc = g;
    dg = (g - p->gc) / (float)n;
    for (i = 0; i < n; i++) {
        float o = 0.0f;
        p->gc += dg;
        for (z = 0; z < 2u; z++) {
            float x, h;
            for (j = 0; j < 3u; j++) {
                p->ph[j] += d[j];
                p->ph[j] -= p->ph[j] >= 1.0f ? 1.0f : 0.0f;
            }
            h = p->ph[2] + 0.46f;        /* the low one is a pulse */
            h -= h >= 1.0f ? 1.0f : 0.0f;
            x = 0.62f * saw(p->ph[0], d[0]) + 0.56f * saw(p->ph[1], d[1]) + 0.30f * (saw(p->ph[2], d[2]) - saw(h, d[2]));
            x = th(1.15f * x - k * p->fs[3]);
            for (j = 0; j < 4u; j++) {
                float e = x - p->fs[j];
                p->fs[j] += p->gc * e * (1.0f - 0.10f * e * e);
                x = p->fs[j];
            }
            o += 0.5f * x;
        }
        p->a = p->a < 1.0f ? p->a + up : 1.0f;
        p->env *= p->envg;
        y = th(o * (1.0f + 0.5f * k) * 1.1f) * p->a * p->env * p->amp * 1.9f;
        l[i] += y;
        r[i] += y;
    }
    p->peak = y;
    if (p->env < 1e-4f)
        p->on = 0;
}

/* everything that sounds, 32 samples at most */
static void voices_run(float *l, float *r, uint32_t n)
{
    uint32_t i;
    fx_slow += 0.37f * (float)n / SR;
    fx_slow -= fm_floorf(fx_slow);
    for (i = 0; i < NV; i++)
        if (vo[i].on) {
            if (vo[i].type == V_HAM) {
                vo[i].done++;            /* (the organ counts blocks: its contacts close one after another) */
                if (!vo[i].held)
                    vo[i].on = 0;
            } else if (vo[i].type == V_PROPH)
                proph_run(&vo[i], l, r, n);
            else if (vo[i].type == V_MOOG)
                moog_run(&vo[i], l, r, n);
            else
                voice_run(&vo[i], l, r, n);
        }
    ham_run(l, r, n);
}

/* ---------------------------------------------------------------- effects --- */
#define DLN 26624u                       /* the delay: 0.6 s, 16 bits, stereo */
static int16_t dly[2][DLN] PLAT_POOL;
#define CHN 2048u
static float chb[CHN] PLAT_POOL;
static const uint16_t FL[8] = {1427, 1637, 1801, 1949, 2099, 2281, 2437, 2617};
#define FDN 16248u
static float fdn[FDN] PLAT_POOL;
static const uint16_t APL[4] = {211, 337, 157, 409};
static float apb[4][512] PLAT_POOL;
static struct {
    float g[NPAR];                       /* the parameters, gliding, 0..1 */
    float tph, cph, tl, tr;              /* LFO phases and the tremolo's gains */
    float dhx, dhy, dlp[2];
    float wenv, wl[2][2], wf, won;       /* wah */
    float pz[2][4], pfb[2], ph_on, ch_on, tr_on;
    float phc[2];
    uint32_t cw;
    uint32_t dw;
    float dt, dta, dtb, dx, dfl[2], dfh[2];    /* delay: the tape's time; the digital one's two taps and their fade */
    float dl_on;
    uint32_t fi[8], ai[4];
    float flp[8], rhp;
    float master, dcx[2], dcy[2];
} fx;

float ep_dms(uint32_t p) { return 50.0f * fm_exp2f((float)p * 0.0358f); }   /* 50 .. 598 ms */

void fx_reset(void)
{
    uint32_t i;
    memset(&fx, 0, sizeof fx);
    memset(dly, 0, sizeof dly);
    memset(chb, 0, sizeof chb);
    memset(fdn, 0, sizeof fdn);
    memset(apb, 0, sizeof apb);
    for (i = 0; i < NPAR; i++)
        fx.g[i] = (float)par[i] * 0.01f;
    fx.dt = fx.dta = fx.dtb = 12000.0f;
}

static inline float sat(float x) { return x / (1.0f + fm_fabsf(x)); }
static inline float softclip(float x)
{
    x = fm_clampf(x, -1.5f, 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}

static void fx_run(float *l, float *r, uint32_t n)      /* n <= 32 */
{
    uint32_t i, j, type = par[P_VOICE], tm = par[P_TREM], cm = par[P_CHOR], dm = par[P_DLY];
    float k = 0.12f, in = 1.0f / (float)n;
    for (i = 0; i < NPAR; i++)
        fx.g[i] += ((float)par[i] * 0.01f - fx.g[i]) * k;
    fx.tr_on += ((tm == 1u ? 1.0f : 0.0f) - fx.tr_on) * k;
    fx.won += ((tm == 2u ? 1.0f : 0.0f) - fx.won) * k;
    fx.ch_on += ((cm == 1u ? 1.0f : 0.0f) - fx.ch_on) * k;
    fx.ph_on += ((cm == 2u ? 1.0f : 0.0f) - fx.ph_on) * k;
    fx.dl_on += ((dm ? 1.0f : 0.0f) - fx.dl_on) * k;

    /* drive: matched to the voice; the level stays about where it was */
    {
        static const float DG[NVOICES] = {5.0f, 6.0f, 9.0f, 12.0f, 9.0f, 10.0f, 9.0f, 6.0f};
        float d = fx.g[P_DRIVE], g = 0.7f + DG[type] * d * d, bias = 0.18f * d, bs = sat(bias), mix = fm_minf(d * 5.0f, 1.0f);
        float out = (1.0f + 0.35f * g) / g * (1.0f - 0.25f * d), la = 1.0f - 0.55f * d;
        if (mix > 0.002f)
            for (i = 0; i < n; i++) {
                float a = (sat(l[i] * g + bias) - bs) * out, b = (sat(r[i] * g + bias) - bs) * out;
                fx.dlp[0] += (a - fx.dlp[0]) * la;
                fx.dlp[1] += (b - fx.dlp[1]) * la;
                l[i] += (fx.dlp[0] - l[i]) * mix;
                r[i] += (fx.dlp[1] - r[i]) * mix;
            }
    }
    /* tremolo: the Rhodes pans from side to side, the others pulse in mono */
    {
        float d = fx.g[P_TDEPTH] * fx.tr_on, hz = 0.6f * fm_exp2f(fx.g[P_TRATE] * 4.2f), a, b, tl, tr;
        fx.tph += hz * (float)n / SR;
        if (fx.tph >= 1.0f)
            fx.tph -= 1.0f;
        a = fm_sin_turns(fx.tph);
        b = type == V_RHODES ? -a : a;
        tl = 1.0f - d * 0.5f * (1.0f - a);
        tr = 1.0f - d * 0.5f * (1.0f - b);
        for (i = 0; i < n; i++) {
            float f = (float)i * in;
            l[i] *= fx.tl + (tl - fx.tl) * f;
            r[i] *= fx.tr + (tr - fx.tr) * f;
        }
        fx.tl = tl;
        fx.tr = tr;
    }
    /* touch wah: a resonant band-pass that opens with how hard you play; RATE is how fast it closes */
    if (fx.won > 0.002f) {
        float at = 0.004f, re = 0.00003f * fm_exp2f(fx.g[P_TRATE] * 4.5f), f, q = 0.28f;
        for (i = 0; i < n; i++) {
            float m = fm_fabsf(l[i]) + fm_fabsf(r[i]), w = fx.won;
            fx.wenv += (m - fx.wenv) * (m > fx.wenv ? at : re);
            if (!(i & 7u)) {
                float hz = 260.0f * fm_exp2f(fm_minf(fx.wenv * (1.0f + 9.0f * fx.g[P_TDEPTH]), 3.4f));
                fx.wf = 2.0f * fm_sinf(3.1415927f * hz / SR);
            }
            f = fx.wf;
            for (j = 0; j < 2u; j++) {
                float *s = fx.wl[j], x = j ? r[i] : l[i], hp;
                s[0] += f * s[1];
                hp = x - s[0] - q * s[1];
                s[1] += f * hp;
                x += (s[1] * 0.75f + x * 0.12f - x) * w;
                if (j) r[i] = x; else l[i] = x;
            }
        }
    }
    /* chorus: two taps, a quarter turn apart; phaser: four stages with feedback. One rate knob for both */
    {
        float d = fx.g[P_CDEPTH], hz = 0.08f * fm_exp2f(fx.g[P_CRATE] * 6.2f), con = fx.ch_on, pon = fx.ph_on;
        float a0 = fm_sin_turns(fx.cph), b0 = fm_sin_turns(fx.cph + 0.25f), a1, b1, dep;
        fx.cph += hz * (float)n / SR;
        if (fx.cph >= 1.0f)
            fx.cph -= 1.0f;
        a1 = fm_sin_turns(fx.cph);
        b1 = fm_sin_turns(fx.cph + 0.25f);
        dep = 30.0f + 110.0f * d / (1.0f + 0.35f * hz);
        for (i = 0; i < n; i++) {
            float f = (float)i * in, t, fr, wl, wr, m = (l[i] + r[i]) * 0.5f;
            uint32_t q;
            chb[fx.cw & (CHN - 1u)] = m;
            if (con > 0.002f) {
                t = 420.0f + dep * (a0 + (a1 - a0) * f);
                q = (uint32_t)t;
                fr = t - (float)q;
                wl = chb[(fx.cw - q) & (CHN - 1u)] * (1.0f - fr) + chb[(fx.cw - q - 1u) & (CHN - 1u)] * fr;
                t = 560.0f + dep * (b0 + (b1 - b0) * f);
                q = (uint32_t)t;
                fr = t - (float)q;
                wr = chb[(fx.cw - q) & (CHN - 1u)] * (1.0f - fr) + chb[(fx.cw - q - 1u) & (CHN - 1u)] * fr;
                t = con * fm_minf(d * 1.6f, 1.0f) * 0.75f;
                l[i] = l[i] * (1.0f - 0.25f * t) + wl * t;
                r[i] = r[i] * (1.0f - 0.25f * t) + wr * t;
            }
            fx.cw++;
        }
        if (pon > 0.002f) {
            float cL = 420.0f * fm_exp2f(1.35f * (a1 + 1.0f)), cR = 420.0f * fm_exp2f(1.35f * (b1 + 1.0f));
            float fb = 0.70f * d, mix = pon * 0.5f * fm_minf(d * 2.0f, 1.0f), co[2];
            co[0] = 6.2831853f * cL / SR * 0.5f;
            co[1] = 6.2831853f * cR / SR * 0.5f;
            for (j = 0; j < 2u; j++) {
                float c1 = (co[j] - 1.0f) / (co[j] + 1.0f), c0 = fx.phc[j] == 0.0f ? c1 : fx.phc[j];
                float *b = j ? r : l;
                for (i = 0; i < n; i++) {
                    float c = c0 + (c1 - c0) * (float)i * in, x = b[i] + fx.pfb[j] * fb;
                    uint32_t s;
                    for (s = 0; s < 4u; s++) {              /* y = c x + z; z = x - c y */
                        float y = c * x + fx.pz[j][s];
                        fx.pz[j][s] = x - c * y;
                        x = y;
                    }
                    fx.pfb[j] = fm_clampf(x, -4.0f, 4.0f);
                    b[i] += (x - b[i]) * mix;
                }
                fx.phc[j] = c1;
            }
        }
    }
    /* delay, stereo: digital repeats exactly and crossfades to a new time; analog slides there, its pitch bending, darker
     * and a little worn at each repeat. DEPTH is how loud the repeats are, TIME how far apart and how many */
    {
        float want = ep_dms(par[P_DTIME]) * 0.001f * SR, d = fx.g[P_DDEPTH] * fx.dl_on;
        float fb = (0.22f + 0.46f * fx.g[P_DTIME]) * (dm == 2u ? 1.08f : 1.0f), wet = d * 0.85f;
        int an = dm == 2u;
        if (want > (float)DLN - 8.0f)
            want = (float)DLN - 8.0f;
        if (!an && fx.dx >= 1.0f && fm_fabsf(want - fx.dta) > 1.0f) {
            fx.dtb = fx.dta;
            fx.dta = (float)(uint32_t)want;
            fx.dx = 0.0f;
        }
        for (i = 0; i < n; i++) {
            float t = 0.0f, xf = 1.0f;
            uint32_t a, b;
            if (an) {
                uint32_t q;
                fx.dt += (want - fx.dt) * 0.00012f;
                q = (uint32_t)fx.dt;
                t = fx.dt - (float)q;
                a = fx.dw + DLN - q;
                b = a - 1u;
            } else {
                fx.dt = fx.dta;
                a = fx.dw + DLN - (uint32_t)fx.dta;
                b = fx.dw + DLN - (uint32_t)fx.dtb;
                if (fx.dx < 1.0f)
                    fx.dx += 1.0f / 1500.0f;
                xf = fm_minf(fx.dx, 1.0f);
            }
            a = a >= DLN ? a - DLN : a;
            b = b >= DLN ? b - DLN : b;
            for (j = 0; j < 2u; j++) {
                int16_t *m = dly[j];
                float *o = j ? r : l, y, w;
                if (an) {
                    y = ((float)m[a] * (1.0f - t) + (float)m[b] * t) * (1.0f / 16384.0f);
                    fx.dfl[j] += (y - fx.dfl[j]) * 0.26f;
                    y = fx.dfl[j];
                    fx.dfh[j] += (y - fx.dfh[j]) * 0.012f;
                    y = softclip(y - fx.dfh[j]);
                } else
                    y = ((float)m[a] * xf + (float)m[b] * (1.0f - xf)) * (1.0f / 16384.0f);
                w = fm_clampf((o[i] * fx.dl_on + y * fb) * 16384.0f, -32767.0f, 32767.0f);
                m[fx.dw] = (int16_t)(w + (w < 0.0f ? -0.5f : 0.5f) * (fm_fabsf(w) >= 1.0f));
                o[i] += y * wet;
            }
            fx.dw = fx.dw + 1u >= DLN ? 0u : fx.dw + 1u;
        }
    }
    /* reverb: eight lines, mixed by a Hadamard matrix; the one knob is both how much and how long */
    {
        float g = fx.g[P_REV], wet = g * (0.55f + 0.25f * g), rt = 0.7f + 3.4f * g * g, fg[8];
        static float gw;
        float dw = (wet - gw) * in;
        for (j = 0; j < 8u; j++)
            fg[j] = fm_exp2f(-9.9657843f * (float)FL[j] / (rt * SR)) * 0.35355339f;
        for (i = 0; i < n; i++) {
            float x = (l[i] + r[i]) * 0.35f, v[8], t[8], ol, or_;
            uint32_t base = 0;
            fx.rhp += (x - fx.rhp) * 0.02f;
            x -= fx.rhp;
            for (j = 0; j < 4u; j++) {
                float *b = apb[j], z = b[fx.ai[j]], y = z - 0.6f * x;
                b[fx.ai[j]] = x + 0.6f * y;
                if (++fx.ai[j] >= APL[j])
                    fx.ai[j] = 0;
                x = y;
            }
            for (j = 0; j < 8u; j++) {
                float z = fdn[base + fx.fi[j]];
                fx.flp[j] += (z - fx.flp[j]) * 0.55f;
                v[j] = fx.flp[j] * fg[j];
                base += FL[j];
            }
            ol = v[0] - v[2] + v[4] - v[6];
            or_ = v[1] - v[3] + v[5] - v[7];
            for (j = 0; j < 4u; j++) { t[j] = v[j] + v[j + 4]; t[j + 4] = v[j] - v[j + 4]; }
            for (j = 0; j < 8u; j += 4u) {
                float p = t[j] + t[j + 2], q = t[j + 1] + t[j + 3], s = t[j] - t[j + 2], u = t[j + 1] - t[j + 3];
                v[j] = p + q; v[j + 1] = p - q; v[j + 2] = s + u; v[j + 3] = s - u;
            }
            base = 0;
            for (j = 0; j < 8u; j++) {
                fdn[base + fx.fi[j]] = v[j] + (j & 1u ? -x : x) + 1e-18f;
                base += FL[j];
                if (++fx.fi[j] >= FL[j])
                    fx.fi[j] = 0;
            }
            gw += dw;
            l[i] += ol * gw * 1.8f;
            r[i] += or_ * gw * 1.8f;
        }
    }
}

/* DREAMS and the instruments take turns, and share the effects' memory: 0 the instruments, 1 DREAMS, 2 and 3 on the way
 * there, wiping that memory a little at each block (all at once would be late) */
static uint32_t turn, wiped;
static int wipe(void)
{
    static const struct { void *p; uint32_t n; } M[5] = {{dly[0], sizeof dly[0]}, {dly[1], sizeof dly[1]}, {chb, sizeof chb}, {fdn, sizeof fdn}, {apb, sizeof apb}};
    uint32_t i, o = wiped, k;
    for (i = 0; i < 5u && o >= M[i].n; i++)
        o -= M[i].n;
    if (i >= 5u)
        return 1;
    k = M[i].n - o < 3072u ? M[i].n - o : 3072u;
    memset((uint8_t *)M[i].p + o, 0, k);
    wiped += k;
    return 0;
}
/* n stereo samples, 24 bits, at a gain */
void ep_render(int32_t *lr, uint32_t n, float gain)
{
    static float bl[32], br[32];
    float lev = 0.0f;
    uint32_t i, j, m;
    for (i = 0; i < n; i += m) {
        m = n - i > 32u ? 32u : n - i;
        for (j = 0; j < m; j++) {
            bl[j] = popl;
            br[j] = popr;
            popl *= 0.985f;
            popr *= 0.985f;
        }
        if ((par[P_VOICE] == V_DREAMS) != (turn & 1u)) {
            voices_off();
            for (j = 0; j < NV; j++)
                vo[j].on = 0;
            turn = par[P_VOICE] == V_DREAMS ? 3u : 2u;
            wiped = 0;
        }
        if (turn & 2u) {
            memset(bl, 0, sizeof bl);
            memset(br, 0, sizeof br);
            if (wipe()) {
                float ma = fx.master;
                memset(&fx, 0, sizeof fx);
                fx.master = ma;
                for (j = 0; j < NPAR; j++)
                    fx.g[j] = (float)par[j] * 0.01f;
                fx.dt = fx.dta = fx.dtb = 12000.0f;
                turn &= 1u;
                if (turn) {
                    dreams_mem(dly[0], dly[1], DLN, fdn, FDN, chb, (int16_t *)(void *)apb, sizeof apb / 2u);
                    dreams_reset();
                }
            }
        } else if (turn) {
            dreams_run(bl, br, m);
            for (j = 0; j < m; j++) {
                bl[j] *= 0.62f;
                br[j] *= 0.62f;
            }
        } else {
            arp_run(m);
            voices_run(bl, br, m);
            for (j = 0; j < m; j++) {
                bl[j] *= 0.52f;
                br[j] *= 0.52f;
            }
            fx_run(bl, br, m);
        }
        for (j = 0; j < m; j++) {
            float a = bl[j], b = br[j], x;
            fx.master += (gain - fx.master) * 0.004f;
            x = a - fx.dcx[0] + 0.9985f * fx.dcy[0];              /* no DC out */
            fx.dcx[0] = a;
            fx.dcy[0] = x;
            a = softclip(x);
            x = b - fx.dcx[1] + 0.9985f * fx.dcy[1];
            fx.dcx[1] = b;
            fx.dcy[1] = x;
            b = softclip(x);
            x = fm_fabsf(a);
            lev = x > lev ? x : lev;
            lr[2u * (i + j)] = (int32_t)(a * fx.master * 8300000.0f);
            lr[2u * (i + j) + 1u] = (int32_t)(b * fx.master * 8300000.0f);
        }
    }
    ep_level = lev;
}
void ep_panic(void)
{
    uint32_t i;
    for (i = 0; i < NV; i++)
        vo[i].on = 0;
    mono.n = 0;
    arp.n = 0;
    arp.cur = -1;
    memset(&ham, 0, sizeof ham);
    fx_reset();
    dreams_reset();
    dr_run = 0;
    turn = par[P_VOICE] == V_DREAMS;
    if (turn)
        dreams_mem(dly[0], dly[1], DLN, fdn, FDN, chb, (int16_t *)(void *)apb, sizeof apb / 2u);
}
