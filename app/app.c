/* SPDX-License-Identifier: MPL-2.0 */
/* FERNWEH: the panel, the screen, MIDI and the settings. The sound is in eng.h, the picture in sky.h. Part of the unity
 * build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#ifdef PLAT_HOST
#include <string.h>              /* the FM-1: memset and memcpy are felucca-bsp's (chip/libc.c) */
#endif
#include "fastmath.h"
#include "eng.h"
#include "sky.h"
#include "title.h"

/* --------------------------------------------------- the main loop -> the render --- */
#define NEV 64u
static volatile uint32_t evq[NEV], ev_w, ev_r;
enum { Q_ON = 1, Q_OFF, Q_ALLOFF };
static void ev_push(uint32_t what, uint32_t a, uint32_t b)
{
    uint32_t w = ev_w;
    if (w - ev_r >= NEV)
        return;
    evq[w % NEV] = what << 16 | a << 8 | b;
    __asm__ volatile("" ::: "memory");
    ev_w = w + 1u;
}
static volatile uint32_t ped_key, ped_midi;
static const uint8_t PDEF[NPAR] = {I_RHODES, D_OFF, 50, 50, 50, 50, 50, 50, 5, 1, 1};
static const uint8_t PMAX[NPAR] = {NINST - 1, NDRUM - 1, 100, 100, 100, 100, 100, 100, NHOME - 1, 1, 1};

static void midi_in(void)
{
    /* controllers 20..30: the settings in their order */
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xF0u, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        if (((pkt >> 8) & 0xFFu) >= 0xF0u)
            continue;
        if (st == 0x90u && d2)
            eng_on((int32_t)d1, d2);
        else if (st == 0x80u || st == 0x90u)
            eng_off((int32_t)d1);
        else if (st == 0xC0u && d1 < NINST)
            par[P_INST] = (uint8_t)d1;
        else if (st == 0xB0u) {
            if (d1 == 64u)
                ped_midi = d2 >= 64u;
            else if (d1 == 120u || d1 == 123u)
                eng_alloff(), ped_midi = 0;
            else if (d1 == 113u)
                eng_run = d2 >= 64u;
            else if (d1 >= 20u && d1 < 20u + NPAR) {
                uint32_t p = d1 - 20u;
                par[p] = (uint8_t)(PMAX[p] == 100u ? (d2 * 100u + 63u) / 127u : d2 * (PMAX[p] + 1u) / 128u);
            }
        }
    }
}
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t ped;
    midi_in();
    while (ev_r != ev_w) {
        uint32_t e = evq[ev_r % NEV], w = e >> 16, a = (e >> 8) & 0xFFu, b = e & 0xFFu;
        ev_r++;
        if (w == Q_ON)
            eng_on((int32_t)a, b);
        else if (w == Q_OFF)
            eng_off((int32_t)a);
        else
            eng_alloff();
    }
    ped = ped_key | ped_midi;
    if (ped != pedal)
        eng_pedal(ped);
    eng_render(lr, n, (float)master_q12 / 4096.0f);
}
void app_panic(void) { eng_panic(); }

/* --------------------------------------------------------------- settings --- */
#define SET_MAGIC 0x31574E46u            /* "FNW1" */
typedef struct {
    uint32_t magic;
    uint8_t par[NPAR];
    int8_t octave;
} settings_t;
static settings_t set;
static int32_t octave;
static uint8_t dirty;
void app_init(void)
{
    uint32_t i;
    int ok = plat_store_load(OBJ_SETTINGS, &set, sizeof set) == (int)sizeof set && set.magic == SET_MAGIC && set.octave >= -2 && set.octave <= 2;
    for (i = 0; ok && i < NPAR; i++)
        ok = set.par[i] <= PMAX[i];
    for (i = 0; i < NPAR; i++)
        par[i] = ok ? set.par[i] : PDEF[i];
    octave = ok ? set.octave : 0;
    eng_run = 0;
    eng_reset();
}
static int settings_save(void)
{
    uint32_t i;
    memset(&set, 0, sizeof set);
    set.magic = SET_MAGIC;
    for (i = 0; i < NPAR; i++)
        set.par[i] = par[i];
    set.octave = (int8_t)octave;
    return plat_store_save(OBJ_SETTINGS, &set, sizeof set);
}

