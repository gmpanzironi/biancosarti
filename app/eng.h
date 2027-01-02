/* SPDX-License-Identifier: MPL-2.0 */
/* The sound (eng.c, compiled apart for speed) as the app sees it */
#pragma once
#include <stdint.h>
#define SR 44100.0f
enum { P_INST, P_DRUM, P_NOTES, P_LIGHT, P_SPACE, P_TAPE, P_LEVEL, P_TEMPO, P_HOME, P_BACK, P_BASS, NPAR };
enum { I_RHODES, I_ORGAN, I_STRINGS, I_VOICES, I_GUITAR, I_SYNTH, NINST };
enum { D_OFF, D_MOTORIK, D_KOSMISCHE, NDRUM };
#define NHOME 7u
extern volatile uint8_t par[NPAR];       /* the knobs 0..100, 50 as it comes; the rest a choice */
extern const int8_t HOME_ROOT[NHOME];    /* semitones from D */
extern volatile uint32_t eng_run, eng_kicks;     /* set by the panel; kicks sounded so far */
extern uint32_t pedal;
#define NSEEN 32u
extern volatile uint32_t seen[NSEEN], seen_w;    /* notes as they sound, for the picture: note | vel << 8 | yours << 16 */
void eng_reset(void);
void eng_panic(void);
void eng_on(int32_t note, uint32_t vel127);
void eng_off(int32_t note);
void eng_pedal(uint32_t on);
void eng_alloff(void);
void eng_render(int32_t *lr, uint32_t n, float gain);
uint32_t eng_bpm(void);
uint32_t eng_voices(void);
