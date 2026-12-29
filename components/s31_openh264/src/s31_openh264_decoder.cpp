#include "s31_openh264_decoder.h"

#include <string.h>
#include <climits>
#include <stdlib.h>

#include "codec_api.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "S31_OH264";

struct s31_oh264_decoder {
    ISVCDecoder *decoder;
};

esp_err_t s31_oh264_decoder_new(s31_oh264_decoder_t **out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = nullptr;

    s31_oh264_decoder_t *ctx =
        static_cast<s31_oh264_decoder_t *>(heap_caps_calloc(1, sizeof(*ctx),
                                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!ctx) {
        ctx = static_cast<s31_oh264_decoder_t *>(calloc(1, sizeof(*ctx)));
    }
    if (!ctx) {
        return ESP_ERR_NO_MEM;
    }

    if (WelsCreateDecoder(&ctx->decoder) != 0 || !ctx->decoder) {
        ESP_LOGE(TAG, "WelsCreateDecoder failed");
        s31_oh264_decoder_del(ctx);
        return ESP_FAIL;
    }

    SDecodingParam param;
    memset(&param, 0, sizeof(param));
    param.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
    param.eEcActiveIdc = ERROR_CON_DISABLE;
    param.uiTargetDqLayer = UCHAR_MAX;
    // OpenH264 uses worker-thread decode whenever threadCount >= 1.
    // ESP32-S31's pthread cond/mutex path is not stable enough for that mode,
    // so force the synchronous decoder path and keep realtime via frame dropping.
    int32_t threads = 0;
    (void)ctx->decoder->SetOption(DECODER_OPTION_NUM_OF_THREADS, &threads);
    int32_t trace_level = WELS_LOG_QUIET;
    (void)ctx->decoder->SetOption(DECODER_OPTION_TRACE_LEVEL, &trace_level);

    if (ctx->decoder->Initialize(&param) != 0) {
        ESP_LOGE(TAG, "OpenH264 decoder init failed");
        s31_oh264_decoder_del(ctx);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "OpenH264 decoder ready threads=%d heap8=%u heapint=%u heappsram=%u",
             threads,
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));

    *out = ctx;
    return ESP_OK;
}

esp_err_t s31_oh264_decoder_decode(s31_oh264_decoder_t *ctx,
                                    const uint8_t *annexb,
                                    size_t len,
                                    s31_oh264_frame_t *out)
{
    if (!ctx || !ctx->decoder || !annexb || len == 0 || !out) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t *planes[3] = {};
    SBufferInfo info;
    memset(&info, 0, sizeof(info));

    DECODING_STATE state =
        ctx->decoder->DecodeFrameNoDelay(annexb, static_cast<int>(len), planes, &info);
    // A complete low-delay access unit may have a picture waiting in the reordering buffer.
    if (state == dsErrorFree && !info.iBufferStatus) {
        state = ctx->decoder->FlushFrame(planes, &info);
    }
    if (state != dsErrorFree) {
        ESP_LOGW(TAG, "DecodeFrameNoDelay state=0x%x heap8=%u heapint=%u heappsram=%u",
                 state,
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (info.iBufferStatus != 1) {
        return state == dsErrorFree ? ESP_ERR_NOT_FINISHED : ESP_FAIL;
    }

    out->plane[0] = planes[0];
    out->plane[1] = planes[1];
    out->plane[2] = planes[2];
    out->stride[0] = info.UsrData.sSystemBuffer.iStride[0];
    out->stride[1] = info.UsrData.sSystemBuffer.iStride[1];
    out->stride[2] = info.UsrData.sSystemBuffer.iStride[1];
    out->width = info.UsrData.sSystemBuffer.iWidth;
    out->height = info.UsrData.sSystemBuffer.iHeight;
    return ESP_OK;
}

void s31_oh264_decoder_del(s31_oh264_decoder_t *ctx)
{
    if (!ctx) {
        return;
    }
    if (ctx->decoder) {
        ctx->decoder->Uninitialize();
        WelsDestroyDecoder(ctx->decoder);
        ctx->decoder = nullptr;
    }
    free(ctx);
}