/* ------------------------------------------------------------------ panel --- */
static const char *const INAME[NINST] = {"RHODES", "ORGAN", "STRINGS", "VOICES", "GUITAR", "SYNTH"};
static const char *const DNAME[NDRUM] = {"OFF", "MOTORIK", "KOSMISCHE"};
static const char *const HNAME[NHOME] = {"F", "G", "A", "B", "C", "D", "E"};
static const uint8_t HKEY[NHOME] = {0, 2, 4, 6, 7, 9, 11};      /* the first seven white keys: the home note, and the sky */
#define HKEYS (1u << 0 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 7 | 1u << 9 | 1u << 11)
static struct {
    uint32_t keys, btn, msg_until, frame_at, last, seen, boot;
    uint32_t glow[NKEYS];                /* until when each key shows a note of the loops */
    int16_t knote[NKEYS];                /* the note each held key plays: an octave change leaves no note behind */
    char msg[2][24];
    int8_t bar;                          /* the knob's value under it, 0..100; -1: none */
    uint8_t on;
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while ((*d++ = *s++))
        ;
}
static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}
void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.bar = -1;
    ui.msg_until = plat_ms() + 1600u;
    if (ann_on()) {
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        text_cat(t, " ");
        text_cat(t, ui.msg[1]);
        ann_say(t, 0, ANN_NOW);
    }
}
static void speak(void)
{
    char t[64];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". ");
        text_cat(t, INAME[par[P_INST]]);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}
