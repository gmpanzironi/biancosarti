/* SPDX-License-Identifier: MPL-2.0 */
/* The sound (ep.c, compiled apart for speed) as the app sees it */
#pragma once
#include <stdint.h>
#include "pcm.h"

#define SR 44100.0f
#define NV 24                            /* voices */
#define MINNOTE 24
enum { V_CP, V_JUNO, V_RHODES, V_WURLI, V_PIANET, V_HAM, V_MOOG, V_PROPH, V_DREAMS, NVOICES };   /* the last: a set that plays itself (dreams.h) */

enum { P_VOICE, P_DRIVE, P_TREM, P_TDEPTH, P_TRATE, P_CHOR, P_CDEPTH, P_CRATE, P_DLY, P_DDEPTH, P_DTIME, P_REV,
       P_TONE, P_DECAY, P_TOUCH, P_TUNE, P_ARP, P_ATEMPO, P_AOCT, P_AGATE,
       P_DPOWER, P_DCUT, P_DDRIVE, P_DTEMPO, P_DSTYLE, P_DRIFF, P_DSPACE, NPAR };     /* DREAMS's */
enum { ARP_OFF, ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_RANDOM, NARP };
#define BPM0 40u                         /* P_ATEMPO 0; four steps a beat */
static inline int has_arp(uint32_t v) { return v == V_MOOG || v == V_JUNO || v == V_PROPH; }
extern volatile uint8_t par[NPAR];       /* switches 0..2, the rest 0..100 (50 the middle for tone, decay, touch, tune); the tempo
                                          * 0..200 over BPM0, the octaves 0..2 */

/* A voice is a recording: its start as it was, then a loop, let down along the decay measured on the instrument (level
 * and brightness). Or it is a note of the organ, or of the modelled synthesizers */
typedef struct {
    uint8_t on, type, held, sus;         /* sus: key up, pedal down */
    int16_t note;
    uint32_t age, quiet;
    float env, envg;                     /* the damper: 1 while held, then falling by envg */
    float amp, pan, peak, f;
    float nz, nzg, nzlp, nza;            /* the key's noise */
    float lp, lpc, lq[2];                /* brightness (Hz) */
    const pcm_reg_t *r;
    float buf[35], fr, inc, l1, l2, lev, dec, gl;   /* gl: the slide, a ratio on its way to 1 */
    uint32_t ix, blk, done;
    float ph[3], dt[3], fs[4], a, fe, gc, drift;    /* the modelled synth: phases, filter, envelopes */
} voice_t;

extern voice_t vo[NV];
extern uint32_t pedal;
extern volatile float ep_level;          /* for the screen */
void voice_start(int32_t note, uint32_t vel127);
void voice_up(int32_t note);
void voices_off(void);
void pedal_set(uint32_t on);
void ep_render(int32_t *lr, uint32_t n, float gain);        /* n stereo samples of 24 bits */
void ep_panic(void);
void fx_reset(void);
float ep_dms(uint32_t p);
