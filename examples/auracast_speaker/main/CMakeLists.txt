idf_build_get_property(c3_payload_build C3_CIS_RE_PAYLOAD_ONLY_BUILD)
if(c3_payload_build)
    set(C3_CIS_RE_NATIVE_PAYLOAD_ONLY ON)
endif()
set(c3_app_codec "")
if(NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    set(c3_app_codec esp_audio_codec)
endif()

set(speaker_ldfragments "")
if(C3_AURACAST_REPLACEMENT_SCHED AND NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    set(speaker_ldfragments "lc3_hot.lf")
endif()

idf_component_register(
    LDFRAGMENTS ${speaker_ldfragments}
    SRCS "main.c" "speaker_control.c" "audio_output.c" "speaker_sched.c" "speaker_stream_pair.c"
    INCLUDE_DIRS "."
    REQUIRES bt c3_cis_re ${c3_app_codec} nvs_flash
)

if(C3_AURACAST_TWO_BIS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AURACAST_SPEAKER_CHANNELS=2)
else()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AURACAST_SPEAKER_CHANNELS=1)
endif()

if(C3_AURACAST_REPLACEMENT_SCHED)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AURACAST_SPEAKER_REPLACEMENT_SCHED=1)
else()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AURACAST_SPEAKER_REPLACEMENT_SCHED=0)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE AURACAST_SPEAKER_TIMED_START=$<BOOL:${C3_CIS_RE_I2S_PRESENTATION_START}>)
