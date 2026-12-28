/* SPDX-License-Identifier: MPL-2.0 */
/* The hologram: each instrument is a small 3D model, turned, lit and dithered to one bit in real time over its place
 * Drawn a band at a time into the canvas, with a depth buffer for the band. Main loop only. */
#pragma once
#define HW 240
#define HH 147
#define HB 49                            /* a band's rows */
static uint16_t hz[HW * HB] PLAT_POOL;   /* 1 / depth, scaled: nearer is more */
static uint8_t hs[HW * HB] PLAT_POOL;    /* what is there: 0 the place, else 1 + the shade 0..64; 255 an edge */
static struct {
    float cy, sy, cp, sp;                /* the turn and the tilt */
    float px, py, scale;                 /* the middle on the screen */
    int32_t y0;                          /* the band's first row */
} hv;
typedef struct { float x, y, z; } v3;

static void h_proj(v3 a, float *o)       /* -> screen x, y and 1 / depth */
{
    float x = a.x * hv.cy + a.z * hv.sy, z = a.z * hv.cy - a.x * hv.sy, y = a.y * hv.cp - z * hv.sp, d;
    z = z * hv.cp + a.y * hv.sp;
    d = 1.0f / (4.6f - z);
    o[0] = hv.px + x * d * hv.scale;
    o[1] = hv.py - y * d * hv.scale;
    o[2] = d;
}
static uint8_t h_ink = 255;              /* 255 an ivory line, 254 a dark one (between ivory keys) */
static void h_edge(const float *a, const float *b)
{
    float dx = b[0] - a[0], dy = b[1] - a[1], m = fm_maxf(fm_fabsf(dx), fm_fabsf(dy)), k;
    int32_t n = (int32_t)m + 1, i;
    k = 1.0f / (float)n;
    for (i = 0; i <= n; i++) {
        float t = (float)i * k;
        int32_t x = (int32_t)(a[0] + dx * t), y = (int32_t)(a[1] + dy * t + 100.0f) - 100 - hv.y0;
        uint32_t z = (uint32_t)((a[2] + (b[2] - a[2]) * t) * 160000.0f) + 220u;
        if (x >= 0 && x < HW && y >= 0 && y < HB && z >= hz[y * HW + x])
            hs[y * HW + x] = h_ink;
    }
}
enum { H_TWO = 1, H_NOEDGE = 2 };        /* seen from both sides; no outline */
/* a flat face, its corners counter-clockwise from outside; tone 0 (black lacquer) .. 1 (ivory) */
static void h_face(const v3 *v, uint32_t n, float tone, uint32_t fl)
{
    float s[16][3], ax, ay, az, bx, by, bz, nx, ny, nz, l, det, zx, zy, z0, area = 0.0f, lo = 1e9f, hi = -1e9f;
    int32_t y, y1, i, j, sh;
    if (n > 16u)
        return;
    for (i = 0; i < (int32_t)n; i++) {
        h_proj(v[i], s[i]);
        lo = fm_minf(lo, s[i][1]);
        hi = fm_maxf(hi, s[i][1]);
    }
    for (i = 0, j = (int32_t)n - 1; i < (int32_t)n; j = i++)
        area += s[j][0] * s[i][1] - s[i][0] * s[j][1];
    if (area >= 0.0f && !(fl & H_TWO))   /* (y grows downward: a face toward us turns the other way) */
        return;
    if (hi < (float)hv.y0 || lo >= (float)(hv.y0 + HB))
        return;
    ax = v[1].x - v[0].x; ay = v[1].y - v[0].y; az = v[1].z - v[0].z;
    bx = v[2].x - v[1].x; by = v[2].y - v[1].y; bz = v[2].z - v[1].z;
    nx = ay * bz - az * by; ny = az * bx - ax * bz; nz = ax * by - ay * bx;
    l = fm_rsqrtf(nx * nx + ny * ny + nz * nz + 1e-12f);
    if (area >= 0.0f)
        l = -l;
    /* the lamp: up, to the left, in front; it stands still while the model turns */
    l *= (nx * hv.cy + nz * hv.sy) * -0.42f + ny * 0.70f + (nz * hv.cy - nx * hv.sy) * 0.58f;
    l = 0.30f + 0.70f * fm_maxf(l, 0.0f);
    sh = (int32_t)(64.0f * (tone < 0.35f ? tone * l * 1.1f : fm_minf(tone * l * 1.22f, 1.0f)));
    /* depth over the face: 1 / z is flat on the screen */
    {
        uint32_t a = 0, b = 1, c = 2, q;
        float best = 0.0f;
        for (q = 2; q < n; q++) {
            float dd = fm_fabsf((s[q - 1][0] - s[0][0]) * (s[q][1] - s[0][1]) - (s[q][0] - s[0][0]) * (s[q - 1][1] - s[0][1]));
            if (dd > best)
                best = dd, b = q - 1, c = q;
        }
        det = (s[b][0] - s[a][0]) * (s[c][1] - s[a][1]) - (s[c][0] - s[a][0]) * (s[b][1] - s[a][1]);
        if (fm_fabsf(det) < 0.3f)
            return;
        zx = ((s[b][2] - s[a][2]) * (s[c][1] - s[a][1]) - (s[c][2] - s[a][2]) * (s[b][1] - s[a][1])) / det;
        zy = ((s[c][2] - s[a][2]) * (s[b][0] - s[a][0]) - (s[b][2] - s[a][2]) * (s[c][0] - s[a][0])) / det;
        z0 = s[a][2] - zx * s[a][0] - zy * s[a][1];
    }
    y = lo < (float)hv.y0 ? hv.y0 : (int32_t)lo;
    y1 = hi >= (float)(hv.y0 + HB) ? hv.y0 + HB - 1 : (int32_t)hi;
    for (; y <= y1; y++) {
        float fy = (float)y + 0.5f, x[16], t;
        uint32_t m = 0, p, q;
        for (i = 0, j = (int32_t)n - 1; i < (int32_t)n; j = i++)
            if ((s[i][1] > fy) != (s[j][1] > fy))
                x[m++] = s[i][0] + (fy - s[i][1]) * (s[j][0] - s[i][0]) / (s[j][1] - s[i][1]);
        for (p = 1; p < m; p++)
            for (q = p; q && x[q] < x[q - 1]; q--)
                t = x[q], x[q] = x[q - 1], x[q - 1] = t;
        for (p = 0; p + 1 < m; p += 2) {
            int32_t a = x[p] < 0.0f ? 0 : (int32_t)(x[p] + 0.5f), b = x[p + 1] > (float)HW ? HW : (int32_t)(x[p + 1] + 0.5f);
            uint16_t *zp = hz + (y - hv.y0) * HW;
            uint8_t *sp = hs + (y - hv.y0) * HW;
            float z = (z0 + zy * fy + zx * ((float)a + 0.5f)) * 160000.0f, dz = zx * 160000.0f;
            for (; a < b; a++, z += dz)
                if (z > (float)zp[a]) {
                    zp[a] = (uint16_t)z;
                    sp[a] = (uint8_t)(1 + sh);
                }
        }
    }
    h_ink = tone > 0.93f ? 254 : 255;
    if (!(fl & H_NOEDGE))
        for (i = 0, j = (int32_t)n - 1; i < (int32_t)n; j = i++)
            h_edge(s[j], s[i]);
    h_ink = 255;
}
/* a box, its top drawn in by tx and tz on each side; faces: bits top 1, bottom 2, front 4, back 8, left 16, right 32 */
static void h_box(float x0, float x1, float y0, float y1, float z0, float z1, float tx, float tz, float tone, uint32_t faces, uint32_t fl)
{
    v3 p[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1},
               {x0 + tx, y1, z0 + tz}, {x1 - tx, y1, z0 + tz}, {x1 - tx, y1, z1 - tz}, {x0 + tx, y1, z1 - tz}};
    static const uint8_t F[6][4] = {{7, 6, 5, 4}, {0, 1, 2, 3}, {3, 2, 6, 7}, {1, 0, 4, 5}, {0, 3, 7, 4}, {2, 1, 5, 6}};
    uint32_t i, k;
    for (i = 0; i < 6u; i++)
        if (faces >> i & 1u) {
            v3 q[4];
            for (k = 0; k < 4u; k++)
                q[k] = p[F[i][k]];
            h_face(q, 4, tone, fl);
        }
}
/* a side view (z, y), clockwise from the front seen from the right... drawn out along x: lids */
static void h_lid(const float (*zy)[2], uint32_t n, float x0, float x1, float inset, float tone)
{
    v3 a[12], b[12], q[4];
    uint32_t i;
    for (i = 0; i < n; i++) {
        float up = (zy[i][1] - zy[0][1]) * inset;
        a[i].x = x1 - up; a[i].y = zy[i][1]; a[i].z = zy[i][0];
        b[n - 1u - i].x = x0 + up; b[n - 1u - i].y = zy[i][1]; b[n - 1u - i].z = zy[i][0];
    }
    for (i = 0; i + 1u < n; i++) {
        q[0] = b[n - 1u - i]; q[1] = a[i]; q[2] = a[i + 1u]; q[3] = b[n - 2u - i];
        h_face(q, 4, tone, H_NOEDGE);
        if (i == 0u || i + 2u == n) {
            float s[2][3];
            h_proj(q[2], s[0]); h_proj(q[3], s[1]);
            h_edge(s[0], s[1]);
        }
    }
    h_face(a, n, tone, 0);
    h_face(b, n, tone, 0);
}
static void h_line(v3 a, v3 b)
{
    float s[2][3];
    h_proj(a, s[0]);
    h_proj(b, s[1]);
    h_edge(s[0], s[1]);
}
/* the 27 keys from x0 to x1, their tops at y, from z0 (back) to z1 */
static void h_keys(uint32_t held, float x0, float x1, float y, float z0, float z1, float nat, float shp)
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS, AT[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};
    float w = (x1 - x0) / 16.0f;
    uint32_t i;
    for (i = 0; i < 16u; i++) {
        uint32_t on = held >> WK[i] & 1u;
        float a = x0 + w * (float)i, d = on ? 0.055f : 0.0f;
        h_box(a, a + w, y - 0.09f - d, y - d, z0, z1, 0.0f, 0.0f, on ? (nat > 0.5f ? 0.22f : 1.0f) : nat, 5u | (on ? 48u : 0u), 0);
    }
    for (i = 0; i < 11u; i++) {
        uint32_t on = held >> BK[i] & 1u;
        float a = x0 + w * (float)(AT[i] + 1u), d = on ? 0.04f : 0.0f;
        h_box(a - w * 0.31f, a + w * 0.31f, y - 0.01f, y + 0.06f - d, z0, z0 + (z1 - z0) * 0.60f, 0.008f, 0.0f, on ? (shp > 0.5f ? 0.2f : 1.0f) : shp, 53u, on ? 0 : H_NOEDGE);
    }
}
static void h_legs(float x, float z0, float z1, float y0, float y1, float splay, float w, float tone)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        float sx = i & 1u ? 1.0f : -1.0f, z = i & 2u ? z1 : z0, a = sx * x, b = sx * (x + splay);
        v3 p[8] = {{b - w * .6f, y0, z - w * .6f}, {b + w * .6f, y0, z - w * .6f}, {b + w * .6f, y0, z + w * .6f}, {b - w * .6f, y0, z + w * .6f},
                   {a - w, y1, z - w}, {a + w, y1, z - w}, {a + w, y1, z + w}, {a - w, y1, z + w}}, q[4];
        static const uint8_t F[4][4] = {{3, 2, 6, 7}, {1, 0, 4, 5}, {0, 3, 7, 4}, {2, 1, 5, 6}};
        uint32_t f, k;
        for (f = 0; f < 4u; f++) {
            for (k = 0; k < 4u; k++)
                q[k] = p[F[f][k]];
            h_face(q, 4, tone, 0);
        }
    }
}
/* a knob on a panel that rises toward the back by m: a disc and its mark; r its size, a where it points (turns) */
static void h_knob(float x, float y, float z, float m, float r, float a)
{
    v3 q[8];
    uint32_t i;
    float k = 1.0f / fm_sqrtf(1.0f + m * m);
    for (i = 0; i < 8u; i++) {
        float t = 6.2831853f * ((float)i + .5f) / 8.0f, d = -fm_sinf(t) * r * k;
        q[i].x = x + r * fm_cosf(t);
        q[i].z = z + d;
        q[i].y = y - d * m + .02f;
    }
    h_face(q, 8, .92f, H_NOEDGE);
    h_ink = 254;
    {
        float s = fm_sin_turns(a) * r, c = -fm_sin_turns(a + .25f) * r * k;
        h_line((v3){x, y + .03f, z}, (v3){x + s, y - c * m + .03f, z + c});
    }
    h_ink = 255;
}
static float h_t, h_lev;                 /* seconds; the sound's level */
/* DREAMS's: a mirror ball on its thread, each mirror catching the light in its turn, and beams that breathe with the kick */
static void h_ball(void)
{
    enum { LAT = 9, LON = 16 };
    static const float cx = 0.0f, cy = .08f, rad = .80f;
    float sy[LAT + 1], cr[LAT + 1], cs[LON + 1], sn[LON + 1];
    uint32_t i, j;
    for (i = 0; i <= LAT; i++) {
        float a = 3.1415927f * ((float)i / (float)LAT * .96f + .02f - .5f);
        sy[i] = cy + rad * fm_sinf(a);
        cr[i] = rad * fm_cosf(a);
    }
    for (j = 0; j <= LON; j++) {
        float a = (float)(j % LON) / (float)LON;
        cs[j] = fm_sin_turns(a + .25f >= 1.0f ? a - .75f : a + .25f);
        sn[j] = fm_sin_turns(a);
    }
    for (i = 0; i < LAT; i++)
        for (j = 0; j < LON; j++) {
            uint32_t h = (i * 73u + j * 151u) * 2654435761u >> 16;
            float p = h_t * (.35f + .4f * (float)(h & 7u) * .125f) + (float)(h & 255u) * (1.0f / 256.0f), g;
            v3 q[4];
            p -= fm_floorf(p);
            g = p < .12f ? 1.0f : .20f + .62f * (float)(h >> 8 & 15u) * (1.0f / 15.0f);
            q[0].x = cx + cr[i] * cs[j + 1]; q[0].y = sy[i]; q[0].z = cr[i] * sn[j + 1];
            q[1].x = cx + cr[i] * cs[j]; q[1].y = sy[i]; q[1].z = cr[i] * sn[j];
            q[2].x = cx + cr[i + 1] * cs[j]; q[2].y = sy[i + 1]; q[2].z = cr[i + 1] * sn[j];
            q[3].x = cx + cr[i + 1] * cs[j + 1]; q[3].y = sy[i + 1]; q[3].z = cr[i + 1] * sn[j + 1];
            h_face(q, 4, g, 0);
        }
    h_line((v3){cx, cy + rad, 0}, (v3){cx, 2.2f, 0});
    h_box(cx - .07f, cx + .07f, cy + rad - .02f, cy + rad + .07f, -.07f, .07f, .02f, .02f, .9f, 61, 0);
    for (i = 0; i < 14u; i++) {          /* the beams: from its skin out, dashed, turning the other way */
        float a = (float)i * .0714f + h_t * .021f, e = ((float)(i * 5u % 7u) - 3.0f) * .20f, c, s, k, len = 1.02f + .95f * h_lev + .25f * (float)(i * 3u % 5u) * .2f;
        a -= fm_floorf(a);
        s = fm_sin_turns(a);
        c = fm_sin_turns(a + .25f >= 1.0f ? a - .75f : a + .25f);
        for (k = 1.08f; k < len; k += .13f)
            h_line((v3){c * k, cy + e * k, s * k}, (v3){c * (k + .07f), cy + e * (k + .07f), s * (k + .07f)});
    }
}
static void h_model(uint32_t v, uint32_t held)
{
    float x;
    uint32_t i;
    switch (v) {
    case V_DREAMS: h_ball(); break;
    case V_RHODES: {                      /* the domed lid, chromed legs */
        static const float P[8][2] = {{.10f, .08f}, {.12f, .24f}, {.05f, .36f}, {-.08f, .42f}, {-.36f, .42f}, {-.50f, .35f}, {-.56f, .22f}, {-.56f, .08f}};
        h_box(-1.08f, 1.08f, -.13f, .03f, -.58f, .50f, 0, 0, .16f, 63, 0);
        h_box(-1.08f, 1.08f, .03f, .15f, .10f, .15f, 0, 0, 1.0f, 5, 0);
        h_box(-1.08f, -1.0f, .03f, .13f, .15f, .50f, 0, 0, .16f, 53, 0);
        h_box(1.0f, 1.08f, .03f, .13f, .15f, .50f, 0, 0, .16f, 53, 0);
        h_keys(held, -1.0f, 1.0f, .10f, .15f, .48f, 1.0f, .05f);
        h_lid(P, 8, -1.07f, 1.07f, .10f, .34f);
        for (i = 0; i < 3u; i++)
            h_box(-.95f + .1f * (float)i, -.91f + .1f * (float)i, .07f, .11f, .15f, .18f, 0, 0, .1f, 5, 0);
        h_legs(.94f, -.44f, .36f, -.86f, -.13f, .10f, .035f, 1.0f);
        h_line((v3){0, -.13f, .1f}, (v3){0, -.84f, .1f});
        h_box(-.09f, .09f, -.88f, -.84f, .06f, .24f, 0, 0, .9f, 53, 0);
        break;
    }
    case V_WURLI: {                       /* a moulded shell with two loudspeakers, splayed legs */
        static const float P[7][2] = {{.12f, .04f}, {.10f, .13f}, {-.12f, .34f}, {-.24f, .38f}, {-.40f, .36f}, {-.52f, .24f}, {-.54f, .04f}};
        h_box(-1.08f, 1.08f, -.10f, .03f, -.56f, .52f, -.0f, 0, .20f, 63, 0);
        h_box(-1.08f, -1.0f, .03f, .12f, .12f, .52f, 0, 0, .75f, 53, 0);
        h_box(1.0f, 1.08f, .03f, .12f, .12f, .52f, 0, 0, .75f, 53, 0);
        h_keys(held, -1.0f, 1.0f, .09f, .13f, .50f, 1.0f, .05f);
        h_lid(P, 7, -1.07f, 1.07f, .16f, .78f);
        for (i = 0; i < 2u; i++) {       /* on the slope: y = .13 + (z - .10) * -.9545 */
            v3 q[10];
            uint32_t k;
            float cx = i ? .48f : -.48f;
            for (k = 0; k < 10u; k++) {
                float a = 6.2831853f * (float)k / 10.0f, z = -.01f + .075f * -fm_sinf(a);
                q[k].x = cx + .24f * fm_cosf(a);
                q[k].z = z + .012f;
                q[k].y = .13f + (z - .10f) * -.9545f + .012f;
            }
            h_face(q, 10, .03f, 0);
            for (k = 0; k < 5u; k++)
                h_line((v3){cx - .16f + .08f * (float)k, .13f + (.035f - .10f) * -.9545f + .02f, .055f}, (v3){cx - .16f + .08f * (float)k, .13f + (-.055f - .10f) * -.9545f + .02f, -.035f});
        }
        h_legs(.86f, -.40f, .30f, -.86f, -.10f, .24f, .04f, .45f);
        break;
    }
    case V_HAM: {                        /* a console: two manuals, drawbars, side panels, a pedalboard */
        h_box(-1.12f, 1.12f, .02f, .10f, -.42f, .62f, 0, 0, .42f, 63, 0);
        h_keys(0, -.92f, .92f, .17f, .30f, .58f, 1.0f, .05f);
        h_box(-1.12f, -.92f, .10f, .20f, .28f, .60f, 0, 0, .45f, 53, 0);
        h_box(.92f, 1.12f, .10f, .20f, .28f, .60f, 0, 0, .45f, 53, 0);
        h_box(-1.12f, 1.12f, .10f, .24f, -.42f, .28f, 0, 0, .40f, 63, 0);
        h_keys(held, -.92f, .92f, .31f, -.02f, .27f, 1.0f, .05f);
        h_box(-1.12f, -.92f, .24f, .34f, -.04f, .28f, 0, 0, .45f, 53, 0);
        h_box(.92f, 1.12f, .24f, .34f, -.04f, .28f, 0, 0, .45f, 53, 0);
        h_box(-1.12f, 1.12f, .24f, .46f, -.42f, -.04f, 0, 0, .45f, 63, 0);
        for (i = 0; i < 18u; i++) {      /* the drawbars, some further out */
            static const uint8_t O[9] = {8, 8, 8, 4, 2, 1, 1, 2, 3};
            float a = -.62f + .064f * (float)i + (i > 8u ? .10f : 0.0f), o = .012f * (float)O[i % 9u];
            h_box(a, a + .045f, .30f, .36f, -.04f, .0f + o, 0, 0, (i % 9u) == 4u || (i % 9u) == 6u || (i % 9u) == 7u ? .1f : 1.0f, 53, H_NOEDGE);
        }
        for (i = 0; i < 4u; i++)
            h_box(.70f + .05f * (float)i, .73f + .05f * (float)i, .36f, .41f, -.04f, -.01f, 0, 0, i & 1u ? .2f : 1.0f, 5, 0);
        h_box(-1.10f, -1.0f, -.86f, .02f, -.36f, -.26f, 0, 0, .42f, 60, 0);
        h_box(1.0f, 1.10f, -.86f, .02f, -.36f, -.26f, 0, 0, .42f, 60, 0);
        h_box(-1.10f, -1.0f, -.86f, .02f, .46f, .56f, 0, 0, .42f, 60, 0);
        h_box(1.0f, 1.10f, -.86f, .02f, .46f, .56f, 0, 0, .42f, 60, 0);
        h_box(-1.0f, 1.0f, -.86f, .02f, -.36f, -.30f, 0, 0, .22f, 12, 0);
        for (i = 0; i < 13u; i++)
            h_box(-.72f + .115f * (float)i, -.67f + .115f * (float)i, -.84f, -.78f, -.28f, .40f, 0, 0, i % 7u == 1u || i % 7u == 3u || i % 7u == 6u ? .15f : .75f, 53, H_NOEDGE);
        break;
    }
    case V_MOOG: {                       /* a wooden case, two wheels, and the panel that stands up */
        const float m = 1.55f, y0 = .16f, z0 = .02f;
        h_box(-1.06f, 1.06f, -.14f, .04f, -.62f, .56f, 0, 0, .50f, 63, 0);
        h_box(-1.06f, -.98f, .04f, .16f, -.62f, .56f, 0, 0, .55f, 53, 0);
        h_box(.98f, 1.06f, .04f, .16f, -.62f, .56f, 0, 0, .55f, 53, 0);
        h_box(-.98f, -.74f, .04f, .09f, .06f, .54f, 0, 0, .10f, 5, 0);
        h_box(-.93f, -.88f, .09f, .15f, .20f, .44f, 0, .06f, .95f, 53, 0);
        h_box(-.84f, -.79f, .09f, .15f, .20f, .44f, 0, .06f, .95f, 53, 0);
        h_keys(held, -.74f, .98f, .11f, .10f, .53f, 1.0f, .05f);
        {
            v3 q[4] = {{-.98f, y0, z0}, {.98f, y0, z0}, {.98f, y0 + .52f * m, z0 - .52f}, {-.98f, y0 + .52f * m, z0 - .52f}};
            v3 b[4] = {{.98f, y0, z0 - .12f}, {-.98f, y0, z0 - .12f}, {-.98f, y0 + .52f * m, z0 - .60f}, {.98f, y0 + .52f * m, z0 - .60f}};
            v3 e[4];
            h_face(q, 4, .10f, 0);
            h_face(b, 4, .30f, 0);
            for (i = 0; i < 2u; i++) {
                e[0] = i ? q[1] : b[1]; e[1] = i ? b[0] : q[0]; e[2] = i ? b[3] : q[3]; e[3] = i ? q[2] : b[2];
                h_face(e, 4, .55f, 0);
            }
            e[0] = q[3]; e[1] = q[2]; e[2] = b[3]; e[3] = b[2];
            h_face(e, 4, .6f, 0);
        }
        for (i = 0; i < 27u; i++) {      /* controllers, three oscillators, the mixer, the filter over the contour */
            float cx = -.84f + .205f * (float)(i % 9u), d = .10f + .155f * (float)(i / 9u);
            if (i == 0u || i == 9u || i == 26u)
                continue;
            h_knob(cx, y0 + d * m, z0 - d, m, i % 9u == 4u ? .040f : .062f, (float)(i * 37u % 10u) * .08f - .4f);
        }
        for (x = -.53f; x < .9f; x += .41f)
            h_line((v3){x - .01f, y0 + .03f * m + .012f, z0 - .03f}, (v3){x - .01f, y0 + .49f * m + .012f, z0 - .49f});
        break;
    }
    case V_PROPH: {                      /* walnut ends, a long black panel full of knobs */
        const float m = .42f, y0 = .14f, z0 = .06f;
        h_box(-1.14f, 1.14f, -.12f, .04f, -.66f, .54f, 0, 0, .20f, 63, 0);
        for (i = 0; i < 2u; i++) {       /* the ends follow the panel */
            float a = i ? 1.06f : -1.14f, b = i ? 1.14f : -1.06f;
            v3 s0[5] = {{b, -.12f, .56f}, {b, -.12f, -.68f}, {b, .46f, -.68f}, {b, .18f, .04f}, {b, .14f, .56f}}, s1[5];
            v3 t0[4] = {{a, .18f, .04f}, {b, .18f, .04f}, {b, .46f, -.68f}, {a, .46f, -.68f}}, t1[4] = {{a, .14f, .56f}, {b, .14f, .56f}, {b, .18f, .04f}, {a, .18f, .04f}};
            v3 f0[4] = {{a, -.12f, .56f}, {b, -.12f, .56f}, {b, .14f, .56f}, {a, .14f, .56f}};
            uint32_t k;
            for (k = 0; k < 5u; k++)
                s1[4u - k] = s0[k], s1[4u - k].x = a;
            h_face(s0, 5, .58f, 0);
            h_face(s1, 5, .58f, 0);
            h_face(t0, 4, .6f, 0);
            h_face(t1, 4, .6f, 0);
            h_face(f0, 4, .5f, 0);
        }
        h_box(-1.06f, -.84f, .04f, .08f, .08f, .52f, 0, 0, .10f, 5, 0);
        h_box(-1.02f, -.97f, .08f, .13f, .18f, .42f, 0, .06f, .95f, 53, 0);
        h_box(-.93f, -.88f, .08f, .13f, .18f, .42f, 0, .06f, .95f, 53, 0);
        h_keys(held, -.84f, 1.06f, .10f, .10f, .51f, 1.0f, .05f);
        {
            v3 q[4] = {{-1.06f, y0, z0}, {1.06f, y0, z0}, {1.06f, y0 + .70f * m, z0 - .70f}, {-1.06f, y0 + .70f * m, z0 - .70f}};
            v3 b[4] = {{1.06f, -.12f, -.66f}, {-1.06f, -.12f, -.66f}, {-1.06f, .43f, -.66f}, {1.06f, .43f, -.66f}};
            h_face(q, 4, .10f, 0);
            h_face(b, 4, .2f, 0);
        }
        for (i = 0; i < 39u; i++) {
            float cx = -.95f + .158f * (float)(i % 13u), d = .13f + .20f * (float)(i / 13u);
            if (i == 26u || i == 27u || i == 5u || i == 18u)
                continue;
            h_knob(cx, y0 + d * m, z0 - d, m, .050f, (float)(i * 53u % 11u) * .07f - .38f);
        }
        for (i = 0; i < 8u; i++)         /* the programs' buttons */
            h_box(-.95f + .075f * (float)i, -.90f + .075f * (float)i, y0 + .60f * m, y0 + .60f * m + .04f, z0 - .63f, z0 - .57f, 0, 0, i == 2u ? 1.0f : .6f, 5, 0);
        break;
    }
    case V_PIANET: {                     /* a slim dark case, its lid flat with a rounded front, on thin tubes */
        static const float P[6][2] = {{.12f, .05f}, {.115f, .15f}, {.08f, .20f}, {.02f, .22f}, {-.42f, .24f}, {-.44f, .05f}};
        h_box(-1.08f, 1.08f, -.10f, .03f, -.46f, .52f, 0, 0, .30f, 63, 0);
        h_box(-1.08f, -1.0f, .03f, .13f, .12f, .52f, 0, 0, .34f, 53, 0);
        h_box(1.0f, 1.08f, .03f, .13f, .12f, .52f, 0, 0, .34f, 53, 0);
        h_keys(held, -1.0f, 1.0f, .10f, .13f, .50f, 1.0f, .05f);
        h_lid(P, 6, -1.08f, 1.08f, .0f, .62f);
        for (i = 0; i < 2u; i++) {       /* two lines along the lid, and its one knob */
            float z = i ? -.10f : -.05f;
            h_line((v3){-1.06f, .235f - z * .04f, z}, (v3){1.06f, .235f - z * .04f, z});
        }
        h_knob(.90f, .225f, .03f, -.04f, .045f, .1f);
        for (i = 0; i < 2u; i++) {
            float a = i ? .90f : -.90f;
            h_box(a - .02f, a + .02f, -.86f, -.10f, -.36f, -.32f, 0, 0, 1.0f, 60, H_NOEDGE);
            h_box(a - .02f, a + .02f, -.86f, -.10f, .36f, .40f, 0, 0, 1.0f, 60, H_NOEDGE);
            h_line((v3){a, -.62f, -.34f}, (v3){a, -.62f, .38f});
        }
        h_line((v3){-.90f, -.62f, -.34f}, (v3){.90f, -.62f, -.34f});
        break;
    }
    case V_JUNO: {                       /* a flat slab: sliders in groups, a bright stripe over them, buttons, a bender */
        const float m = .10f, y0 = .13f, z0 = .08f;
        h_box(-1.16f, 1.16f, -.12f, .04f, -.62f, .54f, 0, 0, .24f, 63, 0);
        h_box(-1.16f, -1.12f, .04f, .16f, -.62f, .54f, 0, 0, .34f, 53, 0);
        h_box(1.12f, 1.16f, .04f, .16f, -.62f, .54f, 0, 0, .34f, 53, 0);
        {
            v3 q[4] = {{-1.12f, y0, z0}, {1.12f, y0, z0}, {1.12f, y0 + .70f * m, z0 - .70f}, {-1.12f, y0 + .70f * m, z0 - .70f}};
            v3 f[4] = {{-1.12f, .04f, z0}, {1.12f, .04f, z0}, {1.12f, y0, z0}, {-1.12f, y0, z0}};
            v3 s[4] = {{-1.12f, y0 + .54f * m + .008f, z0 - .54f}, {1.12f, y0 + .54f * m + .008f, z0 - .54f},
                       {1.12f, y0 + .60f * m + .008f, z0 - .60f}, {-1.12f, y0 + .60f * m + .008f, z0 - .60f}};
            h_face(q, 4, .12f, 0);
            h_face(f, 4, .12f, 0);
            h_face(s, 4, .90f, H_NOEDGE);
        }
        for (i = 0; i < 19u; i++) {      /* the sliders, each in its slot at a height of its own */
            float a = -.98f + .096f * (float)i + (float)((i > 1u) + (i > 5u) + (i > 6u) + (i > 11u) + (i > 12u) + (i > 16u)) * .035f;
            float d = .27f + .018f * (float)(i * 29u % 11u);
            h_line((v3){a, y0 + .24f * m + .006f, z0 - .24f}, (v3){a, y0 + .49f * m + .006f, z0 - .49f});
            h_box(a - .026f, a + .026f, y0 + d * m, y0 + d * m + .04f, z0 - d - .022f, z0 - d + .022f, 0, 0, 1.0f, 53, H_NOEDGE);
        }
        for (i = 0; i < 16u; i++)        /* the patches' buttons */
            h_box(-.40f + .092f * (float)i, -.335f + .092f * (float)i, y0 + .1f * m, y0 + .1f * m + .035f, z0 - .15f, z0 - .08f, 0, 0, i == 3u ? 1.0f : .55f, 5, 0);
        h_box(-1.12f, -.86f, .04f, .08f, .08f, .52f, 0, 0, .12f, 5, 0);
        h_box(-1.03f, -.95f, .08f, .15f, .28f, .34f, .01f, .01f, 1.0f, 53, 0);
        h_keys(held, -.86f, 1.12f, .11f, .10f, .51f, 1.0f, .05f);
        break;
    }
    case V_CP: {                         /* the electric grand: its curve, the harp of strings, the lid up on its stick */
        static const float Q[9][2] = {{-1.08f, .12f}, {1.08f, .12f}, {1.08f, -.18f}, {.84f, -.42f}, {.40f, -.56f}, {.10f, -.80f}, {-.20f, -1.02f}, {-.70f, -1.10f}, {-1.08f, -1.0f}};
        v3 t[9], u[9], l[9], q[4];
        const float cz = .30f, ca = .72f, sa = .69f;   /* (moved forward: it turns about its middle) */
        for (i = 0; i < 9u; i++) {
            float w = Q[i][0] + 1.08f;
            t[i].x = u[i].x = Q[i][0];
            t[i].z = u[i].z = l[i].z = Q[i][1] + cz;
            t[i].y = .16f;
            u[i].y = -.13f;
            l[i].x = -1.08f + w * ca;
            l[i].y = .17f + w * sa;
        }
        for (i = 1; i < 9u; i++) {
            uint32_t n = (i + 1u) % 9u;
            q[0] = u[i]; q[1] = u[n]; q[2] = t[n]; q[3] = t[i];
            h_face(q, 4, .22f, i >= 2u && i < 8u ? H_NOEDGE : 0);
        }
        h_face(t, 9, .12f, 0);
        for (i = 0; i < 9u; i++)
            h_line(u[i], u[(i + 1u) % 9u]);
        for (i = 0; i < 15u; i++) {      /* the strings */
            float a = -1.0f + .135f * (float)i, z = i < 5u ? -.98f : i < 8u ? -.90f + .10f * (float)(i - 4u) : -.52f + .05f * (float)(i - 8u);
            h_line((v3){a, .17f, .04f + cz}, (v3){a, .17f, z + cz});
        }
        h_face(l, 9, .42f, H_TWO);
        h_line((v3){.98f, .16f, -.2f + cz}, (v3){.40f, 1.19f, -.2f + cz});
        h_box(-1.08f, 1.08f, -.13f, .03f, .12f + cz, .50f + cz, 0, 0, .22f, 55, 0);
        h_box(-1.08f, -1.0f, .03f, .13f, .12f + cz, .50f + cz, 0, 0, .22f, 53, 0);
        h_box(1.0f, 1.08f, .03f, .13f, .12f + cz, .50f + cz, 0, 0, .22f, 53, 0);
        h_keys(held, -1.0f, 1.0f, .10f, .14f + cz, .48f + cz, 1.0f, .05f);
        h_legs(.92f, -.62f + cz, .36f + cz, -.86f, -.13f, .0f, .045f, .6f);
        break;
    }
    }
}
static const uint8_t H_BAYER[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
                                      {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25}, {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
/* the whole picture, from row y0: t seconds; born 0..1 how far the model has come up; lev the sound */
static void holo(int32_t y0, uint32_t v, uint32_t held, float t, float born, float lev, uint16_t ink, uint16_t paper)
{
    /* each model's size and its middle's height */
    static const float SZ[NVOICES] = {318, 372, 425, 425, 425, 385, 352, 368, 330}, MY[NVOICES] = {82, 74, 64, 64, 60, 60, 88, 76, 76};
    static uint32_t rnd = 77u;
    float yaw = -.36f + .60f * fm_sin_turns(t * .075f - fm_floorf(t * .075f)) + (1.0f - born) * (1.0f - born) * 7.0f, tilt = .42f + .07f * fm_sin_turns(t * .11f - fm_floorf(t * .11f));
    uint16_t si = swap16(ink), sp = swap16(paper);
    int32_t b, x, y, tear = -1, tw = 0, bar = (int32_t)(t * 30.0f) % 200;
    h_t = t;
    h_lev = lev;
    if (v == V_DREAMS) {                 /* it hangs, and turns one way */
        yaw = 6.2831853f * (t * .045f - fm_floorf(t * .045f)) + (1.0f - born) * (1.0f - born) * 7.0f;
        tilt = .16f;
    }
    hv.cy = fm_cosf(yaw);
    hv.sy = fm_sinf(yaw);
    hv.cp = fm_cosf(tilt);
    hv.sp = fm_sinf(tilt);
    hv.px = (float)HW * .5f;
    hv.py = MY[v] + 1.8f * fm_sin_turns(t * .21f - fm_floorf(t * .21f)) - lev * 2.5f;
    hv.scale = SZ[v];
    rnd = rnd * 1664525u + 1013904223u;
    if ((rnd >> 24) < 7u || born < 0.9f) {   /* now and then the picture tears */
        tear = (int32_t)(rnd >> 8 & 127u);
        tw = (int32_t)(rnd >> 16 & 7u) - 3;
    }
    for (b = 0; b < HH; b += HB) {
        hv.y0 = b;
        memset(hz, 0, sizeof hz);
        memset(hs, 0, sizeof hs);
        h_model(v, held);
        cv_begin(HW, HB, paper);
        for (y = 0; y < HB; y++) {
            int32_t Y = y + b, off = Y >= tear && Y < tear + 9 ? tw : 0;
            uint16_t *o = cv_px + y * HW;
            /* the model comes up out of the projector, row by row */
            int32_t row = Y - (int32_t)((1.0f - born) * 150.0f);
            int32_t scan = Y - bar >= 0 && Y - bar < 5 ? 14 : 0, dim = (Y + (int32_t)(t * 9.0f)) % 4 == 0 ? 9 : 0;
            for (x = 0; x < HW; x++) {
                int32_t sx = x + off, s = row >= 0 && sx >= 0 && sx < HW ? hs[y * HW + sx] : 0, th = H_BAYER[Y & 7][x & 7];
                uint16_t c = sp;
                if (row >= 0 && row < 3 && s)
                    s = 255;
                if (s >= 254)
                    c = s == 255 ? si : sp;
                else if (s)
                    c = s - 1 - dim + scan > th ? si : sp;
                o[x] = c;
            }
        }
        cv_blit(0, (uint32_t)(y0 + b));
    }
}
