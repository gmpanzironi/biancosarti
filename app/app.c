/* SPDX-License-Identifier: MPL-2.0 */
/* BIANCOSARTI: the panel, the screen, MIDI and the settings. The sound is in ep.h. Part of the unity build
 * (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#ifdef PLAT_HOST
#include <string.h>              /* the FM-1: memset and memcpy are felucca-bsp's (chip/libc.c) */
#endif
#include "fastmath.h"
#include "ep.h"
#include "dreams.h"
#include "names.h"

/* --------------------------------------------------- the main loop -> the render --- */
#define NEV 64u
static volatile uint32_t evq[NEV], ev_w, ev_r;
enum { Q_ON = 1, Q_OFF, Q_PEDAL, Q_ALLOFF };
static void ev_push(uint32_t what, uint32_t a, uint32_t b)
{
    uint32_t w = ev_w;
    if (w - ev_r >= NEV)
        return;
    evq[w % NEV] = what << 16 | a << 8 | b;
    __asm__ volatile("" ::: "memory");
    ev_w = w + 1u;
}

static volatile uint32_t ped_key, ped_latch, ped_midi, ui_par, midi_seen;   /* ui_par: MIDI changed a setting */
static uint32_t note_vis[4];                                      /* notes sounding from MIDI, for the picture */

static void par_midi(uint32_t p, uint32_t v, uint32_t steps)      /* a controller 0..127 onto a parameter */
{
    par[p] = (uint8_t)(steps ? v * steps / 128u : (v * 100u + 63u) / 127u);
    ui_par++;
}
/* DREAMS: its first seven white keys take a part out, or put it back */
static const uint8_t DR_KEY[DR_PARTS] = {0, 2, 4, 6, 7, 9, 11};
#define DR_KEYS (1u << 0 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 7 | 1u << 9 | 1u << 11)
static const char *const DR_NAME[DR_PARTS] = {"KICK", "HATS", "SNARE", "BASS", "SYNTH", "STRINGS", "RIFF"};
static int32_t dr_part(int32_t key)
{
    uint32_t i;
    for (i = 0; i < DR_PARTS; i++)
        if (key == DR_KEY[i])
            return (int32_t)i;
    return -1;
}
static void midi_in(void)
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xF0u, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        if (((pkt >> 8) & 0xFFu) >= 0xF0u)
            continue;
        midi_seen++;
        if (st == 0x90u && d2) {
            if (par[P_VOICE] == V_DREAMS && dr_part((int32_t)d1 - 53) >= 0)
                dr_mute ^= 1u << dr_part((int32_t)d1 - 53), ui_par++;
            voice_start((int32_t)d1, d2);
            note_vis[d1 >> 5] |= 1u << (d1 & 31u);
        } else if (st == 0x80u || st == 0x90u) {
            voice_up((int32_t)d1);
            note_vis[d1 >> 5] &= ~(1u << (d1 & 31u));
        } else if (st == 0xC0u && d1 < NVOICES && !dr_run)
            par[P_VOICE] = (uint8_t)d1, ui_par++;
        else if (st == 0xB0u) {
            switch (d1) {
            case 64: ped_midi = d2 >= 64u; break;
            case 120: case 123: voices_off(); memset(note_vis, 0, sizeof note_vis); ped_midi = 0; break;
            case 80: if (!dr_run) par_midi(P_VOICE, d2, V_DREAMS); break;   /* the eight instruments */
            case 81: par_midi(P_DRIVE, d2, 0); break;
            case 17: par_midi(P_TREM, d2, 3); break;
            case 18: par_midi(P_TDEPTH, d2, 0); break;
            case 19: par_midi(P_TRATE, d2, 0); break;
            case 85: par_midi(P_CHOR, d2, 3); break;
            case 86: par_midi(P_CDEPTH, d2, 0); break;
            case 87: par_midi(P_CRATE, d2, 0); break;
            case 88: par_midi(P_DLY, d2, 3); break;
            case 89: par_midi(P_DDEPTH, d2, 0); break;
            case 90: par_midi(P_DTIME, d2, 0); break;
            case 91: par_midi(P_REV, d2, 0); break;
            case 102: par_midi(P_ARP, d2, NARP); break;
            case 103: par[P_ATEMPO] = (uint8_t)((d2 * 200u + 63u) / 127u); ui_par++; break;
            case 104: par_midi(P_AOCT, d2, 3); break;
            case 105: par_midi(P_AGATE, d2, 0); break;
            case 106: par_midi(P_DPOWER, d2, 0); break;
            case 107: par_midi(P_DCUT, d2, 0); break;
            case 108: par_midi(P_DDRIVE, d2, 0); break;
            case 109: par_midi(P_DTEMPO, d2, 0); break;
            case 110: par_midi(P_DSTYLE, d2, 3); break;
            case 111: par_midi(P_DRIFF, d2, 0); break;
            case 112: par_midi(P_DSPACE, d2, 0); break;
            case 113: if (par[P_VOICE] == V_DREAMS) { if (d2 >= 64u && !dr_run) dr_seed = plat_ms() ^ dr_seed * 31u; dr_run = d2 >= 64u; } ui_par++; break;
            case 114: if (d2 >= 64u && dr_run) dr_next = 1; break;
            case 115: if (d2 >= 64u && dr_run) dr_break = 1; break;
            default: break;
            }
        }
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    float gain = (float)master_q12 / 4096.0f;
    uint32_t ped;
    midi_in();
    while (ev_r != ev_w) {
        uint32_t e = evq[ev_r % NEV], w = e >> 16, a = (e >> 8) & 0xFFu, b = e & 0xFFu;
        ev_r++;
        if (w == Q_ON)
            voice_start((int32_t)a, b);
        else if (w == Q_OFF)
            voice_up((int32_t)a);
        else if (w == Q_ALLOFF)
            voices_off();
    }
    ped = ped_key | ped_latch | ped_midi;
    if (ped != pedal)
        pedal_set(ped);
    ep_render(lr, n, gain);
}

