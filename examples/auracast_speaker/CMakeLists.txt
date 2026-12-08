cmake_minimum_required(VERSION 3.22)

cmake_path(CONVERT "$ENV{IDF_PATH}" TO_CMAKE_PATH_LIST ESP_IDF_PATH)
set(C3_CIS_RE_ADF_LIBS_PATH "$ENV{C3_CIS_RE_ADF_LIBS_PATH}")
if(NOT C3_CIS_RE_ADF_LIBS_PATH)
    set(C3_CIS_RE_ADF_LIBS_PATH "${ESP_IDF_PATH}/../esp-adf/components/esp-adf-libs")
endif()

option(C3_CIS_RE_NATIVE_PAYLOAD_ONLY "Deliver encoded BIS SDUs without LC3 decode / I2S" OFF)
option(C3_AURACAST_TWO_BIS "Request paired stereo BIS1/BIS2 with three-copy recovery" OFF)
option(C3_AURACAST_REPLACEMENT_SCHED "Use c3_sched_owner Mode B replacement global scheduler for concurrent ACL + BIS" OFF)
set(C3_CIS_RE_LE_AUDIO_GATT ON CACHE BOOL "Reusable LE Audio GATT peripheral (CAS/TMAS/PACS/BASS/VCS/DIS)")

option(C3_AURACAST_SCHED_V3 "Use flat arbiter and deadline tiers with Mode B playback" OFF)
if(C3_AURACAST_SCHED_V3)
    set(C3_AURACAST_REPLACEMENT_SCHED ON)
endif()

if(C3_AURACAST_REPLACEMENT_SCHED)
    set(C3_AURACAST_TWO_BIS ON CACHE BOOL "Replacement scheduler BIS backend requires 2-BIS stereo" FORCE)
endif()

if(NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY AND EXISTS "${C3_CIS_RE_ADF_LIBS_PATH}/esp_audio_codec/CMakeLists.txt")
    list(APPEND EXTRA_COMPONENT_DIRS "${C3_CIS_RE_ADF_LIBS_PATH}/esp_audio_codec")
    set(C3_CIS_RE_I2S_PLAYBACK ON CACHE BOOL "Speaker I2S PCM playback")
else()
    set(C3_CIS_RE_NATIVE_PAYLOAD_ONLY ON CACHE BOOL "Encoded SDUs; no codec" FORCE)
    set(C3_CIS_RE_I2S_PLAYBACK OFF CACHE BOOL "I2S disabled in payload-only fallback" FORCE)
endif()

if(C3_AURACAST_TWO_BIS)
    set(C3_CIS_RE_DUAL_BIS_BACKEND ON CACHE BOOL "Two public channels")
    set(C3_CIS_RE_DUAL_BIS_RECOVERY ON CACHE BOOL "Three copies per BIS")
    set(C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY ON CACHE BOOL "Two-BIS radio parameters")
    set(C3_CIS_RE_BIG_CONTROL_FOUR_JOBS OFF CACHE BOOL "Seven-job dual profile")
    set(C3_CIS_RE_RX_COMPLETION_TRACE OFF CACHE BOOL "Qualified dual profile")
    set(C3_CIS_RE_RX_LONG_PDU_PROBE OFF CACHE BOOL "100-byte per-BIS profile")
    set(C3_CIS_RE_RX_PAIR_WINDOW_US 780 CACHE STRING "Qualified dual profile")
    set(C3_CIS_RE_RX_DEADLINE_US 750 CACHE STRING "Qualified dual profile")
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.dual.defaults")
endif()

