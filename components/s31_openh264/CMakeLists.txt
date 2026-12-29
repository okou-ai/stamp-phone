set(OPENH264_COMMON_SRCS
    "openh264/common/src/common_tables.cpp"
    "openh264/common/src/copy_mb.cpp"
    "openh264/common/src/cpu.cpp"
    "openh264/common/src/crt_util_safe_x.cpp"
    "openh264/common/src/deblocking_common.cpp"
    "openh264/common/src/expand_pic.cpp"
    "openh264/common/src/intra_pred_common.cpp"
    "openh264/common/src/mc.cpp"
    "openh264/common/src/memory_align.cpp"
    "openh264/common/src/sad_common.cpp"
    "openh264/common/src/utils.cpp"
    "openh264/common/src/welsCodecTrace.cpp"
    "openh264/common/src/WelsTaskThread.cpp"
    "openh264/common/src/WelsThread.cpp"
    "openh264/common/src/WelsThreadLib.cpp"
    "openh264/common/src/WelsThreadPool.cpp"
)

set(OPENH264_DECODER_SRCS
    "openh264/decoder/core/src/au_parser.cpp"
    "openh264/decoder/core/src/bit_stream.cpp"
    "openh264/decoder/core/src/cabac_decoder.cpp"
    "openh264/decoder/core/src/deblocking.cpp"
    "openh264/decoder/core/src/decode_mb_aux.cpp"
    "openh264/decoder/core/src/decode_slice.cpp"
    "openh264/decoder/core/src/decoder.cpp"
    "openh264/decoder/core/src/decoder_core.cpp"
    "openh264/decoder/core/src/decoder_data_tables.cpp"
    "openh264/decoder/core/src/error_concealment.cpp"
    "openh264/decoder/core/src/fmo.cpp"
    "openh264/decoder/core/src/get_intra_predictor.cpp"
    "openh264/decoder/core/src/manage_dec_ref.cpp"
    "openh264/decoder/core/src/memmgr_nal_unit.cpp"
    "openh264/decoder/core/src/mv_pred.cpp"
    "openh264/decoder/core/src/parse_mb_syn_cabac.cpp"
    "openh264/decoder/core/src/parse_mb_syn_cavlc.cpp"
    "openh264/decoder/core/src/pic_queue.cpp"
    "openh264/decoder/core/src/rec_mb.cpp"
    "openh264/decoder/core/src/wels_decoder_thread.cpp"
    "openh264/decoder/plus/src/welsDecoderExt.cpp"
    "src/s31_openh264_decoder.cpp"
)

idf_component_register(
    SRCS ${OPENH264_COMMON_SRCS} ${OPENH264_DECODER_SRCS}
    INCLUDE_DIRS
        "include"
    PRIV_INCLUDE_DIRS
        "openh264/api/svc"
        "openh264/common/inc"
        "openh264/decoder/core/inc"
        "openh264/decoder/plus/inc"
    PRIV_REQUIRES freertos pthread
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    NO_DYNAMIC_VP
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wno-error
    -Wno-unused-variable
    -Wno-unused-function
    -Wno-missing-field-initializers
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=format)