void app_panic(void)
{
    ep_panic();
}

/* --------------------------------------------------------------- settings --- */
#define SET_MAGIC 0x34534342u            /* "BCS4" */
#define SET_V3 0x33534342u               /* 0.4: twenty parameters */
#define NPAR_V3 20u
typedef struct {
    uint32_t magic;
    uint8_t par[NPAR];
    int8_t octave;
    uint8_t rsv[3];
} settings_t;
static settings_t set;
static int32_t octave;
static uint8_t dirty;

static const uint8_t PDEF[NPAR] = {V_CP, 0, 0, 55, 45, 0, 40, 30, 0, 35, 55, 22, 50, 50, 50, 50, ARP_OFF, 70, 0, 50, 60, 50, 35, 50, 0, 50, 50};
static const uint8_t PMAX[NPAR] = {NVOICES - 1, 100, 2, 100, 100, 2, 100, 100, 2, 100, 100, 100, 100, 100, 100, 100, NARP - 1, 200, 2, 100, 100, 100, 100, 100, 2, 100, 100};

void app_init(void)
{
    uint32_t i;
    int got = plat_store_load(OBJ_SETTINGS, &set, sizeof set), ok;
    if (got == 28 && set.magic == SET_V3) {          /* saved by 0.4: what it knew, and DREAMS as it comes */
        int8_t o = (int8_t)((uint8_t *)&set)[4u + NPAR_V3];
        for (i = NPAR_V3; i < NPAR; i++)
            set.par[i] = PDEF[i];
        set.octave = o;
        set.magic = SET_MAGIC;
        got = (int)sizeof set;
    }
    ok = got == (int)sizeof set && set.magic == SET_MAGIC && set.octave >= -2 && set.octave <= 2;
    for (i = 0; ok && i < NPAR; i++)
        ok = set.par[i] <= PMAX[i];
    for (i = 0; i < NPAR; i++)
        par[i] = ok ? set.par[i] : PDEF[i];
    octave = ok ? set.octave : 0;
    fx_reset();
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

/* ------------------------------------------------------------------ pages --- */
static const char *const VNAME[NVOICES] = {"YAMAHA CP70", "JUNO 106", "RHODES MARK I", "WURLITZER", "PIANET T", "HAMMOND B-3", "MINIMOOG",
                                            "PROPHET-5", "DREAMS"};
static const char *const SWN[5][NARP] = {{"OFF", "TREM", "WAH"}, {"OFF", "CHORUS", "PHASER"}, {"OFF", "DIGITAL", "ANALOG"},
                                         {"OFF", "UP", "DOWN", "UP-DN", "RANDOM"}, {"AUTO", "WAVE", "BERLIN"}};
#define NONE 255u
enum { PG_MAIN, PG_TREM, PG_CHOR, PG_DLY, PG_TONE, PG_GLO, PG_ARP, PG_SET, PG_SET2, NPG };
static const struct {
    const char *title;
    uint8_t p[4];
    const char *n[4];
} PG[NPG] = {
    {"PLAY", {P_DRIVE, P_TDEPTH, P_CDEPTH, P_REV}, {"DRIVE", "TREM", "CHORUS", "REVERB"}},
    {"TREM / WAH", {P_TREM, P_TDEPTH, P_TRATE, NONE}, {"TYPE", "DEPTH", "RATE", ""}},
    {"CHORUS / PHASER", {P_CHOR, P_CDEPTH, P_CRATE, NONE}, {"TYPE", "DEPTH", "SPEED", ""}},
    {"DELAY / REVERB", {P_DLY, P_DDEPTH, P_DTIME, P_REV}, {"TYPE", "DEPTH", "TIME", "REVERB"}},
    {"VOICE", {P_TONE, P_DECAY, P_TOUCH, P_DRIVE}, {"TONE", "DECAY", "TOUCH", "DRIVE"}},
    {"GLOBAL", {P_TUNE, NONE, NONE, NONE}, {"TUNE", "", "", ""}},
    {"ARPEGGIO", {P_ARP, P_ATEMPO, P_AOCT, P_AGATE}, {"TYPE", "TEMPO", "OCTAVES", "GATE"}},   /* where has_arp() */
    {"DREAMS", {P_DPOWER, P_DCUT, P_DDRIVE, P_DTEMPO}, {"POWER", "FILTER", "DRIVE", "TEMPO"}},   /* these two: DREAMS alone */
    {"DREAMS 2", {P_DSTYLE, P_DRIFF, P_DSPACE, NONE}, {"STYLE", "RIFF", "SPACE", ""}},
};
static struct {
    uint32_t keys, btn, page, msg_until, ui_par, touched[4], frame_at;
    int16_t knote[NKEYS];                /* the note each held key plays: an octave change leaves no note behind */
    char msg[2][24];
    float wave;                          /* the sound's level, for the projector */
    uint32_t boot;                       /* when the flower began; 0 once it has gone */
    uint32_t bpm;
    uint32_t born;                       /* when this voice's hologram began */
    uint8_t redraw, shown;      /* shown: the voice on the screen + 1 */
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
static int sw_row(uint32_t p) { return p == P_TREM ? 0 : p == P_CHOR ? 1 : p == P_DLY ? 2 : p == P_ARP ? 3 : p == P_DSTYLE ? 4 : -1; }
static void par_text(uint32_t p, char *t)
{
    int s = sw_row(p);
    t[0] = 0;
    if (s >= 0)
        text_cat(t, SWN[s][par[p]]);
    else if (p == P_DTIME) {
        int_text((int32_t)(ep_dms(par[p]) + 0.5f), t);
        text_cat(t, " ms");
    } else if (p == P_TONE || p == P_DECAY || p == P_TOUCH || p == P_TUNE || p == P_DCUT) {
        if (par[p] > 50u)
            t[0] = '+', t[1] = 0;
        int_text(((int32_t)par[p] - 50) * 2, t + (par[p] > 50u));
        if (p == P_TUNE)
            text_cat(t, " ct");
    } else
        int_text(p == P_DTEMPO ? (int32_t)(dr_run ? dr_bpm : 108u + par[p] * 2u / 5u) : p == P_ATEMPO ? (int32_t)(BPM0 + par[p]) : p == P_AOCT ? par[p] + 1 : par[p], t);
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
    memset(ui.touched, 0, sizeof ui.touched);
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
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
        text_cat(t, VNAME[par[P_VOICE]]);
        text_cat(t, ". PAGE ");
        text_cat(t, PG[ui.page].title);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void par_turn(uint32_t p, const char *name, int32_t e)
{
    char t[16];
    int sw = sw_row(p) >= 0 || p == P_AOCT;
    par[p] = (uint8_t)clamp((int32_t)par[p] + (sw ? (e > 0 ? 1 : -1) : e * 2), 0, PMAX[p]);
    dirty = 1;
    par_text(p, t);
    app_say(name, t);
}
static void voice_pick(int32_t v)
{
    if (dr_run) {                        /* a turn by mistake must not end the set */
        app_say("PLAYING", "PLAY STOPS");
        return;
    }
    par[P_VOICE] = (uint8_t)((v + NVOICES) % NVOICES);
    dirty = 1;
    app_say("VOICE", VNAME[par[P_VOICE]]);
}
static void page_go(uint32_t p)
{
    ui.page = ui.page == p ? PG_MAIN : p;
    memset(ui.touched, 0, sizeof ui.touched);
    app_say("PAGE", PG[ui.page].title);
}
static void sw_next(uint32_t p, const char *name)      /* ARP, SEQ, REC: the effect's lever */
{
    par[p] = (uint8_t)((par[p] + 1u) % (PMAX[p] + 1u));
    dirty = 1;
    app_say(name, SWN[sw_row(p)][par[p]]);
}
static void octave_step(int32_t d)
{
    char t[8];
    octave = clamp(octave + d, -2, 2);
    dirty = 1;
    t[0] = '+';
    int_text(octave, t + (octave > 0));
    app_say("OCTAVE", t);
}

/* DREAMS's buttons: PLAY starts and stops it, SEQ calls the next record, ARP the break and then the way out of it, REC the
 * style, SEL a roll while held; the others turn its page */
static void dreams_button(uint32_t k)
{
    switch (k) {
    case B_PLAY:
        dr_seed = plat_ms() ^ dr_seed * 31u;
        dr_run = !dr_run;
        app_say("DREAMS", dr_run ? "PLAY" : "STOP");
        break;
    case B_SEQ:
        if (dr_run)
            dr_next = 1;
        app_say("NEXT", dr_run ? "RECORD" : "PRESS PLAY");
        break;
    case B_ARP:
        if (dr_run)
            dr_break = 1;
        app_say(!dr_run ? "BREAK" : dr_in_break ? "DROP" : "BREAK", dr_run ? "" : "PRESS PLAY");
        break;
    case B_REC: sw_next(P_DSTYLE, "STYLE"); break;
    case B_HOME: ui.page = PG_SET; app_say("PAGE", PG[ui.page].title); break;
    default: ui.page = ui.page == PG_SET ? PG_SET2 : PG_SET; app_say("PAGE", PG[ui.page].title); break;
    }
}
static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, lit;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t v = touch_vel(k), note = (uint32_t)(53 + (int32_t)k + 12 * octave);
            ui.knote[k] = (int16_t)note;
            if (par[P_VOICE] == V_DREAMS && dr_part((int32_t)k) >= 0) {
                uint32_t p = (uint32_t)dr_part((int32_t)k);
                dr_mute ^= 1u << p;
                app_say(DR_NAME[p], dr_mute >> p & 1u ? "OUT" : "IN");
            }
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
        if (par[P_VOICE] == V_DREAMS && k != B_SAVE && k != B_SEL) {
            dreams_button(k);
            continue;
        }
        switch (k) {
        case B_HOME: ui.page = PG_MAIN; app_say("PAGE", PG[PG_MAIN].title); break;
        case B_LFO: page_go(PG_TREM); break;
        case B_EDIT: page_go(PG_CHOR); break;
        case B_FX: page_go(PG_DLY); break;
        case B_ENV: page_go(PG_TONE); break;
        case B_GLO: page_go(PG_GLO); break;
        case B_ARP:                      /* the arpeggio, where there is one: its knobs come up with it */
            if (has_arp(par[P_VOICE])) {
                sw_next(P_ARP, "ARP");
                ui.page = par[P_ARP] ? PG_ARP : ui.page == PG_ARP ? PG_MAIN : ui.page;
            } else
                sw_next(P_TREM, "TREM / WAH");
            break;
        case B_SEQ: sw_next(P_CHOR, "CHORUS"); break;
        case B_REC: sw_next(P_DLY, "DELAY"); break;
        case B_PLAY: ped_latch = !ped_latch; app_say(par[P_VOICE] == V_HAM ? "ROTOR" : "SUSTAIN", par[P_VOICE] == V_HAM ? (ped_latch ? "FAST" : "SLOW") : ped_latch ? "ON" : "OFF"); break;
        case B_OCTDN: octave_step(-1); break;
        case B_OCTUP: octave_step(1); break;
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
    if ((btn ^ ui.btn) >> B_SEL & 1u)
        ui.redraw = 1;
    ped_key = btn >> B_SEL & 1u;
    dr_fill = ped_key && dr_run;
    if ((e = plat_enc(EN_PRESET)) != 0)
        voice_pick((int32_t)par[P_VOICE] + (e > 0 ? 1 : -1));
    if ((e = plat_enc(EN_SELECT)) != 0) {
        int32_t np = has_arp(par[P_VOICE]) ? PG_SET : PG_ARP;
        if (par[P_VOICE] == V_DREAMS)
            ui.page = ui.page == PG_SET ? PG_SET2 : PG_SET;
        else
            ui.page = (uint32_t)(((int32_t)ui.page + (e > 0 ? 1 : -1) + np) % np);
        memset(ui.touched, 0, sizeof ui.touched);
        app_say("PAGE", PG[ui.page].title);
    }
    if ((e = plat_enc(EN_ALGO)) != 0)    /* always at hand, whatever the page */
        par_turn(par[P_VOICE] == V_DREAMS ? P_DDRIVE : P_DRIVE, "DRIVE", e);
    for (k = 0; k < 4u; k++) {
        uint32_t p = PG[ui.page].p[k];
        if ((e = plat_enc((int)(EN_K1 + k))) == 0 || p == NONE)
            continue;
        /* on PLAY, a depth turned up while its effect is off switches it on */
        if (ui.page == PG_MAIN && e > 0 && p == P_TDEPTH && !par[P_TREM])
            par[P_TREM] = 1;
        if (ui.page == PG_MAIN && e > 0 && p == P_CDEPTH && !par[P_CHOR])
            par[P_CHOR] = 1;
        par_turn(p, PG[ui.page].n[k], e);
        ui.touched[k] = plat_ms() + 1300u;
    }
    if (par[P_VOICE] == V_DREAMS ? ui.page < PG_SET : ui.page >= PG_SET || (ui.page == PG_ARP && !has_arp(par[P_VOICE]))) {
        ui.page = par[P_VOICE] == V_DREAMS ? PG_SET : PG_MAIN;
        ui.redraw = 1;
    }
    if (ui_par != ui.ui_par) {
        ui.ui_par = ui_par;
        ui.redraw = 1;
    }
    ui.keys = keys;
    ui.btn = btn;
    lit = (btn & (1u << B_SEL)) | (dirty ? 1u << B_SAVE : 0u) | (par[has_arp(par[P_VOICE]) ? P_ARP : P_TREM] ? 1u << B_ARP : 0u)
          | (par[P_CHOR] ? 1u << B_SEQ : 0u) | (par[P_DLY] ? 1u << B_REC : 0u) | (ped_latch ? 1u << B_PLAY : 0u);
    lit |= ui.page == PG_TREM ? 1u << B_LFO : ui.page == PG_CHOR ? 1u << B_EDIT : ui.page == PG_DLY ? 1u << B_FX
           : ui.page == PG_TONE ? 1u << B_ENV : ui.page == PG_GLO ? 1u << B_GLO : ui.page == PG_ARP ? 0u : 1u << B_HOME;
    if (par[P_VOICE] == V_DREAMS) {      /* its keys are lit while their part plays; PLAY beats time */
        lit = (btn & (1u << B_SEL)) | (dirty ? 1u << B_SAVE : 0u) | (dr_run && !(dr_beat & 1u) ? 1u << B_PLAY : 0u) | (dr_next ? 1u << B_SEQ : 0u)
              | (dr_in_break || dr_break ? 1u << B_ARP : 0u) | (par[P_DSTYLE] ? 1u << B_REC : 0u) | (ui.page == PG_SET ? 1u << B_HOME : 0u);
        for (k = 0; k < DR_PARTS; k++)
            keys = dr_mute >> k & 1u ? keys & ~(1u << DR_KEY[k]) : keys | 1u << DR_KEY[k];
        if (dr_run && dr_bpm != ui.bpm) {
            ui.bpm = dr_bpm;
            ui.redraw = 1;
        }
    }
    plat_glow(1);
    plat_leds(lit, keys);
    plat_lights_mid(0, par[P_VOICE] == V_DREAMS ? DR_KEYS & ~keys : 0u);    /* a part that is out: its key stays half lit, easy to find */
}
void app_input_only(void) { input(); }

/* ----------------------------------------------------------------- screen --- */
/* 0..39 the instrument's name in the start-up lettering, 40..186 its hologram, 188..239 the four knobs: nothing else. What
 * was just touched and has no knob here shows for a moment in the name's place */
#include "holo.h"
static uint32_t len_of(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
#define NIGHT RGB(6, 7, 14)
#define IVORY RGB(240, 238, 222)
#define ASH RGB(120, 120, 118)
#define SLAB RGB(38, 39, 44)
#define RED RGB(255, 48, 48)             /* the one colour, for every instrument */

/* a 2-bit picture's rows y .. y + h into the canvas, each of its four greys between two colours */
static void pic2(const uint8_t *d, int32_t h, uint16_t back, uint16_t ink)
{
    uint16_t c[4];
    int32_t i;
    for (i = 0; i < 4; i++) {
        int32_t r = (back >> 11) + (((ink >> 11) - (back >> 11)) * i) / 3, g = (back >> 5 & 63) + (((ink >> 5 & 63) - (back >> 5 & 63)) * i) / 3;
        int32_t b = (back & 31) + (((ink & 31) - (back & 31)) * i) / 3;
        c[i] = swap16((uint16_t)(r << 11 | g << 5 | b));
    }
    for (i = 0; i < 240 * h; i++)
        cv_px[i] = c[d[i >> 2] >> (6 - 2 * (i & 3)) & 3];
}
/* the start-up picture: the flower and the name come up out of the dark; k 0..256 */
static void draw_flower(uint32_t k)
{
    int32_t y, x, b;
    for (b = 0; b < 240; b += 48) {
        cv_begin(240, 48, C_BLACK);
        pic2(FLOWER + b * 60, 48, C_BLACK, C_WHITE);
        if (k < 256u)
            for (y = 0; y < 48; y++)
                for (x = 0; x < 240; x++) {
                    int32_t up = (int32_t)k * 5 / 2 - (239 - (y + b)) - 80;   /* from the stem to the petals */
                    if (up < (int32_t)H_BAYER[(y + b) & 7][x & 7] * 2)
                        cv_px[y * 240 + x] = 0;
                }
        cv_blit(0, (uint32_t)b);
    }
}
void app_splash(void) { lcd_fill(0, 0, 240, 240, C_BLACK); }

static uint32_t key_look(uint32_t k)     /* held here, or sounding from MIDI */
{
    int32_t note = 53 + (int32_t)k + 12 * octave;
    return (ui.keys >> k & 1u) | (note >= 0 && note < 128 ? note_vis[note >> 5] >> (note & 31) & 1u : 0u);
}
static int32_t on_page(void)             /* is what was just touched one of the four knobs shown? */
{
    uint32_t k, now = plat_ms();
    for (k = 0; k < 4u; k++)
        if (now < ui.touched[k])
            return 1;
    return 0;
}
static void draw_head(void)
{
    uint32_t v = par[P_VOICE];
    cv_begin(240, 40, NIGHT);
    if (plat_ms() < ui.msg_until && !same(ui.msg[0], "VOICE") && !on_page()) {
        cv_text(8, 9, &FONT_B, ui.msg[0], IVORY);
        cv_text(232 - text_w(&FONT_B, ui.msg[1]), 9, &FONT_B, ui.msg[1], C_WHITE);
    } else
        pic2(NAMEPIC[v], 40, NIGHT, C_WHITE);
    cv_blit(0, 0);
}
static void draw_foot(void)
{
    uint32_t k, now = plat_ms();
    char t[32];
    cv_begin(240, 52, NIGHT);
    for (k = 0; k < 4u; k++) {
        uint32_t p = PG[ui.page].p[k], on;
        int32_t x = 8 + (int32_t)k * 58, s;
        const char *lab;
        if (p == NONE)
            continue;
        s = sw_row(p);
        on = p == P_TDEPTH || p == P_TRATE ? par[P_TREM] : p == P_CDEPTH || p == P_CRATE ? par[P_CHOR]
             : p == P_DDEPTH || p == P_DTIME ? par[P_DLY]
             : p == P_ATEMPO || p == P_AOCT || p == P_AGATE ? par[P_ARP] : 1u;
        lab = PG[ui.page].n[k];
        if (ui.page == PG_MAIN && p == P_TDEPTH && par[P_TREM] == 2u)
            lab = "WAH";
        if (ui.page == PG_MAIN && p == P_CDEPTH && par[P_CHOR] == 2u)
            lab = "PHASER";
        cv_text(x, 1, &FONT_XS, lab, now < ui.touched[k] ? IVORY : ASH);
        par_text(p, t);
        if (p == P_DTIME || p == P_TUNE)     /* (the unit goes: no room beside big figures) */
            t[len_of(t) - 3u] = 0;
        if (!on)
            text_cat((t[0] = 0, t), "OFF");
        cv_text(x, text_w(&FONT_M, t) > 54 ? 21 : 15, text_w(&FONT_M, t) > 54 ? &FONT_B : &FONT_M, t, on && (s < 0 || par[p]) ? IVORY : ASH);
        cv_rect(x, 44, 50, 3, SLAB);
        if (p == P_TONE || p == P_DECAY || p == P_TOUCH || p == P_TUNE || p == P_DCUT) {
            int32_t d = ((int32_t)par[p] - 50) / 2;
            cv_rect(d < 0 ? x + 25 + d : x + 25, 44, d < 0 ? -d : d, 3, RED);
            cv_rect(x + 24, 42, 2, 7, IVORY);
        } else if (on)
            cv_rect(x, 44, p == P_AOCT ? (par[p] + 1) * 50 / 3 : par[p] * 50 / PMAX[p], 3, RED);
    }
    cv_blit(0, 188);
}

void app_ui_init(void)
{
    touch_on(1);
    ui.boot = plat_ms() + 1u;
    ui.redraw = 1;
}
void app_frame(void)
{
    uint32_t k, now = plat_ms();
    static uint32_t ped;
    input();
    speak();
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }
    for (k = 0; k < 4u; k++)
        if (ui.touched[k] && now >= ui.touched[k]) {
            ui.touched[k] = 0;
            ui.redraw = 1;
        }
    k = ped_latch | ped_key << 1 | ped_midi << 2;
    if (k != ped) {
        ped = k;
        ui.redraw = 1;
    }
    if (ui.boot) {                       /* the flower: two seconds and a half, or until something is played or turned */
        uint32_t e = now + 1u - ui.boot;
        if (e < 2600u && !ui.keys && !ui.btn && !ui.msg_until) {
            if (now - ui.frame_at >= 42u) {
                ui.frame_at = now;
                draw_flower(e > 1200u ? 256u : e * 256u / 1200u);
            }
            return;
        }
        ui.boot = 0;
        lcd_fill(0, 0, 240, 240, NIGHT);
        ui.redraw = 1;
    }
    if (ui.shown != par[P_VOICE] + 1u) { /* another voice: its hologram comes up, spinning */
        ui.shown = (uint8_t)(par[P_VOICE] + 1u);
        ui.born = now;
        ui.redraw = 1;
    }
    if (now - ui.frame_at >= 42u) {      /* the hologram, 24 times a second */
        uint32_t held = 0, v = par[P_VOICE];
        float lev = fm_minf(fm_sqrtf(ep_level) * 1.2f, 1.0f), born = fm_minf((float)(now - ui.born) / 1100.0f, 1.0f);
        ui.frame_at = now;
        ui.wave += (lev - ui.wave) * (lev > ui.wave ? 0.6f : 0.12f);
        for (k = 0; k < NKEYS; k++)
            held |= key_look(k) << k;
        holo(40, v, held, (float)(now % 4000000u) * 0.001f, 1.0f - (1.0f - born) * (1.0f - born), ui.wave, IVORY, NIGHT);
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw_head();
        draw_foot();
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    static const char *const N[NPAR] = {"voice", "drive", "trem", "tdepth", "trate", "chor", "cdepth", "crate", "dly",
                                        "ddepth", "dtime", "rev", "tone", "decay", "touch", "tune", "arp", "tempo", "arpoct", "gate", "power", "cut", "ddrive", "dtempo", "style", "riff", "space"};
    uint32_t i;
    for (i = 0; i < NPAR; i++)
        if (!strcmp(what, N[i])) {
            *got = par[i];
            return 1;
        }
    if (!strcmp(what, "sounding")) {
        for (*got = 0, i = 0; i < NV; i++)
            *got += vo[i].on;
        return 1;
    }
    if (!strcmp(what, "run")) { *got = (int)dr_run; return 1; }
    if (!strcmp(what, "records")) { *got = (int)dr_count; return 1; }
    if (!strcmp(what, "inbreak")) { *got = (int)dr_in_break; return 1; }
    if (!strcmp(what, "mute")) { *got = (int)dr_mute; return 1; }
    if (!strcmp(what, "bpm")) { *got = (int)dr_bpm; return 1; }
    if (!strcmp(what, "octave")) { *got = octave; return 1; }
    if (!strcmp(what, "page")) { *got = (int)ui.page; return 1; }
    if (!strcmp(what, "dirty")) { *got = dirty; return 1; }
    return 0;
}
#endif