if(C3_AURACAST_REPLACEMENT_SCHED)
    if(C3_AURACAST_SCHED_V3)
        set(C3_CIS_RE_RT_SCHED ON)
        set(C3_CIS_RE_SCHED_V3 ON)
        set(C3_CIS_RE_ACL_STREAM_RECOVERY ON CACHE BOOL "V3 copy recovery across both BISes" FORCE)
        set(C3_CIS_RE_ACL_STREAM_ISR_CHAIN ON CACHE BOOL "V3 ISR-chained BIS1->BIS2 rearming" FORCE)
        set(C3_CIS_RE_RMT_SEQUENCER ON CACHE BOOL "V3 RMT hardware sequencer for 3-copy deadlines" FORCE)
        set(C3_CIS_RE_RMT_COPY_RECOVERY ON CACHE BOOL "V3 3-copy ISR/RMT recovery per BIS" FORCE)
        set(C3_CIS_RE_IRQ_PRIORITY_SHAPING ON CACHE BOOL "V3 BLE/GPTimer/RMT prio 3, I2S prio 1" FORCE)
        set(C3_CIS_RE_I2S_STREAM_FRACTIONAL ON CACHE BOOL "V3 fractional I2S clock sync" FORCE)
        set(C3_CIS_RE_PCM_PREBUFFER_FRAMES "4" CACHE STRING "V3 40ms PCM prebuffer" FORCE)
        set(C3_CIS_RE_I2S_DMA_BUFFERS "4" CACHE STRING "V3 20ms I2S DMA buffers" FORCE)
    else()
        include(${CMAKE_CURRENT_LIST_DIR}/../../components/c3_cis_re/cmake/scheduler_global_defaults.cmake)
    endif()
    foreach(option IN ITEMS
            ACL_IDENTITY_PROBE CONTROLLER_POLL_PROBE ACL_EPOCH_OBSERVE
            ACL_PREFLIGHT_WAKE ACL_RADIO_SCOPE RX_PINNED_HELPERS
            ACL_CONTROLLER_PREFLIGHT ACL_CONTROLLER_NOOP ACL_CONTROLLER_NOOP_BATCH
            ACL_CONTROLLER_LEASE ACL_CONTROLLER_STAGE ACL_CONTROLLER_RX
            ACL_CONTROLLER_BIS ACL_CONTROLLER_REPEAT ACL_CONTROLLER_STEREO
            ACL_CONTROLLER_BUFFERED ACL_CONTROLLER_RECYCLE ACL_CONTROLLER_STREAM
            ACL_STREAM_EARLY_END
            RX_CONSTRUCTOR_NORMAL_MODE RX_REPLACE_START RX_OWNED_END RX_GROUP_PAIR
            RX_REPLACE_RETIRED_STOP RX_OWNED_RETIREMENT RX_SCAN_ADMISSION
            ACTIVITY_ALLOC_GUARD RX_PRESERVE_GLOBAL_CONTROL HANDOFF_NO_RESET
            HANDOFF_RETAIN_SCAN_CONFIG RX_STATIC_OWNER
            DUAL_BIS_RECOVERY DUAL_BIS_BACKEND RX_DUAL_BIS_FIRST_COPY
            ACL_BIS_REPLACEMENT_ROUTES STANDALONE_STREAM)
        set(C3_CIS_RE_${option} ON CACHE BOOL "Mode B replacement scheduler ACL+BIS" FORCE)
    endforeach()
    set(C3_CIS_RE_DUAL_RECORD_BASE 3 CACHE STRING "ACL-preserving backing layout" FORCE)
    set(C3_CIS_RE_ACL_STREAM_SECONDS 0 CACHE STRING "Continuous BIS until stopped" FORCE)
    set(C3_CIS_RE_RX_COMPLETION_TRACE OFF CACHE BOOL "Qualified dual profile" FORCE)
    set(C3_CIS_RE_BIG_CONTROL_FOUR_JOBS OFF CACHE BOOL "Dual BIS control layout" FORCE)
    set(C3_CIS_RE_RX_LONG_PDU_PROBE OFF CACHE BOOL "Mixed stream packet profile" FORCE)
    set(C3_CIS_RE_RX_PAIR_WINDOW_US 780 CACHE STRING "Three-copy receive window" FORCE)
    set(C3_CIS_RE_RX_DEADLINE_US 750 CACHE STRING "Three-copy deadline" FORCE)
    if(C3_AURACAST_SCHED_V3)
        set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.dual.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.sched.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.v3.defaults")
    else()
        set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.dual.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.sched.defaults")
    endif()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../../components/c3_cis_re/cmake/receiver_defaults.cmake)
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/c3_cis_re")
list(APPEND sdkconfig_defaults
    "${ESP_IDF_PATH}/components/mbedtls/config/mbedtls_preset_bt.conf")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
idf_build_set_property(C3_CIS_RE_PAYLOAD_ONLY_BUILD "${C3_CIS_RE_NATIVE_PAYLOAD_ONLY}")
project(auracast_speaker)