static void knob_turn(uint32_t p, const char *name, int32_t e)
{
    char t[16];
    par[p] = (uint8_t)clamp((int32_t)par[p] + e * 2, 0, 100);
    dirty = 1;
    int_text(p == P_TEMPO ? (int32_t)eng_bpm() : par[p], t);
    app_say(name, t);
    ui.bar = (int8_t)par[p];
}
static void battery_say(void)
{
    static const char *const B[5] = {"EMPTY", "LOW", "GOOD", "FULL", "ON USB"};
    int b = plat_battery(), c = plat_battery_charging();
    app_say("BATTERY", c == 2 ? "CHARGING" : b < 0 || b > 4 ? "-" : B[b]);
}
static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, h, lit, show, ms = plat_ms();
    int32_t e;
    char t[8];
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t v = touch_vel(k), note = (uint32_t)(53 + (int32_t)k + 12 * octave);
            for (h = 0; h < NHOME; h++)
                if (HKEY[h] == k && par[P_HOME] != h) {
                    par[P_HOME] = (uint8_t)h;
                    dirty = 1;
                    app_say("HOME", HNAME[h]);
                }
            ui.knote[k] = (int16_t)note;
            ev_push(Q_ON, note, v);
            plat_midi_send(0x09u | 0x90u << 8 | note << 16 | v << 24, TO_USB);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            ev_push(Q_OFF, (uint32_t)ui.knote[k], 0);
            plat_midi_send(0x08u | 0x80u << 8 | (uint32_t)ui.knote[k] << 16, TO_USB);
        }
    }
    for (k = 0; k < NB; k++) {
        if (!(btn & ~ui.btn & 1u << k))
            continue;
        switch (k) {
        case B_PLAY: eng_run = !eng_run; break;
        case B_ARP:                      /* the drummer; he brings the rest along */
            par[P_DRUM] = (uint8_t)((par[P_DRUM] + 1u) % NDRUM);
            if (par[P_DRUM])
                eng_run = 1;
            dirty = 1;
            app_say("DRUMS", DNAME[par[P_DRUM]]);
            break;
        case B_SEQ: par[P_BASS] ^= 1u; dirty = 1; app_say("BASS LINE", par[P_BASS] ? "ON" : "OFF"); break;
        case B_REC: par[P_BACK] ^= 1u; dirty = 1; app_say("MY NOTES", par[P_BACK] ? "COME BACK" : "ONCE"); break;
        case B_HOME: battery_say(); break;
        case B_OCTDN: case B_OCTUP:
            octave = clamp(octave + (k == B_OCTUP ? 1 : -1), -2, 2);
            dirty = 1;
            t[0] = '+';
            int_text(octave, t + (octave > 0));
            app_say("OCTAVE", t);
            break;
        case B_SAVE:
            if (settings_save() == 0) {
                dirty = 0;
                app_say("SAVED", "");
            } else
                app_say("SAVE", "FAILED");
            break;
        default: break;                  /* SEL: the pedal, below */
        }
    }
    ped_key = btn >> B_SEL & 1u;
    if ((e = plat_enc(EN_PRESET)) != 0) {
        par[P_INST] = (uint8_t)(((int32_t)par[P_INST] + (e > 0 ? 1 : -1) + (int32_t)NINST) % (int32_t)NINST);
        dirty = 1;
        app_say("PLAYING", INAME[par[P_INST]]);
    }
    if ((e = plat_enc(EN_K1)) != 0)
        knob_turn(P_NOTES, "NOTES", e);
    if ((e = plat_enc(EN_K1 + 1)) != 0)
        knob_turn(P_LIGHT, "LIGHT", e);
    if ((e = plat_enc(EN_K1 + 2)) != 0)
        knob_turn(P_SPACE, "SPACE", e);
    if ((e = plat_enc(EN_K1 + 3)) != 0)
        knob_turn(P_TAPE, "TAPE", e);
    if ((e = plat_enc(EN_ALGO)) != 0)
        knob_turn(P_LEVEL, "DRUM LEVEL", e);
    if ((e = plat_enc(EN_SELECT)) != 0)
        knob_turn(P_TEMPO, "TEMPO", e);
    /* what sounds goes to the picture, and to the keys' lights */
    while (ui.seen != seen_w) {
        uint32_t s;
        int32_t n;
        if (seen_w - ui.seen > NSEEN)
            ui.seen = seen_w - NSEEN;
        s = seen[ui.seen++ % NSEEN];
        n = (int32_t)(s & 255u);
        sky_hit(n, (float)(s >> 8 & 255u) / 127.0f, s >> 16 & 1u);
        n -= 53 + 12 * octave;
        if (n >= 0 && n < (int32_t)NKEYS)
            ui.glow[n] = ms + 420u;
    }
    ui.keys = keys;
    ui.btn = btn;
    show = keys;
    for (k = 0; k < NKEYS; k++)
        if (ui.glow[k] > ms)
            show |= 1u << k;
    show |= 1u << HKEY[par[P_HOME] % NHOME];
    lit = (btn & (1u << B_SEL)) | (dirty ? 1u << B_SAVE : 0u) | (eng_run ? 1u << B_PLAY : 0u) | (par[P_DRUM] ? 1u << B_ARP : 0u)
          | (par[P_DRUM] && par[P_BASS] ? 1u << B_SEQ : 0u) | (par[P_BACK] ? 1u << B_REC : 0u);
    plat_glow(1);
    plat_leds(lit, show);
    plat_lights_mid(0, HKEYS & ~show);   /* the home keys stay half lit, easy to find */
}
void app_input_only(void) { input(); }

