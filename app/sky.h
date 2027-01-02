/* SPDX-License-Identifier: MPL-2.0 */
/* The picture (sky.c, compiled apart for speed): an aeroplane over a sea of cloud, 240 x 240, eleven inks and a grain */
#pragma once
#include <stdint.h>
#define BAND 24
void sky_begin(float dt, uint32_t home, uint32_t beat, uint32_t kicks, int32_t moon);   /* moon: how full, 0..256 */
void sky_draw(int32_t y0);                       /* rows y0 .. y0 + 23, */
void sky_put(uint16_t *px);                      /* and as the panel takes them (bytes swapped) */
void sky_hit(int32_t note, float v, uint32_t mine);
uint16_t sky_ink(uint32_t i);                    /* an ink as it is now, RGB565 */
uint32_t sky_grain(int32_t x, int32_t y);         /* 0..255, spread evenly */
