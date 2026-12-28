/* SPDX-License-Identifier: MPL-2.0: one hologram, alone, for the web page (art/ologrammi.py) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#define PLAT_HOST
#define PLAT_POOL
#include "fastmath.h"
#define PLAT_WHITE_KEYS {0,2,4,6,7,9,11,12,14,16,18,19,21,23,24,26}
#define PLAT_BLACK_KEYS {1,3,5,8,10,13,15,17,20,22,25}
static inline int32_t clamp(int32_t v,int32_t lo,int32_t hi){return v<lo?lo:v>hi?hi:v;}
static inline uint16_t swap16(uint16_t v){return v;}
static uint16_t cv_px[240*60], out[240*240];
static void cv_begin(int w,int h,uint16_t p){}
static void cv_blit(uint32_t x,uint32_t y){memcpy(out+y*240,cv_px,240*49*2);}
#include "ep.h"
#include "holo2.h"
int main(int c,char**v){holo(0,atoi(v[1]),0,atof(v[2]),1.0f,0.45f*(atoi(v[1])==8),1,0);fwrite(out,2,240*196,stdout);}
