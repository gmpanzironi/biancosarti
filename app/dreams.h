/* SPDX-License-Identifier: MPL-2.0 */
/* DREAMS: a set that writes and mixes itself, new wave and Berlin (dreams.c), as the app sees it */
#pragma once
#include <stdint.h>
enum { DR_KICK = 1, DR_HATS = 2, DR_SNARE = 4, DR_BASS = 8, DR_SYNTH = 16, DR_STRINGS = 32, DR_RIFF = 64, DR_PARTS = 7 };
extern volatile uint32_t dr_run;         /* playing */
extern volatile uint32_t dr_next, dr_break, dr_fill;    /* asked for: the next record, the break (again: out of it), a roll while held */
extern volatile uint32_t dr_mute;        /* DR_* taken out */
extern volatile uint32_t dr_bpm, dr_in_break, dr_count, dr_beat, dr_style;   /* what it is doing; dr_count: records so far */
extern volatile uint32_t dr_seed;        /* where the next set starts from */
/* the memory it borrows from the effects, which are silent meanwhile: all of it zero before the first dreams_run */
void dreams_mem(int16_t *echo0, int16_t *echo1, uint32_t echo_n, float *room, uint32_t room_n, float *small, int16_t *slap, uint32_t slap_n);
void dreams_reset(void);
int dreams_run(float *l, float *r, uint32_t n);         /* n <= 32; adds nothing, writes. 0 once it has stopped and died away */
