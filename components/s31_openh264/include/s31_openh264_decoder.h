#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct s31_oh264_decoder s31_oh264_decoder_t;

typedef struct {
    uint8_t *plane[3];
    int stride[3];
    int width;
    int height;
} s31_oh264_frame_t;

esp_err_t s31_oh264_decoder_new(s31_oh264_decoder_t **out);
esp_err_t s31_oh264_decoder_decode(s31_oh264_decoder_t *dec,
                                    const uint8_t *annexb,
                                    size_t len,
                                    s31_oh264_frame_t *out);
void s31_oh264_decoder_del(s31_oh264_decoder_t *dec);

#ifdef __cplusplus
}
#endif
