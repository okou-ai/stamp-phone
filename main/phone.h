#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#define DISPLAY_NAME "Stamp P4X"
#define MOUSE_NAME "Stamp Mouse"
#define DISPLAY_W 640
#define DISPLAY_H 420
#define DISPLAY_FPS 5
#define SNAP_MAX (512*1024)

void mouse_start(void);
const char *mouse_state(void);
uint32_t mouse_sent(void);
bool mouse_move(int dx, int dy, int wheel, int buttons);
void allow_repair(void);
uint32_t touch_session(void);
bool touch_tap(int x,int y,uint32_t session,uint32_t expected);
const char *video_tap_block(int w,int h,uint32_t stream,uint32_t seq);
void mouse_release_due(void);
void video_start(void);
void video_config(const uint8_t *data, size_t size);
void video_frame(const uint8_t *data, size_t size, bool idr);
void video_lost(void);
void video_idle(void);
int video_status(char *buf, size_t cap);
size_t video_snapshot(uint8_t *dest, size_t cap, uint32_t *stream, uint32_t *seq);
bool receiver_ready(void);
int phone_status(char *buf, size_t cap);
bool web_start(void);
bool video_tested(void);
