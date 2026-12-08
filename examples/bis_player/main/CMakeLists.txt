idf_build_get_property(c3_payload_build C3_CIS_RE_PAYLOAD_ONLY_BUILD)
if(c3_payload_build)
    set(C3_CIS_RE_NATIVE_PAYLOAD_ONLY ON)
endif()
set(c3_app_codec "")
if(NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    set(c3_app_codec esp_audio_codec)
endif()
option(C3_SAMPLE_CONTROLLER_AUDIO "Experimental known-profile stereo audio with controller stream" OFF)
set(c3_ldfragments "")
if(C3_SAMPLE_CONTROLLER_AUDIO AND NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY AND
   NOT (C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES AND NOT C3_CIS_RE_RT_SCHED))
    set(c3_ldfragments "lc3_dec_iram.lf")
endif()
idf_component_register(SRCS "main.c" "native_bis_app.c" "decode_worker.c" "acl_bis_audio_probe.c" "controller_stream_audio.c" "controller_audio_pair.c" "mixed_sched_activator.c" "ble_console.c" INCLUDE_DIRS "." REQUIRES bt c3_cis_re ${c3_app_codec} nvs_flash LDFRAGMENTS ${c3_ldfragments})

option(C3_SAMPLE_BLE_CONSOLE "Enable BLE Nordic UART Service serial log console" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_BLE_CONSOLE=$<BOOL:${C3_SAMPLE_BLE_CONSOLE}>)

set(C3_SAMPLE_BIS_INDEX "1" CACHE STRING "Single selected BIS for the ISO speaker example")
if(NOT C3_SAMPLE_BIS_INDEX MATCHES "^[12]$")
    message(FATAL_ERROR "C3_SAMPLE_BIS_INDEX must be1 or2")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_BIS_INDEX=${C3_SAMPLE_BIS_INDEX})

if(C3_CIS_RE_NATIVE_PAYLOAD_ONLY AND C3_CIS_RE_DUAL_BIS_BACKEND)
    message(FATAL_ERROR "Encoded two-BIS reception uses examples/iso_receiver; this player dual path requires LC3")
endif()

option(C3_SAMPLE_STREAM_ADAPTER "Use reusable stream-run adapter for player reception" OFF)
if(C3_SAMPLE_STREAM_ADAPTER)
    if(NOT C3_CIS_RE_NATIVE_BACKEND OR C3_CIS_RE_NATIVE_CONTRACT_PROBE OR
       C3_CIS_RE_NATIVE_PAYLOAD_ONLY OR C3_CIS_RE_NRF_NATIVE_SOURCE OR
       C3_CIS_RE_RX_FIXED_CHANNEL GREATER_EQUAL 0 OR
       NOT CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST OR NOT CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED OR
       NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST OR NOT CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST OR
       NOT C3_CIS_RE_BIG_CONTROL_RX_PROBE OR NOT CONFIG_C3_CIS_RE_RX_PARAM_PROBE OR
       CONFIG_FREERTOS_HZ LESS 1000 OR
       C3_CIS_RE_APP_CANCEL_PENDING OR C3_CIS_RE_APP_CANCEL_ACQUISITION OR
       C3_CIS_RE_BIG_CONTROL_DROP_FIRST OR
       (C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY AND NOT C3_CIS_RE_DUAL_BIS_BACKEND))
        message(FATAL_ERROR "Player stream adapter requires normal native BASE/LC3 mode without legacy injection/diagnostic paths")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_STREAM_ADAPTER=$<BOOL:${C3_SAMPLE_STREAM_ADAPTER}>)
option(C3_SAMPLE_BAP_FRONTEND "Use component-owned BAP stream acquisition in the player" OFF)
if(C3_SAMPLE_BAP_FRONTEND AND (NOT C3_SAMPLE_STREAM_ADAPTER OR NOT C3_CIS_RE_BAP_RX_CONTRACT))
    message(FATAL_ERROR "BAP frontend requires C3_SAMPLE_STREAM_ADAPTER and C3_CIS_RE_BAP_RX_CONTRACT")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_BAP_FRONTEND=$<BOOL:${C3_SAMPLE_BAP_FRONTEND}>)

