// SPDX-License-Identifier: GPL-3.0-or-later
// Touch descriptor follows IceScreenTouch, Copyright (c) 2026 Shin-plaster.
// See third_party/IceScreenTouch-LICENSE. Report ID 2 goes in Report Reference.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#define TOUCH_FINGER \
    0x05,0x0d, 0x09,0x22, 0xa1,2, /* digitizer finger */ \
    0x09,0x42, 0x15,0, 0x25,1, 0x75,1, 0x95,1, 0x81,2, /* tip */ \
    0x75,7, 0x95,1, 0x81,3, /* pad */ \
    0x09,0x51, 0x75,8, 0x95,1, 0x15,0, 0x26,0xff,0, 0x81,2, /* id */ \
    0x05,1, 0x09,0x30, 0x15,0, 0x26,0x10,0x27, 0x75,16, 0x95,1, 0x81,2, \
    0x09,0x31, 0x81,2, 0xc0
#define TOUCH_MAP \
    0x05,0x0d, 0x09,4, 0xa1,1, 0x85,2, TOUCH_FINGER, TOUCH_FINGER, \
    0x05,0x0d, 0x09,0x54, 0x15,0, 0x25,2, 0x75,8, 0x95,1, 0x81,2, 0xc0

enum { TOUCH_BYTES=13, AXIS_MAX=10000 };
// Image coordinates are normalized over the visible pixels, before rotation.
static inline bool touch_map(int width,int height,int rotation,int *x,int *y) {
    int u=*x,v=*y;
    if(width<=0||height<=0||width==height||u<0||u>AXIS_MAX||v<0||v>AXIS_MAX)return false;
    if(width<height)return rotation==0;
    if(rotation==90){*x=AXIS_MAX-v;*y=u;return true;}
    if(rotation==270){*x=v;*y=AXIS_MAX-u;return true;}
    return false;
}
static inline void contact_frame(uint8_t out[TOUCH_BYTES],int x,int y,bool down) {
    // One occupied slot including on lift. The second finger is unused.
    for(int i=0;i<TOUCH_BYTES;i++)out[i]=0;
    out[0]=down;out[1]=1;
    out[2]=(uint8_t)x;out[3]=(uint8_t)(x>>8);
    out[4]=(uint8_t)y;out[5]=(uint8_t)(y>>8);
    out[12]=1;
}