/* ----------------------------------------------------------------- screen --- */
void app_splash(void) { lcd_fill(0, 0, 240, 240, C_BLACK); }
static int32_t moon(uint32_t ms)         /* the moon is the battery: a thin one wants a cable; it waxes while it charges */
{
    static const int16_t M[5] = {36, 108, 180, 256, 256};
    int b = plat_battery(), c = plat_battery_charging();
    int32_t m = b < 0 || b > 4 ? 256 : M[b];
    if (c == 2) {
        int32_t lo = b >= 0 && b < 4 ? M[b] : 36;
        lo = lo > 180 ? 180 : lo;
        m = lo + (256 - lo) * clamp((int32_t)(ms % 5000u) - 1000, 0, 3000) / 3000;
    }
    return m;
}
static void title(int32_t y0, uint32_t k)        /* the name, over the first sky; k 0..256, through the grain */
{
    int32_t x, y, ox = (240 - (int32_t)TITLE_W) / 2 + 2, oy = 26;
    uint16_t c = sky_ink(3), s = (uint16_t)(c >> 8 | c << 8);
    for (y = 0; y < (int32_t)TITLE_H; y++)
        if (y + oy >= y0 && y + oy < y0 + BAND)
            for (x = 0; x < (int32_t)TITLE_W; x++)
                if ((TITLE[y * (int32_t)(TITLE_W / 8u) + (x >> 3)] >> (7 - (x & 7)) & 1) && sky_grain(x * 2 + 31, y * 2) < k)
                    cv_px[(y + oy - y0) * 240 + x + ox] = s;
}
void app_ui_init(void)
{
    touch_on(1);
    ui.boot = plat_ms();
    ui.on = 1;
}
void app_frame(void)
{
    uint32_t ms = plat_ms();
    int32_t y, k = 0;
    input();
    speak();
    if (ms - ui.frame_at < 45u)
        return;
    ui.frame_at = ms;
    if (ui.on) {                         /* the name: in, a while, out; or until something happens */
        uint32_t t = ms - ui.boot;
        if (ui.keys || ui.btn || ui.msg_until || eng_run)
            ui.on = 0;
        k = t < 400u ? 0 : t < 1400u ? (int32_t)(t - 400u) * 256 / 1000 : t < 4600u ? 256 : t < 5600u ? (int32_t)(5600u - t) * 256 / 1000 : -1;
        if (k < 0)
            ui.on = 0;
    }
    if (ui.msg_until && ms >= ui.msg_until)
        ui.msg_until = 0;
    {
        uint32_t d = ui.last ? ms - ui.last : 45u;
        ui.last = ms;
        sky_begin((float)(d > 150u ? 150u : d) * 0.001f, par[P_HOME], eng_run ? par[P_DRUM] : 0u, eng_kicks, ui.on ? -1 : moon(ms));
    }
    for (y = 0; y < 240; y += BAND) {
        sky_draw(y);                     /* (while the band before is still on its way to the panel) */
        cv_begin(240, BAND, C_BLACK);
        sky_put(cv_px);
        if (ui.on)
            title(y, (uint32_t)k);
        if (ui.msg_until && y < 72) {
            cv_text(12, 9 - y, &FONT_XS, ui.msg[0], sky_ink(3));
            cv_text(12, 24 - y, &FONT_B, ui.msg[1], sky_ink(3));
            if (ui.bar >= 0) {
                cv_rect(12, 50 - y, 80, 3, sky_ink(5));
                cv_rect(12, 50 - y, ui.bar * 80 / 100, 3, sky_ink(10));
            }
        }
        cv_blit(0, (uint32_t)y);
        if (y % 48 == 24)
            input();                     /* a key never waits for the picture */
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    static const char *const N[NPAR] = {"inst", "drum", "notes", "light", "space", "tape", "level", "tempo", "home", "back", "bass"};
    uint32_t i;
    for (i = 0; i < NPAR; i++)
        if (!strcmp(what, N[i])) {
            *got = par[i];
            return 1;
        }
    if (!strcmp(what, "sounding")) { *got = (int)eng_voices(); return 1; }
    if (!strcmp(what, "run")) { *got = (int)eng_run; return 1; }
    if (!strcmp(what, "kicks")) { *got = (int)eng_kicks; return 1; }
    if (!strcmp(what, "seen")) { *got = (int)seen_w; return 1; }
    if (!strcmp(what, "octave")) { *got = octave; return 1; }
    if (!strcmp(what, "dirty")) { *got = dirty; return 1; }
    return 0;
}
#endif
