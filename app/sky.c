/* SPDX-License-Identifier: MPL-2.0 */
/* The picture of FERNWEH. Drawn in ten bands, each from the front to the back: what the near clouds hide is never worked
 * out. The notes pluck a string across the screen: its wave runs through the sky and the clouds, and a note of yours raises
 * a cloud where it sounds and leans the aeroplane. */
#ifdef PLAT_HOST
#include <string.h>
#else
void *memset(void *d, int c, unsigned n);
#endif
#include <stdint.h>
#include "plat.h"
#include "fastmath.h"
#include "sky.h"
#include "scene.h"

#define N 240
#define H (BAND + 2)                     /* a row over and under: the plane's outline looks at its neighbours */
/* inks: 0 high sky, 1 low sky, 2 glow, 3 cloud, 4 far shade, 5 near shade, 6 line, 7 plane light, 8 mid, 9 dark, 10 lamp */
static const uint32_t PAL[7][11] = {
    {0x3a1a2c, 0xd9603f, 0xffcf70, 0xfbeed6, 0xa8455a, 0x6a2742, 0x1e0c17, 0xfff6e0, 0xf0b893, 0x9a4a50, 0x8fe0d2},
    {0x0f3a4a, 0x2f9a8c, 0xe9e29a, 0xf3f3df, 0x2b7f86, 0x165364, 0x06202b, 0xfbfbe9, 0xa9d6c8, 0x2f7480, 0xffb35c},
    {0x2a1550, 0x8f3f9e, 0xff9b7a, 0xfbe9e4, 0x8b4fa0, 0x4a2676, 0x150a2c, 0xfff3ee, 0xdcaed2, 0x6b3b8c, 0xffe07a},
    {0x10275c, 0x3d7fc4, 0xf4d9c0, 0xf6f4ea, 0x4a74b8, 0x21448a, 0x081630, 0xffffff, 0xb4cdec, 0x3f66a8, 0xff8f6b},
    {0x2b333f, 0x8b9fb2, 0xf6d3bd, 0xf7f5f0, 0x63788f, 0x364a62, 0x10161f, 0xffffff, 0xc9d6e2, 0x56708a, 0xff7a55},
    {0x1a2166, 0xd94a6a, 0xf7b25a, 0xf8efdc, 0x6a5bc0, 0x2c368f, 0x0d1034, 0xfff8e8, 0xb9b4e6, 0x4c50a8, 0xffd36b},
    {0x10261d, 0x4f8f4e, 0xf3d767, 0xf4f2dc, 0x3f7a55, 0x1f4a38, 0x07130e, 0xfcfbe6, 0xbcd6a6, 0x3d6f4f, 0xff8a5c},
};
static const int16_t CY[3] = {168, 190, 217};
static const float CS[3] = {5.0f, 11.0f, 24.0f};
static float ink[11][3], st[N], sv[N], bank, bv, pit, pv, yawn, lamp, lampw = -1.0f, thump, ft, tt, sp = 1.0f, moon_k = 256.0f, acc;
static uint16_t out[16];
static uint32_t kick0, srng = 99u;
static struct { float t, f, x, w, h; uint8_t q, on; } puff[14];
static uint32_t npuff, moon_on;
static int16_t skyb[N], skyg[N], top[3][N];          /* each column: where the sky turns, where the glow is, where clouds begin */
static uint8_t T1[200], T2[64], C0[32], C2[42];      /* how likely the next ink is, by distance; against the grain */
static uint16_t gx0, cg[3];
static struct { int16_t x, y; uint8_t a; } star[60];
typedef struct { float x, y, z; } p3;
static p3 P[NVX];
static struct { int16_t x0, x1, y0, y1; uint8_t g, s; float a0, ax, ay, b0, bx, by, z0, zx, zy; } tri[NFC];
static uint16_t ntri;
static struct { int16_t x, y, z; uint8_t a; int8_t r; } smoke[140];
static struct { int16_t x, y, z; uint8_t on; } win[26];
static struct { int16_t x, y; } tip[2];
static float cYw, sYw, cR, sR, cP, sP, cT, sT, OX, OY;
static uint8_t ix[N * H] PLAT_POOL, id[N * H] PLAT_POOL, sh[N * H] PLAT_POOL;
static int16_t zb[N * H] PLAT_POOL;
static uint8_t GRAIN[32768] PLAT_POOL;    /* (in RAM: the flash's cache is the sound's) */
#define HOT PLAT_RAM_CODE __attribute__((noinline))
#define AI inline __attribute__((always_inline))
static int16_t pb[4];                    /* the plane's box */
#define NEAR_ 0x80u
#define ZS 8000.0f