option(C3_SAMPLE_DECODE_WORKER "Copy frames to a static LC3 worker" OFF)
if(C3_SAMPLE_DECODE_WORKER AND (NOT C3_SAMPLE_STREAM_ADAPTER OR C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
    message(FATAL_ERROR "Decode worker requires the LC3 stream adapter")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_DECODE_WORKER=$<BOOL:${C3_SAMPLE_DECODE_WORKER}>)

if(C3_SAMPLE_CONTROLLER_AUDIO AND (NOT C3_CIS_RE_ACL_CONTROLLER_STREAM OR NOT C3_CIS_RE_I2S_PLAYBACK OR C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
    message(FATAL_ERROR "Controller audio requires controller stream, LC3 and board I2S")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_CONTROLLER_AUDIO=$<BOOL:${C3_SAMPLE_CONTROLLER_AUDIO}>)

set(C3_SAMPLE_STREAM_ACL_INTERVAL "240" CACHE STRING "Control ACL interval in1.25ms units for experimental stereo stream")
if(NOT C3_SAMPLE_STREAM_ACL_INTERVAL MATCHES "^[0-9]+$" OR C3_SAMPLE_STREAM_ACL_INTERVAL LESS 24 OR C3_SAMPLE_STREAM_ACL_INTERVAL GREATER 3200)
    message(FATAL_ERROR "Stream ACL interval must be24..3200 units")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_STREAM_ACL_INTERVAL=${C3_SAMPLE_STREAM_ACL_INTERVAL})

target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_BIS_PLAYER_CONTINUOUS=$<BOOL:${C3_BIS_PLAYER_CONTINUOUS}>)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_TIMED_START=$<BOOL:${C3_CIS_RE_I2S_PRESENTATION_START}>)
set(C3_SAMPLE_I2S_EXTRA_DELAY_US "0" CACHE STRING "Player-only positive output phase trim in microseconds")
if(NOT C3_SAMPLE_I2S_EXTRA_DELAY_US MATCHES "^[0-9]+$" OR C3_SAMPLE_I2S_EXTRA_DELAY_US GREATER 10000)
 message(FATAL_ERROR "Player output trim must be0..10000us")
endif()
if(C3_SAMPLE_I2S_EXTRA_DELAY_US GREATER 0 AND (NOT C3_CIS_RE_I2S_PLAYBACK OR NOT C3_CIS_RE_I2S_PRESENTATION_START))
 message(FATAL_ERROR "Player output trim requires timestamped I2S startup")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_I2S_EXTRA_DELAY_US=${C3_SAMPLE_I2S_EXTRA_DELAY_US})

option(C3_SAMPLE_SCHED_STARTUP_CAPTURE "Read scheduler route table before starting the host task" OFF)
if(C3_SAMPLE_SCHED_STARTUP_CAPTURE AND NOT C3_CIS_RE_SCHED_ROUTE_SNAPSHOT)
    message(FATAL_ERROR "Scheduler startup capture requires C3_CIS_RE_SCHED_ROUTE_SNAPSHOT")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_SCHED_STARTUP_CAPTURE=$<BOOL:${C3_SAMPLE_SCHED_STARTUP_CAPTURE}>)

option(C3_SAMPLE_SCHED_STARTUP_TIMERS "Read controller timers before the NimBLE host task starts" OFF)
if(C3_SAMPLE_SCHED_STARTUP_TIMERS AND (NOT C3_CIS_RE_SCHED_TIMER_MMIO_READBACK OR CONFIG_BT_CTRL_MODEM_SLEEP))
    message(FATAL_ERROR "Startup timer capture requires timer readback and controller modem sleep disabled")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_SCHED_STARTUP_TIMERS=$<BOOL:${C3_SAMPLE_SCHED_STARTUP_TIMERS}>)

if(C3_SAMPLE_SCHED_STARTUP_TIMERS)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_vhci_host_send_packet")
endif()

option(C3_SAMPLE_SCHED_NO_RADIO "Hold player before host startup for a scheduler baseline" OFF)
if(C3_SAMPLE_SCHED_NO_RADIO AND NOT C3_SAMPLE_SCHED_STARTUP_TIMERS)
    message(FATAL_ERROR "No-radio scheduler baseline requires startup timer diagnostics")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_SAMPLE_SCHED_NO_RADIO=$<BOOL:${C3_SAMPLE_SCHED_NO_RADIO}>)