static uint32_t srnd(void) { return srng = srng * 1664525u + 1013904223u; }
static float sm(float x) { x = fm_clampf(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
static AI uint32_t gr(int32_t x, int32_t y) { return GRAIN[((uint32_t)y & 127u) << 8 | ((uint32_t)x & 255u)]; }
uint32_t sky_grain(int32_t x, int32_t y) { return gr(x, y); }
static uint8_t prob(float x) { return (uint8_t)fm_clampf(x * 256.0f, 0.0f, 255.0f); }
uint16_t sky_ink(uint32_t i) { uint16_t v = out[i]; return (uint16_t)(v << 8 | v >> 8); }

void sky_hit(int32_t note, float v, uint32_t mine)
{
    float f = fm_clampf(((float)note - 45.0f) / 42.0f, .04f, .96f), c = 10.0f + f * 220.0f, a = (mine ? 3.1f : 1.25f) * v * (note < 56 ? 1.4f : 1.0f), w = mine ? 15.0f : 11.0f;
    int32_t i;
    for (i = 0; i < N; i++) {
        float d = ((float)i - c) / w;
        if (d > -4.0f && d < 4.0f)
            sv[i] += a * fm_expf(-d * d);
    }
    lampw = f * 12.0f;
    if (mine) {
        bv += (f - .45f) * 2.6f;
        pv += .55f;
        yawn += (f - .5f) * .22f;
        lamp = 1.0f;
    } else {
        bv += (f - .45f) * .35f;
        lamp = fm_maxf(lamp, .28f);
    }
    if (mine || v > .55f) {
        uint32_t k = npuff++ % 14u;
        puff[k].on = 1;
        puff[k].t = tt;
        puff[k].f = ft;
        puff[k].x = c + (mine ? 0.0f : (float)(srnd() >> 27) - 16.0f);
        puff[k].q = mine ? 1 : 0;
        puff[k].w = mine ? 34.0f + v * 16.0f : 24.0f;
        puff[k].h = mine ? 40.0f + v * 18.0f : 24.0f;
    }
}
static p3 turn(float x, float y, float z)
{
    p3 o;
    float a = y * cR - z * sR, b = y * sR + z * cR, q;
    y = a; z = b;
    a = x * cP - y * sP; b = x * sP + y * cP;
    x = a; y = b;
    a = x * cYw + z * sYw; b = -x * sYw + z * cYw;
    x = a; z = b;
    a = y * cT - z * sT; b = y * sT + z * cT;
    q = 3.4f / (3.4f - b) * 88.0f;
    o.x = OX + x * q;
    o.y = OY - a * q;
    o.z = b;
    return o;
}
static int32_t up(float x) { return (int32_t)(fm_floorf(x) + 1.0f); }
static void faces(void)
{
    uint32_t i;
    pb[0] = pb[2] = 999;
    pb[1] = pb[3] = -999;
    for (i = 0, ntri = 0; i < NVX; i++) {
        int32_t x, y;
        P[i] = turn(VX[i][0], VX[i][1], VX[i][2]);
        x = (int32_t)P[i].x;
        y = (int32_t)P[i].y;
        pb[0] = (int16_t)(x - 3 < pb[0] ? x - 3 : pb[0]);
        pb[1] = (int16_t)(x + 3 > pb[1] ? x + 3 : pb[1]);
        pb[2] = (int16_t)(y - 3 < pb[2] ? y - 3 : pb[2]);
        pb[3] = (int16_t)(y + 3 > pb[3] ? y + 3 : pb[3]);
    }
    pb[0] = pb[0] < 1 ? 1 : pb[0];
    pb[1] = pb[1] > N - 2 ? N - 2 : pb[1];
    for (i = 0; i < NFC; i++) {
        p3 A = P[FC[i].a], B = P[FC[i].b], C = P[FC[i].c];
        float ar = (B.x - A.x) * (C.y - A.y) - (C.x - A.x) * (B.y - A.y), ux, uy, uz, vx, vy, vz, nx, ny, nz, l, s, e;
        if (fm_fabsf(ar) < .05f)
            continue;
        ux = B.x - A.x; uy = A.y - B.y; uz = (B.z - A.z) * 88.0f;
        vx = C.x - A.x; vy = A.y - C.y; vz = (C.z - A.z) * 88.0f;
        nx = uy * vz - uz * vy; ny = uz * vx - ux * vz; nz = ux * vy - uy * vx;
        l = fm_rsqrtf(nx * nx + ny * ny + nz * nz + 1e-6f);
        if (nz < 0.0f)
            l = -l;
        s = fm_clampf(.34f + (.62f * ny + .18f * nz - .30f * nx) * l, 0.0f, 1.0f) * (FC[i].g == 7 ? .12f : 1.0f);
        {
            int32_t x0 = up(fm_minf(A.x, fm_minf(B.x, C.x)) - 1.5f), x1 = up(fm_maxf(A.x, fm_maxf(B.x, C.x)) - .5f);
            int32_t y0 = up(fm_minf(A.y, fm_minf(B.y, C.y)) - 1.5f), y1 = up(fm_maxf(A.y, fm_maxf(B.y, C.y)) - .5f);
            if (x1 < 0 || x0 >= N || y1 < -1 || y0 > N)
                continue;
            tri[ntri].x0 = (int16_t)(x0 < 0 ? 0 : x0);
            tri[ntri].x1 = (int16_t)(x1 >= N ? N - 1 : x1);
            tri[ntri].y0 = (int16_t)y0;
            tri[ntri].y1 = (int16_t)y1;
        }
        tri[ntri].g = FC[i].g;
        tri[ntri].s = (uint8_t)(s * 250.0f);
        e = 1.0f / ar;                   /* each corner's weight over the screen, and the depth from them */
        tri[ntri].ax = (B.y - C.y) * e;
        tri[ntri].ay = (C.x - B.x) * e;
        tri[ntri].a0 = (B.x * C.y - C.x * B.y) * e;
        tri[ntri].bx = (C.y - A.y) * e;
        tri[ntri].by = (A.x - C.x) * e;
        tri[ntri].b0 = (C.x * A.y - A.x * C.y) * e;
        tri[ntri].zx = ((A.z - C.z) * tri[ntri].ax + (B.z - C.z) * tri[ntri].bx) * ZS;
        tri[ntri].zy = ((A.z - C.z) * tri[ntri].ay + (B.z - C.z) * tri[ntri].by) * ZS;
        tri[ntri].z0 = (C.z + (A.z - C.z) * tri[ntri].a0 + (B.z - C.z) * tri[ntri].b0) * ZS;
        ntri++;
    }
}
void sky_begin(float dt, uint32_t home, uint32_t beat, uint32_t kicks, int32_t moon)
{
    uint32_t i, k;
    int32_t x;
    float t, yw, rl, pt, tl;
    if (star[0].a == 0) {                /* the first time */
        for (i = 0; i < 32768u; i++)
            GRAIN[i] = GRAINF[i];
        for (i = 0; i < 60u; i++) {
            star[i].x = (int16_t)(srnd() >> 8 & 0xFFFFu) ;
            star[i].x = (int16_t)((uint32_t)star[i].x % 240u);
            star[i].y = (int16_t)((srnd() >> 9) % 120u);
            star[i].a = (uint8_t)(1u + (srnd() >> 24) % 255u);
        }
        for (i = 0; i < 11u; i++)
            for (k = 0; k < 3u; k++)
                ink[i][k] = (float)(PAL[home][i] >> (16u - 8u * k) & 255u);
        for (i = 0; i < 200u; i++)
            T1[i] = prob(sm(((float)i - 64.0f) / 92.0f + .5f) * 1.16f - .08f);
        for (i = 0; i < 64u; i++)
            T2[i] = prob(sm((float)i / 58.0f) * .9f);
        for (i = 0; i < 32u; i++)
            C0[i] = prob(sm(((float)i / 30.0f - .14f) * 1.15f));
        for (i = 0; i < 42u; i++)
            C2[i] = prob(sm(((float)i / 40.0f - .14f) * 1.15f));
        kick0 = kicks;
        moon_k = 0.0f;
    }
    moon_on = moon >= 0;                 /* (the name takes its place at the start; then it waxes to where it is) */
    moon = moon < 0 ? 0 : moon;
    tt += dt;
    t = tt;
    for (acc += dt; acc > .016f; acc -= .016f) {     /* the string */
        float last = st[0];
        for (i = 1; i < N - 1; i++) {
            float y = st[i];
            sv[i] = (sv[i] + (last + st[i + 1u] - 2.0f * y) * .22f - y * .0016f) * .988f;
            last = y;
            st[i] = y + sv[i];
        }
        st[0] = st[1] * .9f;
        st[N - 1] = st[N - 2] * .9f;
    }
    sp += ((beat == 1u ? 3.6f : beat == 2u ? 1.9f : 1.0f) - sp) * fm_minf(1.0f, dt * .5f);
    ft += dt * sp;
    if (kicks != kick0)
        kick0 = kicks, thump = 1.0f;
    thump *= fm_expf(-dt * 9.0f);
    for (i = 0; i < 11u; i++) {
        uint32_t c[3];
        uint16_t v;
        for (k = 0; k < 3u; k++) {
            ink[i][k] += ((float)(PAL[home][i] >> (16u - 8u * k) & 255u) - ink[i][k]) * fm_minf(1.0f, dt * .9f);
            c[k] = (uint32_t)(ink[i][k] + .5f);
        }
        v = (uint16_t)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
        out[i] = (uint16_t)(v << 8 | v >> 8);
    }
    bv += (-bank * 5.0f - bv * 2.6f) * dt;
    bank += bv * dt;
    pv += (-pit * 5.0f - pv * 2.8f) * dt;
    pit += pv * dt;
    yawn -= yawn * dt * .25f;
    lamp *= fm_expf(-dt * 1.5f);
    moon_k += ((float)moon - moon_k) * fm_minf(1.0f, dt * 1.5f);
    /* the columns */
    gx0 = (uint16_t)((uint32_t)(t * 3.0f) & 255u);
    for (i = 0; i < 3u; i++)
        cg[i] = (uint16_t)((uint32_t)(ft * CS[i]) & 1023u);
    for (x = 0; x < N; x++) {
        skyb[x] = (int16_t)(104.0f - 34.0f * fm_sinf(((float)x + t * 2.0f) * .0105f + .5f) - (float)x * .10f - st[x] * 1.5f);
        skyg[x] = (int16_t)(128.0f + st[x] * .8f);
        for (i = 0; i < 3u; i++) {
            float h = (float)CLOUD[i][((uint32_t)x + cg[i]) & 1023u] + fm_maxf(-9.0f, st[x] * (1.0f + .5f * (float)i)) + 4.0f * fm_sinf(((float)x + ft * CS[i]) * .02f + (float)i);
            top[i][x] = (int16_t)((float)CY[i] - h + .999f);
        }
    }
    for (k = 0; k < 14u; k++) {
        float e, c, hh;
        int32_t a, b;
        if (!puff[k].on)
            continue;
        e = t - puff[k].t;
        if (e > 16.5f) {
            puff[k].on = 0;
            continue;
        }
        c = puff[k].x - (ft - puff[k].f) * CS[puff[k].q];
        hh = puff[k].h * sm(e / 1.6f) * (1.0f - sm((e - 7.0f) / 9.0f));
        a = (int32_t)fm_maxf(0.0f, c - puff[k].w);
        b = (int32_t)fm_minf(239.0f, c + puff[k].w);
        for (x = a; x <= b; x++) {
            float d = ((float)x - c) / puff[k].w, q = 1.0f - d * d;
            int32_t y = q > 0.0f ? CY[puff[k].q] - (int32_t)(fm_sqrtf(q) * hh + 6.0f) : 999;
            if (y < top[puff[k].q][x])
                top[puff[k].q][x] = (int16_t)y;
        }
    }
    /* the aeroplane */
    yw = .50f + .78f * fm_sinf(t * .083f) + yawn;
    rl = bank + .05f * fm_sinf(t * .41f);
    pt = pit + .04f * fm_sinf(t * .29f) + .03f;
    tl = .30f + .10f * fm_sinf(t * .061f);
    cYw = fm_cosf(yw); sYw = fm_sinf(yw);
    cR = fm_cosf(rl); sR = fm_sinf(rl);
    cP = fm_cosf(pt); sP = fm_sinf(pt);
    cT = fm_cosf(tl); sT = fm_sinf(tl);
    OX = 120.0f + 5.0f * fm_sinf(t * .17f);
    OY = 88.0f - thump * 1.6f + 3.5f * fm_sinf(t * .53f) - pit * 10.0f;
    faces();
    for (i = 0; i < 140u; i++) {         /* what it leaves behind */
        uint32_t j = i % 70u;
        p3 o = turn(-.25f - (float)j * .055f, -.135f, i < 70u ? .40f : -.40f);
        smoke[i].x = (int16_t)fm_clampf(o.x, -99.0f, 999.0f);
        smoke[i].y = (int16_t)fm_clampf(o.y, -99.0f, 999.0f);
        smoke[i].z = (int16_t)fm_clampf(o.z * ZS, -32000.0f, 32000.0f);
        smoke[i].r = (int8_t)(.8f + (float)j * .05f);
        smoke[i].a = prob(1.0f - (float)j / 70.0f - .08f);
    }
    for (i = 0; i < 26u; i++) {
        uint32_t j = i % 13u;
        p3 o = turn(-.38f + (float)j * .088f, .045f, i < 13u ? .139f : -.139f);
        win[i].x = (int16_t)(o.x + .5f);
        win[i].y = (int16_t)(o.y + .5f);
        win[i].z = (int16_t)((o.z + .035f) * ZS);
        win[i].on = lamp > .05f && fm_fabsf((float)j - lampw) < 1.0f + lamp * 2.0f;
    }
    for (i = 0; i < 2u; i++) {
        p3 o = turn(-.5f, .08f, i ? -1.15f : 1.15f);
        tip[i].x = (int16_t)o.x;
        tip[i].y = (int16_t)o.y;
    }
}

static HOT void raster(int32_t y0)           /* rows y0 - 1 .. y0 + BAND into id, sh, zb */
{
    uint32_t i;
    int32_t lo = y0 - 1, hi = y0 + BAND, x, y;
    for (i = 0; i < ntri; i++) {
        int32_t ya = tri[i].y0 < lo ? lo : tri[i].y0, yb = tri[i].y1 > hi ? hi : tri[i].y1, x0 = tri[i].x0, x1 = tri[i].x1;
        float ax = tri[i].ax, bx = tri[i].bx, zx = tri[i].zx;
        uint8_t g = tri[i].g, s = tri[i].s;
        for (y = ya; y <= yb; y++) {
            float a = tri[i].a0 + ax * (float)x0 + tri[i].ay * (float)y, b = tri[i].b0 + bx * (float)x0 + tri[i].by * (float)y;
            float z = tri[i].z0 + zx * (float)x0 + tri[i].zy * (float)y;
            int32_t k = (y - lo) * N + x0;
            for (x = x0; x <= x1; x++, k++, a += ax, b += bx, z += zx)
                if (a >= -.01f && b >= -.01f && a + b <= 1.01f && (int32_t)z > zb[k]) {
                    zb[k] = (int16_t)z;
                    id[k] = g;
                    sh[k] = s;
                }
        }
    }
}
static AI int32_t edge(int32_t a, int32_t b, uint32_t g, int32_t z)
{
    return !id[a] || !id[b] || (id[a] != g && zb[a] < z) || (id[b] != g && zb[b] < z);
}
static HOT void rows(int32_t y0)
{
    int32_t x, y;
    /* clouds and sky, from the front */
    for (y = 0; y < BAND; y++) {
        int32_t Y = y + y0;
        uint8_t *o = ix + (y + 1) * N;
        const uint8_t *g = GRAIN + (((uint32_t)Y & 127u) << 8), *gb = GRAIN + (((uint32_t)(Y + 50) & 127u) << 8), *g1 = GRAIN + (((uint32_t)(Y + 77) & 127u) << 8),
                      *g2 = GRAIN + (((uint32_t)(Y + 154) & 127u) << 8);
        if (Y < 96) {                    /* (no cloud comes this high) */
            for (x = 0; x < N; x++) {
                int32_t d = Y - skyb[x] + 64;
                o[x] = d > 0 && T1[d > 199 ? 199 : d] > g[((uint32_t)x + gx0) & 255u];
            }
            continue;
        }
        for (x = 0; x < N; x++) {
            int32_t d;
            if ((d = Y - top[2][x]) >= 0)
                o[x] = NEAR_ | (d < 42 && C2[d] <= g2[((uint32_t)x + cg[2]) & 255u] ? 3u : d < 2 ? 3u : 5u);
            else if ((d = Y - top[1][x]) >= 0)
                o[x] = NEAR_ | (d < 32 && C0[d] <= g1[((uint32_t)x + cg[1]) & 255u] ? 3u : d < 2 ? 3u : 5u);
            else if ((d = Y - top[0][x]) >= 0)
                o[x] = d < 32 && C0[d] <= g[((uint32_t)x + cg[0]) & 255u] ? 3u : d < 2 ? 3u : 4u;
            else {
                uint8_t c;
                d = Y - skyb[x] + 64;
                c = d > 0 && T1[d > 199 ? 199 : d] > g[((uint32_t)x + gx0) & 255u];
                d = Y - skyg[x];
                if (c && d > 0 && T2[d > 63 ? 63 : d] > gb[((uint32_t)x + 90u + gx0) & 255u])
                    c = 2;
                o[x] = c;
            }
        }
    }
}
static HOT void skin(int32_t y0)
{
    int32_t x, y, k, lo = y0 - 1;
    for (y = y0 < 1 ? 1 : y0; y < y0 + BAND && y < N - 1; y++)
        for (x = pb[0], k = (y - lo) * N + x; x <= pb[1]; x++, k++) {
            uint32_t g = id[k], s, n;
            if (ix[k] & NEAR_)
                continue;
            if (!g) {
                if (id[k - 1] | id[k + 1] | id[k - N] | id[k + N])
                    ix[k] = 6;
                continue;
            }
            if (g != 1u && (edge(k - 1, k + 1, g, zb[k] - 80) || edge(k - N, k + N, g, zb[k] - 80))) {
                ix[k] = 7;
                continue;
            }
            s = sh[k];
            n = gr(x + 13, y + 40);
            ix[k] = s > 137u ? ((s - 137u) * 13u / 5u + 64u > n ? 7 : 8) : (s * 7u / 4u + 15u > n ? 8 : 9);
        }
}
static HOT void inks(uint16_t *px)
{
    int32_t k;
    for (k = 0; k < N * BAND; k++)
        px[k] = out[ix[k + N] & 15u];
}
void sky_put(uint16_t *px) { PLAT_FAR(inks)(px); }
void sky_draw(int32_t y0)
{
    int32_t x, y, k, lo = y0 - 1;
    uint32_t i;
    memset(id, 0, sizeof id);
    if (pb[3] >= y0 - 1 && pb[2] <= y0 + BAND) {
        memset(zb, 0x80, sizeof zb);     /* (far away) */
        PLAT_FAR(raster)(y0);
    }
    PLAT_FAR(rows)(y0);
    for (i = 0; i < 60u; i++)
        if (star[i].y >= y0 && star[i].y < y0 + BAND) {
            uint8_t *o = &ix[(star[i].y - lo) * N + star[i].x];
            float a = (float)star[i].a / 256.0f;
            if (!*o && fm_sinf(tt * (.4f + a) + a * 40.0f) > -.3f)
                *o = 3;
        }
    for (y = -15; y <= 15 && moon_on; y++)       /* the moon: the battery */
        if (36 + y >= y0 && 36 + y < y0 + BAND) {
            float w = fm_sqrtf(fm_maxf(0.0f, 225.0f - (float)(y * y))), lit = w * (1.0f - moon_k / 128.0f);
            for (x = -15; x <= 15; x++)
                if (x * x + y * y < 225)
                    ix[(36 + y - lo) * N + 196 + x] = (float)x > lit ? (gr(x * 13 / 10 + 80, y * 13 / 10 + 20) < 26u ? 2 : 3) : 5;
        }
    for (i = 0; i < 140u; i++) {
        int32_t a, b, r = smoke[i].r;
        if (smoke[i].y + r < y0 || smoke[i].y - r >= y0 + BAND)
            continue;
        for (a = -r; a <= r; a++)
            for (b = -1; b <= 1; b++) {
                x = smoke[i].x + b;
                y = smoke[i].y + a;
                if (x < 0 || x >= N || y < y0 || y >= y0 + BAND)
                    continue;
                k = (y - lo) * N + x;
                if (!(ix[k] & NEAR_) && smoke[i].a > gr(x + (int32_t)(ft * 60.0f), y) && !(id[k] && zb[k] > smoke[i].z))
                    ix[k] = 3;
            }
    }
    if (pb[3] >= y0 && pb[2] < y0 + BAND)
        PLAT_FAR(skin)(y0);
    for (i = 0; i < 26u; i++) {
        x = win[i].x;
        y = win[i].y;
        if (x < 1 || x >= N - 1 || y < y0 || y > y0 + BAND || y >= N - 1)
            continue;
        k = (y - lo) * N + x;
        if (zb[k] >= win[i].z || id[k] != 1)
            continue;
        if (y < y0 + BAND && !(ix[k] & NEAR_))
            ix[k] = win[i].on ? 10 : 6;
        if (win[i].on && y > y0 && !(ix[k - N] & NEAR_))
            ix[k - N] = 10;
    }
    if (lamp > .05f || fm_sinf(tt * 2.1f) > .93f)
        for (i = 0; i < 2u; i++) {
            int32_t r = (int32_t)(1.0f + lamp * 4.5f), a, b;
            for (a = -r; a <= r; a++)
                for (b = -r; b <= r; b++)
                    if ((a < 0 ? -a : a) * (b < 0 ? -b : b) < 2) {
                        x = tip[i].x + b;
                        y = tip[i].y + a;
                        if (x >= 0 && x < N && y >= y0 && y < y0 + BAND && !(ix[(y - lo) * N + x] & NEAR_))
                            ix[(y - lo) * N + x] = 10;
                    }
        }
}
