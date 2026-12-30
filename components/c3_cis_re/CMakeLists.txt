option(C3_CIS_RE_NATIVE_PAYLOAD_ONLY "Deliver native BIS SDUs without compiling LC3" OFF)
idf_build_get_property(c3_payload_build C3_CIS_RE_PAYLOAD_ONLY_BUILD)
if(c3_payload_build)
    set(C3_CIS_RE_NATIVE_PAYLOAD_ONLY ON)
endif()
option(C3_CIS_RE_NATIVE_CONTRACT_PROBE "Compile native header validator and task relay probe" OFF)
option(C3_CIS_RE_NATIVE_BACKEND "Build restricted native ISO receiver backend without requiring self-tests" OFF)
if(C3_CIS_RE_NATIVE_CONTRACT_PROBE)
    set(C3_CIS_RE_NATIVE_BACKEND ON)
endif()
set(c3_native_dependencies "")
if(C3_CIS_RE_NATIVE_BACKEND)
    list(APPEND c3_native_dependencies bt)
endif()
option(C3_CIS_RE_NRF_NATIVE_SOURCE "Exclusive synthetic nRF source with native callbacks" OFF)
option(C3_CIS_RE_LEAN_BUILD "Exclude legacy standalone probes, modular scheduler and idle diagnostic rings in RT controller-stream builds" OFF)
if(C3_CIS_RE_NRF_NATIVE_SOURCE)
    if(NOT C3_CIS_RE_RX_GROUP_TRIPLE OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST OR
       CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST OR CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED OR
       C3_CIS_RE_BIS_CLOCK_TRACK)
        message(FATAL_ERROR "nRF native fixture requires triple live RX, no codec/BASE/clock tracking")
    endif()
endif()
set(C3_CIS_RE_RX_FIXED_CHANNEL "-1" CACHE STRING "Exclusive synthetic source channel; -1 disables")
if(NOT C3_CIS_RE_RX_FIXED_CHANNEL STREQUAL "-1")
    if(NOT C3_CIS_RE_RX_FIXED_CHANNEL MATCHES "^(17|31|32|33)$" OR
       NOT CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE OR NOT CONFIG_C3_CIS_RE_RX_WINDOW_PROBE OR
       CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
        message(FATAL_ERROR "Fixed-channel cross-check requires idle non-live normal-format/window fixture; channel17/31/32/33")
    endif()
endif()
option(C3_CIS_RE_RX_ADJACENT_PAIR "Experimental first/middle prequeued pair" OFF)
option(C3_CIS_RE_RX_GROUP_TRIPLE "Experimental three-copy native submission" OFF)
option(C3_CIS_RE_BIG_CONTROL_DROP_FIRST "Fault injection: suppress first map procedure in task" OFF)
if(C3_CIS_RE_BIG_CONTROL_DROP_FIRST AND NOT C3_CIS_RE_BIG_CONTROL_FOUR_JOBS)
    message(FATAL_ERROR "Control-loss injection requires four-job receive fixture")
endif()
option(C3_CIS_RE_BIG_CONTROL_FOUR_JOBS "Three audio copies plus separate control activity" OFF)
if(C3_CIS_RE_BIG_CONTROL_FOUR_JOBS)
    if(NOT C3_CIS_RE_BIG_CONTROL_RX_PROBE OR NOT CONFIG_BT_CTRL_BLE_MAX_ACT_EFF GREATER_EQUAL 5)
        message(FATAL_ERROR "Four jobs require BIG control probe and five logical activities")
    endif()
endif()
option(C3_CIS_RE_BIG_CONTROL_RX_PROBE "Bounded first/middle/control receive experiment" OFF)
if(C3_CIS_RE_BIG_CONTROL_RX_PROBE)
    if(NOT C3_CIS_RE_RX_GROUP_TRIPLE OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST OR C3_CIS_RE_NRF_NATIVE_SOURCE)
        message(FATAL_ERROR "BIG control probe requires real-source triple live RX")
    endif()
endif()
option(C3_CIS_RE_DUAL_BIS_RECOVERY "Receive all three copies of both BISes plus control" OFF)
set(C3_CIS_RE_DUAL_RECORD_BASE "1" CACHE STRING "Experimental dual receive map:1=1..7,2=2/3/8/4/5/6/7,3=1/3/4/5/6/7/8")
if(NOT C3_CIS_RE_DUAL_RECORD_BASE MATCHES "^[123]$")
    message(FATAL_ERROR "Dual record map must be 1, 2 or 3")
endif()
option(C3_CIS_RE_DUAL_BIS_BACKEND "Two public receive channels and paired stereo delivery" OFF)
option(C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY "Bounded BIS1/BIS2 first-copy reception plus BIG control" OFF)
option(C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT "Decode diagnostic second BIS in task context" ON)
if(C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY)
    if(NOT C3_CIS_RE_RX_GROUP_TRIPLE OR NOT C3_CIS_RE_BIG_CONTROL_RX_PROBE OR C3_CIS_RE_BIG_CONTROL_FOUR_JOBS)
        message(FATAL_ERROR "Dual BIS proof requires triple/control slots and no fourth slot")
    endif()
endif()
if(C3_CIS_RE_DUAL_BIS_BACKEND)
    if(NOT C3_CIS_RE_NATIVE_BACKEND OR NOT C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY)
        message(FATAL_ERROR "Two-BIS backend requires native dual radio")
    endif()
endif()
if(C3_CIS_RE_DUAL_BIS_RECOVERY)
    if(NOT C3_CIS_RE_DUAL_BIS_BACKEND OR NOT CONFIG_BT_CTRL_BLE_MAX_ACT_EFF GREATER_EQUAL 8 OR C3_CIS_RE_RX_COMPLETION_TRACE)
        message(FATAL_ERROR "Seven-job recovery requires dual backend, eight native activities, completion trace off")
    endif()
endif()
set(C3_CIS_RE_TWO_BIS_RESERVATION_US "9000" CACHE STRING "Two-BIS group reservation in microseconds")
if(NOT C3_CIS_RE_TWO_BIS_RESERVATION_US MATCHES "^[0-9]+$" OR C3_CIS_RE_TWO_BIS_RESERVATION_US LESS 1000 OR C3_CIS_RE_TWO_BIS_RESERVATION_US GREATER 9500)
    message(FATAL_ERROR "Two-BIS reservation must be1000..9500us; runtime validates actual window fit")
endif()
option(C3_CIS_RE_RX_TIGHT_SPACING_DIAGNOSTIC "Allow known-failing tight long-PDU source for bounded trace only" OFF)
option(C3_CIS_RE_RX_LONG_PDU_PROBE "Traced200-byte PDU triple occupancy930/deadline900" OFF)
if(C3_CIS_RE_RX_TIGHT_SPACING_DIAGNOSTIC AND NOT C3_CIS_RE_RX_LONG_PDU_PROBE)
    message(FATAL_ERROR "Tight spacing diagnostic requires traced long-PDU mode")
endif()
option(C3_CIS_RE_RX_TAIL_MARGIN_PROBE "Isolated triple occupancy800/deadline770 experiment" OFF)
set(rx_triple_window "780")
set(rx_triple_deadline "750")
if(C3_CIS_RE_RX_TAIL_MARGIN_PROBE)
    if(NOT C3_CIS_RE_RX_GROUP_TRIPLE OR NOT C3_CIS_RE_RX_COMPLETION_TRACE)
        message(FATAL_ERROR "Tail margin experiment requires traced three-copy mode")
    endif()
    set(rx_triple_window "800")
    set(rx_triple_deadline "770")
endif()
if(C3_CIS_RE_RX_LONG_PDU_PROBE)
    if(C3_CIS_RE_RX_TAIL_MARGIN_PROBE OR NOT C3_CIS_RE_RX_GROUP_TRIPLE OR NOT C3_CIS_RE_RX_COMPLETION_TRACE)
        message(FATAL_ERROR "Long PDU mode requires traced triple mode without tail-margin mode")
    endif()
    set(rx_triple_window "930")
    set(rx_triple_deadline "900")
endif()
if(C3_CIS_RE_RX_GROUP_TRIPLE)
    if(NOT C3_CIS_RE_RX_ADJACENT_PAIR OR NOT C3_CIS_RE_RX_GROUP_PAIR OR
       NOT CONFIG_BT_CTRL_BLE_MAX_ACT_EFF GREATER_EQUAL 4 OR
       NOT C3_CIS_RE_RX_PAIR_WINDOW_US STREQUAL rx_triple_window OR
       NOT C3_CIS_RE_RX_DEADLINE_US STREQUAL rx_triple_deadline)
        message(FATAL_ERROR "Three-copy timing must match780/750, tail800/770 or long-PDU930/900")
    endif()
endif()
set(c3_codec_dependencies "")
if(NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    list(APPEND c3_codec_dependencies esp_audio_codec)
endif()
option(C3_CIS_RE_CONTROLLER_POLL_PROBE "Read-only eight-sample controller poll context observer" OFF)
idf_component_register(
    SRCS "c3_sync_probe.c" "c3_bt_probe.c" "c3_acl_trace.c" "c3_cis.c" "c3_cis_llcp.c" "c3_cis_isoal_rx.c" "c3_cis_pdu.c" "c3_cis_rx.c" "c3_llcp_hook.c" "c3_kernel_dispatch_probe.c" "c3_task_handoff.c"
    INCLUDE_DIRS "include" "schedulers/common/include" "schedulers/rt_flat/include" "schedulers/global_mode_b/include"
    PRIV_INCLUDE_DIRS "priv_include" "schedulers/common/priv_include" "schedulers/global_mode_b/priv_include"
    PRIV_REQUIRES bt spi_flash esp_hal_i2s esp_hal_rmt esp_hal_security esp_security hal esp_hw_support
    REQUIRES ${c3_codec_dependencies} esp_timer esp_driver_gptimer esp_driver_i2s esp_driver_gpio freertos log
)
if(NOT C3_CIS_RE_LEAN_BUILD)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_dtm_probe.c")
endif()

option(C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES "Require installed replacement insert/remove for mixed BIS" OFF)

option(C3_CIS_RE_ACL_IDENTITY_PROBE "Read-only connected ACL identity and scheduler snapshot" OFF)
if(C3_CIS_RE_ACL_IDENTITY_PROBE)
    if(NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE)
        message(FATAL_ERROR "ACL identity probe requires recovered manager snapshot support")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_coex_probe.c" "c3_coex_identity.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_IDENTITY_PROBE=$<BOOL:${C3_CIS_RE_ACL_IDENTITY_PROBE}>)

target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_TIGHT_SPACING_DIAGNOSTIC=$<BOOL:${C3_CIS_RE_RX_TIGHT_SPACING_DIAGNOSTIC}>)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_LONG_PDU_PROBE=$<BOOL:${C3_CIS_RE_RX_LONG_PDU_PROBE}>)

target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_NRF_NATIVE_SOURCE=$<BOOL:${C3_CIS_RE_NRF_NATIVE_SOURCE}>)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_FIXED_CHANNEL=${C3_CIS_RE_RX_FIXED_CHANNEL})

target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_BIG_CONTROL_FOUR_JOBS=$<BOOL:${C3_CIS_RE_BIG_CONTROL_FOUR_JOBS}>)

target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_BIG_CONTROL_RX_PROBE=$<BOOL:${C3_CIS_RE_BIG_CONTROL_RX_PROBE}>)

target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_dual.c" "c3_bis_packet_router.c" "c3_bis_encoded.c")
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_DUAL_RECORD_BASE=${C3_CIS_RE_DUAL_RECORD_BASE})
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_DUAL_BIS_RECOVERY=$<BOOL:${C3_CIS_RE_DUAL_BIS_RECOVERY}>)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_DUAL_BIS_BACKEND=$<BOOL:${C3_CIS_RE_DUAL_BIS_BACKEND}>)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY=$<BOOL:${C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY}>)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT=$<BOOL:${C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT}>)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_TWO_BIS_RESERVATION_US=${C3_CIS_RE_TWO_BIS_RESERVATION_US})
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_GROUP_TRIPLE=$<BOOL:${C3_CIS_RE_RX_GROUP_TRIPLE}>)

target_sources(${COMPONENT_LIB} PRIVATE "c3_llcp_pack_source.c" "c3_llcp_record.c" "c3_llcp_tx_route.c" "c3_cis_procedure.c")
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_BIG_CONTROL_DROP_FIRST=$<BOOL:${C3_CIS_RE_BIG_CONTROL_DROP_FIRST}>)
target_sources(${COMPONENT_LIB} PRIVATE "c3_handoff_idle.c" "c3_bis_crypto.c" "c3_big_control_watch.c" "c3_bis_pdu.c" "c3_biginfo.c" "c3_big_control.c" "c3_bis_channel.c" "c3_bis_plan.c" "c3_radio_jobs.c" "c3_radio_group.c")
target_sources(${COMPONENT_LIB} PRIVATE "c3_program_re.c" "c3_rx_record_re.c" "c3_rx_deadline.c" "c3_bis_clock.c" "c3_bis_sequence.c" "c3_bis_sdu_queue.c" "c3_bis_sdu_task.c" "c3_bis_sdu_view.c" "c3_bis_receiver.c" "c3_bis_receiver_service.c" "c3_bis_receiver_owner.c" "c3_bis_owner_task.c" "c3_bis_reacquire.c" "c3_bis_timing.c")
option(C3_CIS_RE_RX_BIS_PROBE "Synthetic unframed BIS header receive diagnostic" OFF)
if(C3_CIS_RE_RX_BIS_PROBE)
    if(NOT C3_CIS_RE_RX_STREAM_PROBE)
        message(FATAL_ERROR "BIS diagnostic requires fixed RX stream probe")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_BIS_PROBE=1)
endif()

if(CONFIG_C3_CIS_RE_LLCP_PACK_PROBE)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_llcp_pack_probe.c")
endif()

if(CONFIG_C3_CIS_RE_ALLOCATOR_OBSERVER)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_allocator_observer.c")
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=ble_con_funcs_reset")
endif()

if(CONFIG_C3_CIS_RE_LLCP_FORMAT_ANCHOR)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_llcp_patch_anchor.c")
endif()

if(CONFIG_C3_CIS_RE_LLCP_WRAP)
    # Extract the wrapper even when an encoded-only application never calls
    # the diagnostic hook API; the controller archive still references it.
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=r_lld_llcp_rx_ind_handler_hack"
        "-Wl,--undefined=__wrap_r_lld_llcp_rx_ind_handler_hack")
endif()

if(CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE OR
   CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE)
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=ble_con_funcs_reset")
endif()

set(_c3_wrap_sch_prog_push OFF)
if(CONFIG_C3_CIS_RE_ACL_TRACE)
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=r_lld_con_evt_start_cbk_eco"
        "-Wl,--wrap=r_lld_con_frm_cbk"
        "-Wl,--wrap=r_lld_con_tx_prog"
        "-Wl,--wrap=r_lld_con_rx"
        "-Wl,--wrap=r_rwip_timer_hus_set"
        "-Wl,--wrap=r_sch_arb_insert")
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=r_sch_prog_rx_isr"
        "-Wl,--wrap=r_sch_prog_tx_isr"
        "-Wl,--wrap=r_sch_prog_skip_isr"
        "-Wl,--wrap=r_sch_prog_end_isr_hack")
    if(CONFIG_C3_CIS_RE_TX_STATE_TRACE)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_lld_con_tx_eco")
    endif()
    if(CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_sch_arb_remove")
    endif()
    if(CONFIG_C3_CIS_RE_PROGRAM_TRACE AND NOT C3_CIS_RE_LEAN_BUILD)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_sch_prog_push")
        set(_c3_wrap_sch_prog_push ON)
    endif()
endif()

if(CONFIG_C3_CIS_RE_DTM_DESCRIPTOR_PROBE AND NOT C3_CIS_RE_LEAN_BUILD)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_lld_rxdesc_check_hack")
endif()

if(CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_lld_rxdesc_check_hack")
    if(NOT C3_CIS_RE_LEAN_BUILD)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_lld_sync_trunc_ind" "-Wl,--wrap=r_lld_calc_aux_rx"
            "-Wl,--wrap=r_lld_sync_process_pkt_rx_pkt_check" "-Wl,--wrap=r_sch_prog_push")
        set(_c3_wrap_sch_prog_push ON)
    endif()
endif()

if(CONFIG_C3_CIS_RE_RX_PARAM_PROBE AND NOT C3_CIS_RE_LEAN_BUILD)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rx_param_probe.c")
    if(NOT C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_sch_arb_insert"
            "-Wl,--wrap=r_sch_prog_end_isr_hack")
    endif()
endif()

if(CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE)
    option(C3_CIS_RE_RX_ACTIVITY_ID_ONLY
        "Idle RX experiment: clear inherited bit11 of activity identity" OFF)
    set(C3_CIS_RE_RX_ACTIVITY_ID_VALUE "0" CACHE STRING
        "Guarded idle RX identity experiment:0,1,2")
    if(NOT C3_CIS_RE_RX_ACTIVITY_ID_VALUE MATCHES "^[012]$")
        message(FATAL_ERROR "RX identity experiment accepts0,1,2 only")
    endif()
    if(NOT C3_CIS_RE_RX_ACTIVITY_ID_ONLY AND
       NOT C3_CIS_RE_RX_ACTIVITY_ID_VALUE STREQUAL "0")
        message(FATAL_ERROR "Nonzero RX identity requires guarded identity probe")
    endif()
    option(C3_CIS_RE_RX_BACKING_SLOT1 "Exclusive idle RX backing1/2 selected by identity" OFF)
    option(C3_CIS_RE_RX_JOB_CALLBACK "Exclusive single-job callback qualification" OFF)
    if(C3_CIS_RE_RX_JOB_CALLBACK AND NOT C3_CIS_RE_LEAN_BUILD)
        if(NOT C3_CIS_RE_RX_BACKING_SLOT1 OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
            message(FATAL_ERROR "Job callback probe requires live BIS backing experiment")
        endif()
        target_sources(${COMPONENT_LIB} PRIVATE "c3_radio_callback_probe.c")
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_lld_rxdesc_free")
        if(NOT C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_sch_arb_remove")
        endif()
    endif()
    if(C3_CIS_RE_RX_BACKING_SLOT1 AND
       (NOT C3_CIS_RE_RX_ACTIVITY_ID_ONLY OR
        C3_CIS_RE_RX_ACTIVITY_ID_VALUE STREQUAL "0"))
        message(FATAL_ERROR "Backing experiment requires identity1 or2 probe")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        C3_CIS_RE_RX_BACKING_SLOT1=$<BOOL:${C3_CIS_RE_RX_BACKING_SLOT1}>
        C3_CIS_RE_RX_JOB_CALLBACK=$<BOOL:${C3_CIS_RE_RX_JOB_CALLBACK}>
        C3_CIS_RE_RX_ACTIVITY_ID_VALUE=${C3_CIS_RE_RX_ACTIVITY_ID_VALUE}
        C3_CIS_RE_RX_ACTIVITY_ID_ONLY=$<BOOL:${C3_CIS_RE_RX_ACTIVITY_ID_ONLY}>)
    set(C3_CIS_RE_RX_FORMAT_CONTROL "42" CACHE STRING
        "Raw RX fixture control: stock periodic 42 or stock DTM RX 29")
    if(NOT C3_CIS_RE_RX_FORMAT_CONTROL STREQUAL "42" AND
       NOT C3_CIS_RE_RX_FORMAT_CONTROL STREQUAL "29")
        message(FATAL_ERROR "RX fixture control must be recovered value 42 or 29")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        C3_CIS_RE_RX_FORMAT_CONTROL=${C3_CIS_RE_RX_FORMAT_CONTROL})
    option(C3_CIS_RE_RX_REQUEST_EVENT_END
        "Idle RX hypothesis: request bounded hardware ends after copied payloads" OFF)
    if(C3_CIS_RE_RX_REQUEST_EVENT_END)
        if(NOT CONFIG_C3_CIS_RE_RX_WINDOW_PROBE OR
           NOT C3_CIS_RE_RX_FORMAT_CONTROL STREQUAL "29")
            message(FATAL_ERROR "Hardware end probe requires idle window and control29")
        endif()
        set(C3_CIS_RE_RX_END_QUOTA "1" CACHE STRING "RX end quota;0 means sustained reception")
        if(NOT C3_CIS_RE_RX_END_QUOTA MATCHES "^[0-9]+$" OR
           C3_CIS_RE_RX_END_QUOTA GREATER 1000000)
            message(FATAL_ERROR "Hardware end quota must be0..1000000")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            C3_CIS_RE_RX_REQUEST_EVENT_END=1
            C3_CIS_RE_RX_END_QUOTA=${C3_CIS_RE_RX_END_QUOTA})
    endif()
    option(C3_CIS_RE_RX_DEADLINE_PROBE
        "Idle RX experiment: GPTimer hardware-end deadline from callback" OFF)
    set(C3_CIS_RE_RX_DEADLINE_US "8000" CACHE STRING "Diagnostic stop-request delay, microseconds")
    if(C3_CIS_RE_RX_DEADLINE_PROBE)
        option(C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR
            "Diagnostic: receive deadline measured from scheduled BIS anchor" OFF)
        if(C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR)
            if(NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
                message(FATAL_ERROR "Anchor deadline requires qualified live BIS fine-time patch")
            endif()
            target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR=1)
        endif()
        option(C3_CIS_RE_RX_SHORT_DEADLINE_PROBE
            "Isolated single-copy 400/500/750us stop-request experiment" OFF)
        set(rx_deadline_min 1000)
        if(C3_CIS_RE_RX_SHORT_DEADLINE_PROBE)
            if((C3_CIS_RE_RX_GROUP_PAIR AND NOT C3_CIS_RE_RX_ADJACENT_PAIR) OR NOT C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR)
                message(FATAL_ERROR "Short deadline requires single-copy RX and anchor timing")
            endif()
            set(rx_deadline_min 400)
        endif()
        if(NOT C3_CIS_RE_RX_DEADLINE_US MATCHES "^[0-9]+$" OR
           C3_CIS_RE_RX_DEADLINE_US LESS rx_deadline_min OR C3_CIS_RE_RX_DEADLINE_US GREATER 8000 OR
           (C3_CIS_RE_RX_DEADLINE_US LESS 1000 AND
            NOT C3_CIS_RE_RX_DEADLINE_US STREQUAL "750" AND
            NOT (C3_CIS_RE_RX_TAIL_MARGIN_PROBE AND C3_CIS_RE_RX_DEADLINE_US STREQUAL "770") AND
            NOT (C3_CIS_RE_RX_LONG_PDU_PROBE AND C3_CIS_RE_RX_DEADLINE_US STREQUAL "900") AND
            NOT C3_CIS_RE_RX_DEADLINE_US STREQUAL "500" AND
            NOT C3_CIS_RE_RX_DEADLINE_US STREQUAL "400"))
            message(FATAL_ERROR "Deadline requires1000..8000us, or isolated400/500/750us experiment")
        endif()
        if(NOT C3_CIS_RE_RX_REQUEST_EVENT_END OR
           NOT CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM OR
           NOT CONFIG_GPTIMER_ISR_CACHE_SAFE)
            message(FATAL_ERROR "Deadline requires end request and cache-safe GPTimer controls")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            C3_CIS_RE_RX_DEADLINE_PROBE=1
            C3_CIS_RE_RX_DEADLINE_US=${C3_CIS_RE_RX_DEADLINE_US})
    endif()
    option(C3_CIS_RE_RX_END_ON_PACKET
        "Idle RX experiment: copied-packet end plus deadline fallback" OFF)
    if(C3_CIS_RE_RX_END_ON_PACKET)
        if(NOT C3_CIS_RE_RX_REQUEST_EVENT_END OR
           NOT C3_CIS_RE_RX_DEADLINE_PROBE)
            message(FATAL_ERROR "Combined end requires request and deadline probes")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            C3_CIS_RE_RX_END_ON_PACKET=1)
    endif()
    option(C3_CIS_RE_RX_END_AFTER_CAPTURE
        "Idle RX experiment: continue guarded packet end after four-copy quota" OFF)
    if(C3_CIS_RE_RX_END_AFTER_CAPTURE)
        if(NOT C3_CIS_RE_RX_END_ON_PACKET OR NOT CONFIG_C3_CIS_RE_RX_WINDOW_PROBE)
            message(FATAL_ERROR "Post-capture end requires packet end and window probes")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_END_AFTER_CAPTURE=1)
    endif()
    option(C3_CIS_RE_RX_STREAM_PROBE "Idle RX: fixed four-slot SPSC payload delivery" OFF)
    if(C3_CIS_RE_RX_STREAM_PROBE)
        if(NOT C3_CIS_RE_RX_END_AFTER_CAPTURE)
            message(FATAL_ERROR "Stream probe requires guarded post-capture packet completion")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_STREAM_PROBE=1)
    endif()
    option(C3_CIS_RE_RX_RESERVATION_PROBE "Idle RX: configurable bounded reservation" OFF)
    set(C3_CIS_RE_RX_RESERVATION_HUS "18000" CACHE STRING "RX reservation in half microseconds")
    if(C3_CIS_RE_RX_RESERVATION_PROBE)
        if(NOT C3_CIS_RE_RX_STREAM_PROBE)
            message(FATAL_ERROR "Reservation experiment requires bounded stream probe")
        endif()
        if(NOT C3_CIS_RE_RX_RESERVATION_HUS MATCHES "^[0-9]+$" OR
           C3_CIS_RE_RX_RESERVATION_HUS LESS 625 OR C3_CIS_RE_RX_RESERVATION_HUS GREATER 18000)
            message(FATAL_ERROR "RX reservation must be 625..18000 half microseconds")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_RESERVATION_PROBE=1
            C3_CIS_RE_RX_RESERVATION_HUS=${C3_CIS_RE_RX_RESERVATION_HUS})
    endif()
    option(C3_CIS_RE_RX_CHANNEL_PROBE "Idle RX: one off-channel event per eight events" OFF)
    if(C3_CIS_RE_RX_CHANNEL_PROBE)
        if(NOT C3_CIS_RE_RX_RESERVATION_PROBE)
            message(FATAL_ERROR "Channel experiment requires reserved bounded stream")
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_CHANNEL_PROBE=1)
    endif()
    option(C3_CIS_RE_RX_CLEAR_DTM_CONTROL
        "Idle RX hypothesis: clear stock DTM register bit27" OFF)
    if(C3_CIS_RE_RX_CLEAR_DTM_CONTROL)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            C3_CIS_RE_RX_CLEAR_DTM_CONTROL=1)
    endif()

endif()

if(CONFIG_C3_CIS_RE_RX_BOUND_END_PROBE AND NOT C3_CIS_RE_LEAN_BUILD)
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=r_sch_prog_push")
    set(_c3_wrap_sch_prog_push ON)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_SCH_PROG_PUSH_WRAPPED=$<BOOL:${_c3_wrap_sch_prog_push}>)

if(CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE AND CONFIG_C3_CIS_RE_DTM_DESCRIPTOR_PROBE
   AND NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
    message(FATAL_ERROR "Combined periodic/DTM wrappers require explicit BIS live handoff")
endif()
if(CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
    set(C3_CIS_RE_RX_RUN_SECONDS "0" CACHE STRING "Live RX task duration;0 has no time limit")
    if(NOT C3_CIS_RE_RX_RUN_SECONDS MATCHES "^[0-9]+$" OR
       C3_CIS_RE_RX_RUN_SECONDS GREATER 3600)
        message(FATAL_ERROR "Live RX duration must be0..3600seconds")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC
        C3_CIS_RE_RX_RUN_SECONDS=${C3_CIS_RE_RX_RUN_SECONDS})
    if(NOT C3_CIS_RE_RX_STREAM_PROBE OR NOT C3_CIS_RE_RX_DEADLINE_PROBE OR
       NOT C3_CIS_RE_RX_REQUEST_EVENT_END OR NOT C3_CIS_RE_RX_RESERVATION_PROBE OR
       NOT C3_CIS_RE_RX_CLEAR_DTM_CONTROL OR C3_CIS_RE_RX_CHANNEL_PROBE OR
       NOT C3_CIS_RE_RX_FORMAT_CONTROL STREQUAL "29")
        message(FATAL_ERROR "Live BIS requires the proven guarded RX stream/end fixture")
    endif()
endif()

target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_handoff.c")
if(CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
    target_include_directories(${COMPONENT_LIB} PRIVATE
        "$ENV{IDF_PATH}/components/bt/host/nimble/nimble/nimble/host/src")
endif()

target_sources(${COMPONENT_LIB} PRIVATE "c3_base.c")
target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_profile.c")
target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_rx_loop.c" "c3_bis_rx_session.c")
target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_rx_candidate.c" "c3_bis_sync_request.c" "c3_bis_periodic_reports.c" "c3_bis_gap_sync.c" "c3_bis_acquisition_drain.c" "c3_bis_acquisition_task.c" "c3_bis_acquisition.c" "c3_bis_acquisition_handoff.c")

target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_rx_policy.c")
target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_audio_ingress.c")
if(NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_lc3_decoder.c" "c3_lc3_stereo.c" "c3_lc3_session.c" "c3_lc3_stereo_probe.c")
endif()

target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_repetition.c")

# Native sync producer activity+26 encoding; antenna units remain unqualified.
set(C3_CIS_RE_RX_WINDOW_INPUT "8000" CACHE STRING "Diagnostic native short-window input; no asserted RF units")
if(NOT C3_CIS_RE_RX_WINDOW_INPUT MATCHES "^[0-9]+$" OR
   C3_CIS_RE_RX_WINDOW_INPUT LESS 100 OR C3_CIS_RE_RX_WINDOW_INPUT GREATER 16000)
    message(FATAL_ERROR "RX window input must be100..16000 (native short encoding only)")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RX_WINDOW_INPUT=${C3_CIS_RE_RX_WINDOW_INPUT})

option(C3_CIS_RE_BIS_FIRST_THIRD "Bounded missed-first retry on third opportunity" OFF)
if(C3_CIS_RE_BIS_FIRST_THIRD)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_BIS_FIRST_THIRD=1)
endif()
set(C3_CIS_RE_BIS_SUBEVENT "1" CACHE STRING "Diagnostic BIS subevent:1..3,0 rotates per event")
if(C3_CIS_RE_RX_JOB_CALLBACK AND NOT C3_CIS_RE_BIS_SUBEVENT MATCHES "^[13]$")
    message(FATAL_ERROR "Job callback qualification supports first or third subevent only")
endif()
if(NOT C3_CIS_RE_BIS_SUBEVENT MATCHES "^[0-3]$")
    message(FATAL_ERROR "BIS diagnostic subevent must be0..3")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_BIS_SUBEVENT=${C3_CIS_RE_BIS_SUBEVENT})

option(C3_CIS_RE_FIRST_BROADCAST "Select first periodic broadcast announcement instead of fixed ID" OFF)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_FIRST_BROADCAST=$<BOOL:${C3_CIS_RE_FIRST_BROADCAST}>)
set(C3_CIS_RE_BROADCAST_ID "-1" CACHE STRING "Requested decimal24bit Broadcast_ID; -1 retains diagnostic first-candidate mode")
if(NOT C3_CIS_RE_BROADCAST_ID MATCHES "^(-1|[0-9]+)$")
    message(FATAL_ERROR "Broadcast_ID must be decimal0..16777215 or -1")
endif()
if(C3_CIS_RE_BROADCAST_ID GREATER 16777215)
    message(FATAL_ERROR "Broadcast_ID exceeds24bits")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_BROADCAST_ID=${C3_CIS_RE_BROADCAST_ID})
target_sources(${COMPONENT_LIB} PRIVATE "c3_broadcast_select.c")
set(C3_CIS_RE_BROADCAST_ADDRESS "" CACHE STRING "Optional conventional broadcast advertiser address")
set(C3_CIS_RE_BROADCAST_ADDRESS_TYPE "0" CACHE STRING "Broadcast address type public0/random1")
set(C3_CIS_RE_BROADCAST_SID "0" CACHE STRING "Broadcast advertiser SID0..15")
if(NOT C3_CIS_RE_BROADCAST_ADDRESS_TYPE MATCHES "^[01]$" OR
   NOT C3_CIS_RE_BROADCAST_SID MATCHES "^([0-9]|1[0-5])$")
    message(FATAL_ERROR "Invalid broadcast address type or SID")
endif()
if(NOT C3_CIS_RE_BROADCAST_ADDRESS STREQUAL "")
    if(C3_CIS_RE_BROADCAST_ID LESS 0)
        message(FATAL_ERROR "Address filter requires a requested Broadcast_ID")
    endif()
    string(REPLACE ":" ";" address_parts "${C3_CIS_RE_BROADCAST_ADDRESS}")
    list(LENGTH address_parts address_count)
    if(NOT address_count EQUAL 6)
        message(FATAL_ERROR "Broadcast address must have six hexadecimal octets")
    endif()
    foreach(part IN LISTS address_parts)
        if(NOT part MATCHES "^[0-9a-fA-F][0-9a-fA-F]$")
            message(FATAL_ERROR "Invalid broadcast address octet")
        endif()
    endforeach()
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_BROADCAST_ADDRESS="${C3_CIS_RE_BROADCAST_ADDRESS}"
    C3_CIS_RE_BROADCAST_ADDRESS_TYPE=${C3_CIS_RE_BROADCAST_ADDRESS_TYPE}
    C3_CIS_RE_BROADCAST_SID=${C3_CIS_RE_BROADCAST_SID})

target_sources(${COMPONENT_LIB} PRIVATE "c3_adv_reassembly.c")
option(C3_CIS_RE_PERIODIC_CHAIN_RESERVE "Diagnostic: reserve5ms for owned idle periodic sync" OFF)
option(C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE "Diagnostic: clear one activity channel mode bit for one idle periodic event" OFF)
set(C3_CIS_RE_PERIODIC_CHANNEL_CLEAR_BIT "15" CACHE STRING "One-event channel bit experiment: 14 or 15")
option(C3_CIS_RE_PERIODIC_EXPLICIT_CHANNEL_PROBE "One event: use software CSA2 channel with native4000 mode" OFF)
if(C3_CIS_RE_PERIODIC_EXPLICIT_CHANNEL_PROBE)
    if(NOT C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE OR NOT C3_CIS_RE_PERIODIC_EVENT_TRACE)
        message(FATAL_ERROR "Explicit channel requires guarded mutation and event trace")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_PERIODIC_EXPLICIT_CHANNEL_PROBE=1)
endif()
option(C3_CIS_RE_ET_QUEUE_OBSERVE "Read-only task samples of native multi-entry programmer queue" OFF)
if(C3_CIS_RE_ET_QUEUE_OBSERVE AND NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE)
    message(FATAL_ERROR "ET queue observation requires periodic sync trace")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ET_QUEUE_OBSERVE=$<BOOL:${C3_CIS_RE_ET_QUEUE_OBSERVE}>)
option(C3_CIS_RE_PERIODIC_EVENT_TRACE "Diagnostic: capture packets/EOF around periodic program4..6" OFF)
if(C3_CIS_RE_PERIODIC_EVENT_TRACE)
    if(NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE)
        message(FATAL_ERROR "Event capture requires periodic sync trace")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_PERIODIC_EVENT_TRACE=1)
    if(NOT C3_CIS_RE_LEAN_BUILD)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_rwble_isr_hack" "-Wl,--wrap=r_rwbtdm_isr_wrapper_hack")
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_lld_sync_frm_eof_isr")
    endif()
endif()
if(C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE)
    if(NOT C3_CIS_RE_PERIODIC_CHANNEL_CLEAR_BIT MATCHES "^(14|15)$")
        message(FATAL_ERROR "Channel experiment accepts only recovered mode field bits14/15")
    endif()
    if(NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
        message(FATAL_ERROR "Channel bit experiment requires traced idle BIS fixture")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE=1 C3_CIS_RE_PERIODIC_CHANNEL_CLEAR_BIT=${C3_CIS_RE_PERIODIC_CHANNEL_CLEAR_BIT})
endif()
if(C3_CIS_RE_PERIODIC_CHAIN_RESERVE)
    if(NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST OR NOT C3_CIS_RE_RX_RESERVATION_PROBE)
        message(FATAL_ERROR "Periodic chain reservation requires traced existing arbiter wrapper")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_PERIODIC_CHAIN_RESERVE=1)
endif()

option(C3_CIS_RE_PERIODIC_END_PROBE "Diagnostic: one guarded periodic hardware completion request" OFF)
if(C3_CIS_RE_PERIODIC_END_PROBE)
    if(NOT C3_CIS_RE_PERIODIC_EVENT_TRACE OR C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE)
        message(FATAL_ERROR "Periodic end probe requires event trace and channel mutation OFF")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_PERIODIC_END_PROBE=1)
endif()

option(C3_CIS_RE_RX_REPLACE_START "Reconstructed single RX event start" OFF)
if(C3_CIS_RE_RX_REPLACE_START)
    if(NOT C3_CIS_RE_RX_JOB_CALLBACK OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST)
        message(FATAL_ERROR "Replacement start requires BIS live job callback")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_REPLACE_START=1)
endif()

option(C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE "Fault isolation: first8-only diagnostics" OFF)
option(C3_CIS_RE_RX_OWNED_STOP "Quiesce owned event before native HCI cleanup" OFF)
option(C3_CIS_RE_RX_STATIC_OWNER "Preallocated receive constructor object" OFF)
option(C3_CIS_RE_RX_REPLACE_CONSTRUCTOR "Reconstructed RX-only constructor" OFF)
option(C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE "Experimental constructor without transient global test bits" OFF)
if(C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE)
    if(NOT C3_CIS_RE_RX_REPLACE_CONSTRUCTOR OR NOT CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE OR
       NOT C3_CIS_RE_RX_CLEAR_DTM_CONTROL OR NOT C3_CIS_RE_ACTIVITY_ALLOC_GUARD)
        message(FATAL_ERROR "Normal constructor requires replacement, normal format, control clearing and allocation guard")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE=1)
endif()
option(C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL "Experimental normal RX completion without whole-register control clear" OFF)
if(C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL)
    if(NOT C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE OR NOT C3_CIS_RE_RX_JOB_CALLBACK)
        message(FATAL_ERROR "Global control preservation requires normal constructor and owned job callbacks")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL=1)
endif()
option(C3_CIS_RE_RX_REPLACE_CLEANUP "Component-owned inactive RX cleanup" OFF)
option(C3_CIS_RE_RX_OWNED_END "Experimental RX end gated by exact queue ownership instead of ACL idle" OFF)
if(C3_CIS_RE_RX_OWNED_END)
    if(NOT C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL OR NOT C3_CIS_RE_RX_REQUEST_EVENT_END OR
       NOT C3_CIS_RE_RX_DEADLINE_PROBE)
        message(FATAL_ERROR "Owned end requires normal control preservation, end requests and owned deadlines")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_OWNED_END=1)
endif()
option(C3_CIS_RE_RX_REPLACE_RETIRED_STOP "Experimental retired-only RX stop without shared mode/control writes" OFF)
if(C3_CIS_RE_RX_REPLACE_RETIRED_STOP)
    if(NOT C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL OR NOT C3_CIS_RE_RX_REPLACE_CLEANUP OR
       NOT C3_CIS_RE_RX_OWNED_STOP)
        message(FATAL_ERROR "Retired stop requires normal-mode control preservation, replacement cleanup and owned retirement")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_REPLACE_RETIRED_STOP=1)
endif()
option(C3_CIS_RE_RX_GROUP_PAIR "Bounded first/third pair under one reservation" OFF)
set(C3_CIS_RE_RX_PAIR_WINDOW_US "1000" CACHE STRING "Paired occupancy: qualified1000/1200 or adjacent600/700/750/780/800us")
if(NOT C3_CIS_RE_RX_PAIR_WINDOW_US MATCHES "^(600|700|750|780|800|930|1000|1200)$")
    message(FATAL_ERROR "Paired occupancy accepts1000/1200 or isolated adjacent600/700/750/780/800us")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RX_PAIR_WINDOW_US=${C3_CIS_RE_RX_PAIR_WINDOW_US})
set(C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY "0" CACHE STRING "Diagnostic: miss first every0/8 BIG events")
if(NOT C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY MATCHES "^(0|8)$" OR
   (NOT C3_CIS_RE_RX_GROUP_PAIR AND NOT C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY STREQUAL "0"))
    message(FATAL_ERROR "Forced first miss accepts0/8 and requires group pair")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY=${C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY})
set(C3_CIS_RE_DUAL_FIRST_ACTIVITY "1")
if(C3_CIS_RE_DUAL_RECORD_BASE STREQUAL "2")
    set(C3_CIS_RE_DUAL_FIRST_ACTIVITY "2")
endif()
if(C3_CIS_RE_RX_GROUP_PAIR)
    if(NOT C3_CIS_RE_RX_ADJACENT_PAIR AND NOT C3_CIS_RE_RX_PAIR_WINDOW_US STREQUAL C3_CIS_RE_RX_DEADLINE_US)
        message(FATAL_ERROR "Paired programmer occupancy and anchor deadline must match")
    endif()
    if(NOT C3_CIS_RE_RX_REPLACE_CLEANUP OR NOT C3_CIS_RE_RX_REPLACE_START OR
       NOT C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR OR C3_CIS_RE_BIS_FIRST_THIRD OR
       NOT C3_CIS_RE_BIS_SUBEVENT STREQUAL "1" OR
       NOT C3_CIS_RE_RX_ACTIVITY_ID_VALUE STREQUAL C3_CIS_RE_DUAL_FIRST_ACTIVITY)
        message(FATAL_ERROR "Group pair requires replacement lifecycle, first/matching activity ID and anchor deadline; reactive retry OFF")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_GROUP_PAIR=1)
endif()
if(C3_CIS_RE_RX_REPLACE_CLEANUP)
    if(NOT C3_CIS_RE_RX_REPLACE_CONSTRUCTOR)
        message(FATAL_ERROR "Replacement cleanup requires replacement constructor")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_REPLACE_CLEANUP=1)
endif()
if(C3_CIS_RE_RX_REPLACE_CONSTRUCTOR)
    if(NOT C3_CIS_RE_RX_STATIC_OWNER)
        message(FATAL_ERROR "Replacement constructor requires static owner")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_REPLACE_CONSTRUCTOR=1)
endif()
if(C3_CIS_RE_RX_STATIC_OWNER)
    if(NOT C3_CIS_RE_RX_OWNED_STOP)
        message(FATAL_ERROR "Static owner requires qualified owned stop")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rx_owner.c")
    target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_STATIC_OWNER=1)
endif()
if(C3_CIS_RE_RX_OWNED_STOP)
    if(NOT C3_CIS_RE_RX_REPLACE_START OR NOT C3_CIS_RE_RX_JOB_CALLBACK)
        message(FATAL_ERROR "Owned stop requires replacement start and job callback")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_OWNED_STOP=1)
endif()
if(C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE=1)
endif()

option(C3_CIS_RE_BIS_CLOCK_TRACK "Experimental task-side BIS clock tracking" OFF)
if(C3_CIS_RE_BIS_CLOCK_TRACK)
 target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_BIS_CLOCK_TRACK=1)
endif()

# Smaller acquisition margins are bounded single-copy experiments only.
set(C3_CIS_RE_RX_EARLY_US "400" CACHE STRING "Experimental BIS acquisition margin in microseconds")
if(NOT C3_CIS_RE_RX_EARLY_US MATCHES "^[0-9]+$" OR
   C3_CIS_RE_RX_EARLY_US LESS 0 OR C3_CIS_RE_RX_EARLY_US GREATER 400)
    message(FATAL_ERROR "RX acquisition margin must be 0..400 us")
endif()
if(NOT C3_CIS_RE_RX_EARLY_US STREQUAL "400" AND C3_CIS_RE_RX_GROUP_PAIR AND NOT C3_CIS_RE_RX_ADJACENT_PAIR)
    message(FATAL_ERROR "Reduced acquisition margin is single-copy only")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RX_EARLY_US=${C3_CIS_RE_RX_EARLY_US})

option(C3_CIS_RE_RX_COMPLETION_TRACE "Bounded ISR completion records drained in task" OFF)
if(C3_CIS_RE_RX_COMPLETION_TRACE)
    if(NOT C3_CIS_RE_RX_JOB_CALLBACK OR NOT C3_CIS_RE_RX_DEADLINE_PROBE OR
       (C3_CIS_RE_RX_GROUP_PAIR AND NOT C3_CIS_RE_RX_GROUP_TRIPLE))
        message(FATAL_ERROR "Completion trace requires single-copy or three-copy job/deadline probe")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rx_completion_trace.c")
    target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_COMPLETION_TRACE=1)
endif()

option(C3_CIS_RE_RX_PENDING_END_PROBE "Adjacent750us deadline causal experiment" OFF)
if(C3_CIS_RE_RX_PENDING_END_PROBE)
    if(NOT C3_CIS_RE_RX_ADJACENT_PAIR OR NOT C3_CIS_RE_RX_SUBMIT_TRACE OR
       NOT C3_CIS_RE_RX_SKIP_TRACE OR NOT C3_CIS_RE_RX_SKIP_RETIRE OR
       NOT C3_CIS_RE_RX_DEADLINE_US STREQUAL rx_triple_deadline OR
       NOT C3_CIS_RE_RX_PAIR_WINDOW_US STREQUAL rx_triple_window)
        message(FATAL_ERROR "Pending-end experiment timing must match default or explicit tail probe")
    endif()
endif()
option(C3_CIS_RE_RX_EARLY_ADJACENT_PROBE "Explicit dual-BIS 50us early acquisition experiment" OFF)
if(C3_CIS_RE_RX_EARLY_ADJACENT_PROBE AND
   (NOT C3_CIS_RE_DUAL_BIS_RECOVERY OR NOT C3_CIS_RE_RX_ADJACENT_PAIR OR
    NOT C3_CIS_RE_RX_EARLY_US STREQUAL "50"))
    message(FATAL_ERROR "Early adjacent probe requires dual recovery, adjacent jobs and exactly 50us")
endif()
if(C3_CIS_RE_RX_ADJACENT_PAIR)
    if(NOT C3_CIS_RE_RX_GROUP_PAIR OR NOT C3_CIS_RE_RX_SHORT_DEADLINE_PROBE OR
       (NOT C3_CIS_RE_RX_EARLY_US STREQUAL "0" AND NOT C3_CIS_RE_RX_EARLY_ADJACENT_PROBE) OR
       (NOT C3_CIS_RE_RX_DEADLINE_US STREQUAL "400" AND NOT C3_CIS_RE_RX_PENDING_END_PROBE) OR
       NOT C3_CIS_RE_RX_PAIR_WINDOW_US MATCHES "^(600|700|750|780|800|930)$" OR NOT C3_CIS_RE_RX_WINDOW_INPUT STREQUAL "500")
        message(FATAL_ERROR "Adjacent pair requires group, deadline400 or explicit pending-end probe, margin0 or explicit early probe, occupancy600/700/750/780/800 and input500")
    endif()
elseif(C3_CIS_RE_RX_PAIR_WINDOW_US MATCHES "^(600|700|750|780|800|930)$")
    message(FATAL_ERROR "600/700/750/780/800us occupancy is adjacent-pair experiment only")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_ADJACENT_PAIR=$<BOOL:${C3_CIS_RE_RX_ADJACENT_PAIR}>)

option(C3_CIS_RE_RX_SKIP_TRACE "Read-only native skip queue observation" OFF)
if(C3_CIS_RE_RX_SKIP_TRACE)
    if(NOT C3_CIS_RE_RX_ADJACENT_PAIR OR NOT C3_CIS_RE_RX_JOB_CALLBACK OR CONFIG_C3_CIS_RE_ACL_TRACE)
        message(FATAL_ERROR "Skip trace requires adjacent/job probe and ACL trace OFF")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_SKIP_TRACE=1)
    if(NOT C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_sch_prog_skip_isr")
    endif()
endif()

option(C3_CIS_RE_RX_SUBMIT_TRACE "Bounded read-only middle submission trace" OFF)
if(C3_CIS_RE_RX_SUBMIT_TRACE)
    if(NOT C3_CIS_RE_RX_SKIP_TRACE)
        message(FATAL_ERROR "Submission trace requires adjacent skip observation")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_SUBMIT_TRACE=1)
    if(NOT C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES)
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_sch_prog_et_state_reset")
    endif()
endif()

option(C3_CIS_RE_RX_SKIP_RETIRE "Qualify observed two-job skipped-tail retirement" OFF)
if(C3_CIS_RE_RX_SKIP_RETIRE)
    if(NOT C3_CIS_RE_RX_SKIP_TRACE)
        message(FATAL_ERROR "Skip retirement requires qualified skip trace")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_SKIP_RETIRE=1)
endif()


option(C3_CIS_RE_SDU_LIFECYCLE_PROBE "Task-only SDU stop/restart check" OFF)
if(C3_CIS_RE_SDU_LIFECYCLE_PROBE)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_sdu_lifecycle_probe.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_SDU_LIFECYCLE_PROBE=$<BOOL:${C3_CIS_RE_SDU_LIFECYCLE_PROBE}>)

set(C3_CIS_RE_RX_PHASE_TRIM_US "0" CACHE STRING "Bounded clock baseline timing experiment")
if(NOT C3_CIS_RE_RX_PHASE_TRIM_US MATCHES "^(0|12)$")
    message(FATAL_ERROR "Qualified timing experiment permits only0/12us trim")
endif()
if(NOT C3_CIS_RE_RX_PHASE_TRIM_US STREQUAL "0" AND
   (NOT C3_CIS_RE_RX_GROUP_TRIPLE OR NOT C3_CIS_RE_BIS_CLOCK_TRACK OR
    C3_CIS_RE_NRF_NATIVE_SOURCE))
    message(FATAL_ERROR "Phase trim requires clock-tracked triple real-source fixture")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_PHASE_TRIM_US=${C3_CIS_RE_RX_PHASE_TRIM_US})

set(C3_CIS_RE_RX_SESSIONS "1" CACHE STRING "Receive sessions;0 enables continuous recovery")
if(NOT C3_CIS_RE_RX_SESSIONS MATCHES "^[012]$")
    message(FATAL_ERROR "RX sessions must be0,1 or2")
endif()
if(NOT C3_CIS_RE_RX_SESSIONS STREQUAL "1" AND
   (NOT CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST OR NOT CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST OR
    C3_CIS_RE_NRF_NATIVE_SOURCE))
    message(FATAL_ERROR "Two-session probe requires live BIS acquisition")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_SESSIONS=${C3_CIS_RE_RX_SESSIONS})

set(C3_CIS_RE_RX_SILENCE_MS "0" CACHE STRING "Task-only audio silence recovery policy;0 disables")
if(NOT C3_CIS_RE_RX_SILENCE_MS MATCHES "^[0-9]+$" OR
   (NOT C3_CIS_RE_RX_SILENCE_MS STREQUAL "0" AND
    (C3_CIS_RE_RX_SILENCE_MS LESS 500 OR C3_CIS_RE_RX_SILENCE_MS GREATER 10000)))
    message(FATAL_ERROR "RX silence timeout must be0 or500..10000ms")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RX_SILENCE_MS=${C3_CIS_RE_RX_SILENCE_MS})

if(C3_CIS_RE_RX_SESSIONS STREQUAL "0" AND C3_CIS_RE_RX_SILENCE_MS STREQUAL "0")
    message(FATAL_ERROR "Continuous recovery requires an audio silence timeout")
endif()

set(C3_CIS_RE_APP_STOP_FRAMES "0" CACHE STRING "Session1 application stop probe after valid frames;0 disables")
if(NOT C3_CIS_RE_APP_STOP_FRAMES MATCHES "^[0-9]+$")
    message(FATAL_ERROR "Invalid application stop frame count")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_APP_STOP_FRAMES=${C3_CIS_RE_APP_STOP_FRAMES})

option(C3_CIS_RE_APP_CANCEL_ACQUISITION "Session1 application PA cancellation probe" OFF)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_APP_CANCEL_ACQUISITION=$<BOOL:${C3_CIS_RE_APP_CANCEL_ACQUISITION}>)

option(C3_CIS_RE_APP_CANCEL_PENDING "Session1 cancellation after CreateSync before established" OFF)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_APP_CANCEL_PENDING=$<BOOL:${C3_CIS_RE_APP_CANCEL_PENDING}>)

if(C3_CIS_RE_NATIVE_BACKEND)
    if(NOT CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST OR (NOT CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST AND NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY) OR NOT C3_CIS_RE_BIG_CONTROL_RX_PROBE)
        message(FATAL_ERROR "Native backend requires live encoded-SDU or LC3/control receiver")
    endif()
    if(CONFIG_BT_ISO)
        message(FATAL_ERROR "Native probe uses isolated backend; stock ISO symbols must be disabled")
    endif()
    set(c3_iso_root "${IDF_PATH}/components/bt/esp_ble_iso")
    target_include_directories(${COMPONENT_LIB} PUBLIC
        "${c3_iso_root}/api/include" "${c3_iso_root}/host/common/include"
        "${c3_iso_root}/include/subsys/bluetooth" "${c3_iso_root}/include/subsys/bluetooth/host"
        "${c3_iso_root}/include" "${c3_iso_root}/host/adapter/nimble/include")
    target_compile_definitions(${COMPONENT_LIB} PUBLIC CONFIG_BT_ISO_MAX_CHAN=0)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_native_iso_common.c" "c3_native_big_callbacks.c" "c3_native_iso_unsupported.c" "c3_native_iso_contract.c" "c3_native_iso_relay.c" "c3_native_iso_cis.c" "c3_native_iso_cig.c" "c3_native_iso_broadcaster.c" "c3_native_concurrent_bis.c" "c3_native_gap.c" "c3_native_receiver.c" "c3_native_receiver_client.c" "c3_native_receiver_session.c" "c3_native_receiver_discovery.c" "c3_native_receiver_run.c" "c3_native_receiver_owner.c" "c3_native_receiver_stream.c" "c3_native_receiver_stream_config.c" "c3_native_scan.c")
    if(C3_CIS_RE_NATIVE_CONTRACT_PROBE)
        target_sources(${COMPONENT_LIB} PRIVATE "tests/c3_native_iso_probe.c")
    endif()
endif()
if(C3_CIS_RE_CONTROLLER_POLL_PROBE)
    if(NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE)
        message(FATAL_ERROR "Controller poll observer requires the periodic trace snapshot reader/drain")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_controller_poll_probe.c")
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_rwip_schedule" "-Wl,--undefined=__wrap_r_rwip_schedule")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_CONTROLLER_POLL_PROBE=$<BOOL:${C3_CIS_RE_CONTROLLER_POLL_PROBE}>)
option(C3_CIS_RE_HANDOFF_NO_RESET "Refuse non-idle handoff without stock controller reset; not ACL coexistence" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_HANDOFF_NO_RESET=$<BOOL:${C3_CIS_RE_HANDOFF_NO_RESET}>)
option(C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG "Experimental stopped scan-config handoff without reset; ACL must remain idle" OFF)
if(C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG AND (NOT C3_CIS_RE_HANDOFF_NO_RESET OR NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE))
    message(FATAL_ERROR "Retained scan-config experiment requires no-reset policy and trace reader")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG=$<BOOL:${C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG}>)
option(C3_CIS_RE_BAP_RX_CONTRACT "Experimental source-level BAP mask/path helpers; not a BAP sink" OFF)
if(C3_CIS_RE_BAP_RX_CONTRACT)
    if(NOT C3_CIS_RE_NATIVE_BACKEND)
        message(FATAL_ERROR "BAP receiver helpers require native receiver headers/backend")
    endif()
    target_include_directories(${COMPONENT_LIB} PUBLIC
        "${IDF_PATH}/components/bt/esp_ble_audio/api/include"
        "${IDF_PATH}/components/bt/esp_ble_audio/include"
        "${IDF_PATH}/components/bt/esp_ble_audio/host/common/include")
    # Public BAP prototypes use this bound even with stock Audio disabled.
    # Match the pinned SDK Kconfig default; this does not enable a BASS service.
    if(NOT DEFINED CONFIG_BT_BAP_BASS_MAX_SUBGROUPS)
        target_compile_definitions(${COMPONENT_LIB} PUBLIC CONFIG_BT_BAP_BASS_MAX_SUBGROUPS=1)
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bap_stream_api.c" "c3_bap_base_api.c" "c3_bap_rx_contract.c" "c3_bap_sink_state.c" "c3_bap_stream_binding.c" "c3_bap_receiver.c"
        "c3_bap_scan_delegator_api.c" "c3_vcp_vol_rend_api.c" "c3_pacs_tmap_api.c")
    if(NOT C3_CIS_RE_LE_AUDIO_GATT)
        target_sources(${COMPONENT_LIB} PRIVATE "c3_le_audio_gatt_core.c")
    endif()
endif()
option(C3_CIS_RE_LE_AUDIO_GATT "Include reusable NimBLE LE Audio GATT peripheral (CAS/TMAS/PACS/BASS/VCS/DIS)" OFF)
if(C3_CIS_RE_LE_AUDIO_GATT)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_le_audio_gatt_core.c" "c3_le_audio_ascs.c" "c3_le_audio_gatt.c" "c3_le_audio_peripheral.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_NATIVE_BACKEND=$<BOOL:${C3_CIS_RE_NATIVE_BACKEND}>)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_NATIVE_CONTRACT_PROBE=$<BOOL:${C3_CIS_RE_NATIVE_CONTRACT_PROBE}>)

option(C3_CIS_RE_NATIVE_PATH_TOGGLE_TEST "Toggle native path once during live reception" OFF)
if(C3_CIS_RE_NATIVE_PATH_TOGGLE_TEST AND NOT C3_CIS_RE_NATIVE_CONTRACT_PROBE)
    message(FATAL_ERROR "Native path toggle requires native probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_NATIVE_PATH_TOGGLE_TEST=$<BOOL:${C3_CIS_RE_NATIVE_PATH_TOGGLE_TEST}>)

option(C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL "Use owner-task BIG sync in live probe for comparison" OFF)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL=$<BOOL:${C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL}>)

option(C3_CIS_RE_APP_RESTART_PROBE "Foreign application stop/idle/restart proof" OFF)
if(C3_CIS_RE_APP_RESTART_PROBE)
    if(NOT C3_CIS_RE_RX_SESSIONS STREQUAL "0" OR NOT C3_CIS_RE_NATIVE_CONTRACT_PROBE)
        message(FATAL_ERROR "Application restart probe requires continuous native receiver")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "tests/c3_bis_application_restart_probe.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_APP_RESTART_PROBE=$<BOOL:${C3_CIS_RE_APP_RESTART_PROBE}>)

option(C3_CIS_RE_I2S_PLAYBACK "Board WS1/BCLK2/DATA3/Gain4 listening image" OFF)
set(C3_CIS_RE_PCM_PREBUFFER_FRAMES "2" CACHE STRING "PCM startup prebuffer: one to four 10ms frames")
set(C3_CIS_RE_I2S_DMA_BUFFERS "4" CACHE STRING "I2S DMA descriptor count: two to four")
if(NOT C3_CIS_RE_PCM_PREBUFFER_FRAMES MATCHES "^[1234]$" OR
   NOT C3_CIS_RE_I2S_DMA_BUFFERS MATCHES "^[234]$" OR
   (C3_CIS_RE_LEAN_BUILD AND C3_CIS_RE_PCM_PREBUFFER_FRAMES STREQUAL "4"))
    message(FATAL_ERROR "Invalid PCM prebuffer or I2S DMA buffer count")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_PCM_PREBUFFER_FRAMES=${C3_CIS_RE_PCM_PREBUFFER_FRAMES}
    C3_CIS_RE_I2S_DMA_BUFFERS=${C3_CIS_RE_I2S_DMA_BUFFERS})
if(C3_CIS_RE_I2S_PLAYBACK)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_pcm_output.c" "c3_bis_pcm_tracking.c" "c3_bis_playout_model.c" "c3_bis_i2s_rate_plan.c")
    idf_component_get_property(c3_i2s_lib esp_driver_i2s COMPONENT_LIB)
    idf_component_get_property(c3_gpio_lib esp_driver_gpio COMPONENT_LIB)
    target_link_libraries(${COMPONENT_LIB} PUBLIC ${c3_i2s_lib} ${c3_gpio_lib})
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_I2S_PLAYBACK=$<BOOL:${C3_CIS_RE_I2S_PLAYBACK}>)

set(C3_CIS_RE_SDU_DELAY_US "8000" CACHE STRING "Task SDU recovery deadline in microseconds")
if(NOT C3_CIS_RE_SDU_DELAY_US MATCHES "^[0-9]+$" OR
   C3_CIS_RE_SDU_DELAY_US LESS 8000 OR C3_CIS_RE_SDU_DELAY_US GREATER 20000)
    message(FATAL_ERROR "SDU recovery deadline must be8000..20000us")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_SDU_DELAY_US=${C3_CIS_RE_SDU_DELAY_US})

option(C3_CIS_RE_NATIVE_PAYLOAD_ONLY "Deliver native BIS SDUs without opening/decoding LC3" OFF)
if(C3_CIS_RE_NATIVE_PAYLOAD_ONLY AND (NOT C3_CIS_RE_NATIVE_BACKEND OR C3_CIS_RE_I2S_PLAYBACK))
    message(FATAL_ERROR "Payload-only mode requires native backend and I2S disabled")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_NATIVE_PAYLOAD_ONLY=$<BOOL:${C3_CIS_RE_NATIVE_PAYLOAD_ONLY}>)

option(C3_CIS_RE_RX_SCAN_ADMISSION "One-use stopped-scan HCI RX admission experiment" OFF)
if(C3_CIS_RE_RX_SCAN_ADMISSION)
    if(NOT C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG OR NOT C3_CIS_RE_RX_STATIC_OWNER)
        message(FATAL_ERROR "Scoped RX admission requires retained scan handoff and static owner")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rx_admission.c")
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_llm_no_activity" "-Wl,--undefined=__wrap_r_llm_no_activity")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_SCAN_ADMISSION=$<BOOL:${C3_CIS_RE_RX_SCAN_ADMISSION}>)

option(C3_CIS_RE_ACTIVITY_ALLOC_GUARD "Deny native new activity allocation during owned BIS; not ACL coexistence" OFF)
if(C3_CIS_RE_ACTIVITY_ALLOC_GUARD)
    if(NOT C3_CIS_RE_RX_SCAN_ADMISSION OR NOT C3_CIS_RE_DUAL_BIS_RECOVERY)
        message(FATAL_ERROR "Allocation guard experiment requires scoped no-reset admission and dual recovery")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_activity_guard.c")
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_llm_activity_free_get" "-Wl,--undefined=__wrap_r_llm_activity_free_get")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACTIVITY_ALLOC_GUARD=$<BOOL:${C3_CIS_RE_ACTIVITY_ALLOC_GUARD}>)

option(C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE "Allocator-only three-second experiment alongside an observed ACL; no BIS admission" OFF)
if(C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE)
    if(NOT C3_CIS_RE_ACL_IDENTITY_PROBE OR NOT C3_CIS_RE_ACTIVITY_ALLOC_GUARD)
        message(FATAL_ERROR "ACL allocation probe requires identity capture and native allocation guard")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE=$<BOOL:${C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE}>)
option(C3_CIS_RE_ACL_ADMISSION_SHADOW "Reject-only live ACL HCI admission experiment" OFF)
if(C3_CIS_RE_ACL_ADMISSION_SHADOW)
    if(NOT C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE OR NOT C3_CIS_RE_RX_SCAN_ADMISSION OR
       NOT C3_CIS_RE_DUAL_RECORD_BASE STREQUAL "3")
        message(FATAL_ERROR "ACL shadow requires allocator probe, scoped admission and qualified map3")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_ADMISSION_SHADOW=$<BOOL:${C3_CIS_RE_ACL_ADMISSION_SHADOW}>)
option(C3_CIS_RE_RX_OWNED_RETIREMENT "Experimental stop retirement scoped to released BIS group" OFF)
if(C3_CIS_RE_RX_OWNED_RETIREMENT)
    if(NOT C3_CIS_RE_RX_OWNED_END OR NOT C3_CIS_RE_RX_GROUP_PAIR OR
       NOT C3_CIS_RE_RX_REPLACE_RETIRED_STOP)
        message(FATAL_ERROR "Owned retirement requires owned end, grouped jobs and retired-only stop")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_OWNED_RETIREMENT=$<BOOL:${C3_CIS_RE_RX_OWNED_RETIREMENT}>)
option(C3_CIS_RE_RX_PINNED_HELPERS "Require the audited runtime RF/RMA/RTP helper targets" OFF)
if(C3_CIS_RE_RX_PINNED_HELPERS)
    if(NOT C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE OR NOT C3_CIS_RE_RX_REPLACE_START)
        message(FATAL_ERROR "Pinned helper checks require normal reconstructed constructor/start")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_PINNED_HELPERS=$<BOOL:${C3_CIS_RE_RX_PINNED_HELPERS}>)
option(C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE "Unstarted free-template/map2 constructor lease diagnostic; no RF" OFF)
if(C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE AND (NOT C3_CIS_RE_ACL_RADIO_SCOPE OR
   NOT C3_CIS_RE_ACL_IDENTITY_PROBE OR NOT C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE OR
   NOT C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE OR NOT C3_CIS_RE_DUAL_RECORD_BASE STREQUAL "2" OR
   C3_CIS_RE_ACL_ADMISSION_SHADOW OR C3_CIS_RE_ACL_RADIO_SCOPE_PROBE))
    message(FATAL_ERROR "Constructor scope requires identity/freeze/template staging, scope/map2, no shadow/radio probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE=$<BOOL:${C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE}>)
option(C3_CIS_RE_ACL_RADIO_SCOPE "Identity-bound ACL radio lease and admission policy" OFF)
if(C3_CIS_RE_ACL_RADIO_SCOPE)
    if(NOT C3_CIS_RE_RX_PINNED_HELPERS OR NOT C3_CIS_RE_RX_OWNED_RETIREMENT OR
       NOT C3_CIS_RE_RX_SCAN_ADMISSION OR NOT C3_CIS_RE_ACTIVITY_ALLOC_GUARD OR
       (NOT C3_CIS_RE_DUAL_RECORD_BASE STREQUAL "3" AND NOT C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE) OR NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE)
        message(FATAL_ERROR "ACL radio scope requires pinned helpers, owned retirement/admission, allocator guard and map3")
    endif()
    if(NOT C3_CIS_RE_ACL_IDENTITY_PROBE)
        target_sources(${COMPONENT_LIB} PRIVATE "c3_coex_probe.c" "c3_coex_identity.c")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_RADIO_SCOPE=$<BOOL:${C3_CIS_RE_ACL_RADIO_SCOPE}>)
option(C3_CIS_RE_ACL_RADIO_SCOPE_PROBE "Exercise an unstarted radio scope with reject-only HCI shadow" OFF)
if(C3_CIS_RE_ACL_RADIO_SCOPE_PROBE AND (NOT C3_CIS_RE_ACL_RADIO_SCOPE OR NOT C3_CIS_RE_ACL_ADMISSION_SHADOW))
    message(FATAL_ERROR "Radio scope probe requires radio scope and reject-only HCI shadow")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_RADIO_SCOPE_PROBE=$<BOOL:${C3_CIS_RE_ACL_RADIO_SCOPE_PROBE}>)

if(C3_CIS_RE_DUAL_RECORD_BASE GREATER_EQUAL 2)
    if(NOT C3_CIS_RE_DUAL_BIS_RECOVERY OR NOT C3_CIS_RE_ACTIVITY_ALLOC_GUARD OR
       NOT CONFIG_BT_CTRL_BLE_MAX_ACT_EFF GREATER_EQUAL 9 OR
       NOT C3_CIS_RE_RX_ACTIVITY_ID_VALUE STREQUAL C3_CIS_RE_DUAL_FIRST_ACTIVITY)
        message(FATAL_ERROR "Shifted records require dual recovery, allocation guard, nine activities and matching first ID")
    endif()
endif()

option(C3_CIS_RE_RX_RING_PROBE "Passive shared RX descriptor check/free observations" OFF)
if(C3_CIS_RE_RX_RING_PROBE)
    if(NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE OR NOT C3_CIS_RE_RX_JOB_CALLBACK)
        message(FATAL_ERROR "RX ring probe requires sync trace and wrapped RX retirement")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rx_ring_probe.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_RING_PROBE=$<BOOL:${C3_CIS_RE_RX_RING_PROBE}>)

option(C3_CIS_RE_RX_INSERT_PROBE "Read-only first eight arbiter insertion receipts" OFF)
if(C3_CIS_RE_RX_INSERT_PROBE AND (NOT CONFIG_C3_CIS_RE_RX_PARAM_PROBE OR NOT C3_CIS_RE_RX_REPLACE_CONSTRUCTOR))
    message(FATAL_ERROR "Insertion trace requires replacement constructor and RX parameter probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_INSERT_PROBE=$<BOOL:${C3_CIS_RE_RX_INSERT_PROBE}>)

option(C3_CIS_RE_RX_RING_RECHECK "Bounded native foreign-ID recheck using audited RX pool" OFF)
if(C3_CIS_RE_RX_RING_RECHECK AND NOT C3_CIS_RE_RX_RING_PROBE)
    message(FATAL_ERROR "Native RX recheck requires passive ring probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_RING_RECHECK=$<BOOL:${C3_CIS_RE_RX_RING_RECHECK}>)

option(C3_CIS_RE_SPLIT_RESERVATION_PROBE "No-radio seven-reservation preflight after bounded BIS" OFF)
if(C3_CIS_RE_SPLIT_RESERVATION_PROBE)
    if(NOT C3_CIS_RE_DUAL_BIS_RECOVERY OR NOT C3_CIS_RE_ACTIVITY_ALLOC_GUARD OR
       NOT C3_CIS_RE_RX_OWNED_RETIREMENT OR NOT C3_CIS_RE_RX_SESSIONS STREQUAL "1")
        message(FATAL_ERROR "Split preflight requires dual recovery, allocator guard, owned retirement and one bounded session")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_split_reservation_probe.c")
endif()
target_sources(${COMPONENT_LIB} PRIVATE "c3_split_reservation.c")
target_sources(${COMPONENT_LIB} PRIVATE "schedulers/common/c3_iso_scheduler.c")
if(NOT C3_CIS_RE_LEAN_BUILD)
    target_sources(${COMPONENT_LIB} PRIVATE "schedulers/global_mode_b/c3_iso_arbiter_shadow.c" "schedulers/global_mode_b/c3_sched_events.c" "schedulers/global_mode_b/c3_sched_bridge.c" "schedulers/global_mode_b/c3_sched_programmer.c" "schedulers/global_mode_b/c3_sched_native_event.c" "schedulers/global_mode_b/c3_sched_timer_owner.c" "schedulers/global_mode_b/c3_sched_routes.c" "schedulers/global_mode_b/c3_sched_writeback.c" "schedulers/global_mode_b/c3_sched_timer_readback.c" "schedulers/global_mode_b/c3_sched_timer_service.c" "schedulers/global_mode_b/c3_sched_timer_native.c" "schedulers/global_mode_b/c3_sched_alarm.c" "schedulers/global_mode_b/c3_sched_plan.c" "schedulers/global_mode_b/c3_sched_slice.c" "schedulers/global_mode_b/c3_sched_slice_entry.c" "schedulers/global_mode_b/c3_sched_slice_service.c" "schedulers/global_mode_b/c3_sched_slice_entry_native.c" "schedulers/global_mode_b/c3_sched_route_image.c" "schedulers/global_mode_b/c3_sched_callback_native.c" "schedulers/global_mode_b/c3_sched_callback_owner.c" "schedulers/global_mode_b/c3_sched_acl_source.c" "schedulers/global_mode_b/c3_sched_acl_capture.c" "schedulers/global_mode_b/c3_sched_engine.c" "schedulers/global_mode_b/c3_sched_remove_service.c" "schedulers/global_mode_b/c3_sched_remove_native.c" "schedulers/global_mode_b/c3_sched_program_observe.c" "schedulers/global_mode_b/c3_sched_arb_native.c" "schedulers/global_mode_b/c3_sched_insert_service.c" "schedulers/global_mode_b/c3_sched_insert_native.c" "schedulers/global_mode_b/c3_sched_alarm_service.c" "schedulers/global_mode_b/c3_sched_alarm_native.c" "schedulers/global_mode_b/c3_sched_plan_native.c" "schedulers/global_mode_b/c3_sched_retry.c" "schedulers/global_mode_b/c3_sched_dispatch.c" "schedulers/global_mode_b/c3_sched_entry.c" "schedulers/global_mode_b/c3_sched_entry_delivery.c" "schedulers/global_mode_b/c3_sched_kick.c" "schedulers/global_mode_b/c3_sched_frame.c" "schedulers/global_mode_b/c3_sched_frame_native.c" "schedulers/global_mode_b/c3_sched_program_capture.c" "schedulers/global_mode_b/c3_sched_program_finish.c" "schedulers/global_mode_b/c3_sched_finish_native.c" "schedulers/global_mode_b/c3_sched_publication.c" "schedulers/global_mode_b/c3_sched_publication_native.c" "schedulers/global_mode_b/c3_sched_callback_irq.c" "schedulers/global_mode_b/c3_sched_engine_native.c" "schedulers/global_mode_b/c3_sched_runtime.c" "schedulers/global_mode_b/c3_sched_runtime_native.c" "schedulers/global_mode_b/c3_sched_program_guard.c" "schedulers/global_mode_b/c3_sched_aux_publication.c" "schedulers/global_mode_b/c3_sched_aux_native.c" "schedulers/global_mode_b/c3_sched_entry_native.c" "schedulers/global_mode_b/c3_sched_rt_clock.c" "schedulers/global_mode_b/c3_sched_rt_timers.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SPLIT_RESERVATION_PROBE=$<BOOL:${C3_CIS_RE_SPLIT_RESERVATION_PROBE}>)

option(C3_CIS_RE_SPLIT_RESERVATIONS "Experimental per-opportunity native reservations after first BIG" OFF)
if(C3_CIS_RE_SPLIT_RESERVATIONS)
    if(NOT C3_CIS_RE_DUAL_BIS_RECOVERY OR NOT C3_CIS_RE_RX_OWNED_END OR
       NOT C3_CIS_RE_RX_OWNED_RETIREMENT OR NOT C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL OR
       C3_CIS_RE_SPLIT_RESERVATION_PROBE)
        message(FATAL_ERROR "Split RX needs dual recovery, owned end/retirement, preserved control, and separate no-radio probe disabled")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_split_radio.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SPLIT_RESERVATIONS=$<BOOL:${C3_CIS_RE_SPLIT_RESERVATIONS}>)
option(C3_CIS_RE_ISO_SCHED_PROBE "On-device custom scheduler self-test and read-only live plan replay" OFF)
if(C3_CIS_RE_ISO_SCHED_PROBE)
    if(NOT C3_CIS_RE_SPLIT_RESERVATIONS)
        message(FATAL_ERROR "Scheduler live replay requires split reservations")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "schedulers/common/c3_iso_scheduler_probe.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ISO_SCHED_PROBE=$<BOOL:${C3_CIS_RE_ISO_SCHED_PROBE}>)
option(C3_CIS_RE_SPLIT_INSERT_TRACE "Freeze first native split insertion refusal for task logging" OFF)
if(C3_CIS_RE_SPLIT_INSERT_TRACE AND NOT C3_CIS_RE_SPLIT_RESERVATIONS)
    message(FATAL_ERROR "Split insertion trace requires split reservations")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_SPLIT_INSERT_TRACE=$<BOOL:${C3_CIS_RE_SPLIT_INSERT_TRACE}>)

option(C3_CIS_RE_SPLIT_DEFERRED_PUBLISH "Publish split tails at their own start callbacks" OFF)
if(C3_CIS_RE_SPLIT_DEFERRED_PUBLISH AND NOT C3_CIS_RE_SPLIT_RESERVATIONS)
    message(FATAL_ERROR "Deferred publication requires split reservations")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SPLIT_DEFERRED_PUBLISH=$<BOOL:${C3_CIS_RE_SPLIT_DEFERRED_PUBLISH}>)

option(C3_CIS_RE_SPLIT_CANCEL_COPIES "Cancel pending unprogrammed copies after accepted SDU" OFF)
if(C3_CIS_RE_SPLIT_CANCEL_COPIES AND NOT C3_CIS_RE_SPLIT_DEFERRED_PUBLISH)
    message(FATAL_ERROR "Copy cancellation requires deferred split publication")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SPLIT_CANCEL_COPIES=$<BOOL:${C3_CIS_RE_SPLIT_CANCEL_COPIES}>)
option(C3_CIS_RE_ISO_SCHED_DISPATCH "Experimental custom ISO admission with native timer/programmer" OFF)
target_sources(${COMPONENT_LIB} PRIVATE "c3_native_reject.c")
option(C3_CIS_RE_NATIVE_REJECT_AUDIT "Qualify pinned-ROM fixed-time native late rejection" OFF)
set(C3_CIS_RE_NATIVE_REJECT_EVERY "0" CACHE STRING "Test-only native late refusal every64 attempts;0 disables")
if(C3_CIS_RE_NATIVE_REJECT_AUDIT AND NOT C3_CIS_RE_ISO_SCHED_DISPATCH)
    message(FATAL_ERROR "Native rejection audit requires custom dispatch")
endif()
if(NOT C3_CIS_RE_NATIVE_REJECT_EVERY MATCHES "^(0|64)$" OR
   (NOT C3_CIS_RE_NATIVE_REJECT_AUDIT AND NOT C3_CIS_RE_NATIVE_REJECT_EVERY STREQUAL "0"))
    message(FATAL_ERROR "Native rejection fixture requires audit and value0 or64")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_NATIVE_REJECT_AUDIT=$<BOOL:${C3_CIS_RE_NATIVE_REJECT_AUDIT}>
    C3_CIS_RE_NATIVE_REJECT_EVERY=${C3_CIS_RE_NATIVE_REJECT_EVERY})
option(C3_CIS_RE_SPLIT_ONE_HUS_START "Replace one split-BIS HUS start under the pinned profile" OFF)
if(C3_CIS_RE_SPLIT_ONE_HUS_START AND (NOT C3_CIS_RE_ISO_SCHED_DISPATCH OR C3_CIS_RE_ACL_RADIO_SCOPE))
    message(FATAL_ERROR "Single split HUS start requires custom ISO admission and idle ACL")
endif()
option(C3_CIS_RE_SPLIT_HUS_TAILS "Include deferred tails in bounded split HUS dispatch" OFF)
if(C3_CIS_RE_SPLIT_HUS_TAILS AND NOT C3_CIS_RE_SPLIT_ONE_HUS_START)
    message(FATAL_ERROR "Split HUS tails require bounded split HUS starts")
endif()
option(C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE "Read stock HUS rearm operands after custom BIS starts" OFF)
if(C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE AND NOT C3_CIS_RE_SPLIT_ONE_HUS_START)
    message(FATAL_ERROR "Split HUS timer observation requires bounded custom starts")
endif()
option(C3_CIS_RE_SPLIT_HUS_TIMER_REARM "Replace a bounded number of post-start BIS HUS rearm decisions" OFF)
if(C3_CIS_RE_SPLIT_HUS_TIMER_REARM AND NOT C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE)
    message(FATAL_ERROR "Split HUS rearm requires timer readback")
endif()
set(C3_CIS_RE_SPLIT_HUS_TIMER_REARM_LIMIT "64" CACHE STRING "Maximum confirmed custom timer rearms")
if(C3_CIS_RE_SPLIT_HUS_TIMER_REARM AND
   (NOT C3_CIS_RE_SPLIT_HUS_TIMER_REARM_LIMIT MATCHES "^[1-9][0-9]*$" OR
    C3_CIS_RE_SPLIT_HUS_TIMER_REARM_LIMIT GREATER 21000))
    message(FATAL_ERROR "Split HUS timer rearm limit must be in 1..21000")
endif()
option(C3_CIS_RE_SPLIT_HUS_REARM_CANCEL "Rearm custom HUS for the next head after verified copy cancellation" OFF)
if(C3_CIS_RE_SPLIT_HUS_REARM_CANCEL AND NOT C3_CIS_RE_SPLIT_HUS_TAILS)
    message(FATAL_ERROR "Split HUS cancellation rearm requires bounded tail dispatch")
endif()
set(C3_CIS_RE_SPLIT_HUS_START_LIMIT "1" CACHE STRING "Bounded number of single split HUS starts")
if(C3_CIS_RE_SPLIT_ONE_HUS_START AND
   (NOT C3_CIS_RE_SPLIT_HUS_START_LIMIT MATCHES "^[1-9][0-9]*$" OR C3_CIS_RE_SPLIT_HUS_START_LIMIT GREATER 21000))
    message(FATAL_ERROR "Split HUS start limit must be in 1..21000")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_SPLIT_ONE_HUS_START=$<BOOL:${C3_CIS_RE_SPLIT_ONE_HUS_START}>
    C3_CIS_RE_SPLIT_HUS_START_LIMIT=${C3_CIS_RE_SPLIT_HUS_START_LIMIT}
    C3_CIS_RE_SPLIT_HUS_TAILS=$<BOOL:${C3_CIS_RE_SPLIT_HUS_TAILS}>
    C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE=$<BOOL:${C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE}>
    C3_CIS_RE_SPLIT_HUS_TIMER_REARM=$<BOOL:${C3_CIS_RE_SPLIT_HUS_TIMER_REARM}>
    C3_CIS_RE_SPLIT_HUS_TIMER_REARM_LIMIT=${C3_CIS_RE_SPLIT_HUS_TIMER_REARM_LIMIT}
    C3_CIS_RE_SPLIT_HUS_REARM_CANCEL=$<BOOL:${C3_CIS_RE_SPLIT_HUS_REARM_CANCEL}>)
option(C3_CIS_RE_ISO_SUBMIT_TIMING "Timestamp confirmed split programmer submissions" OFF)
if(C3_CIS_RE_ISO_SUBMIT_TIMING AND NOT C3_CIS_RE_ISO_SCHED_DISPATCH)
    message(FATAL_ERROR "Split submission timing requires custom ISO dispatch")
endif()
option(C3_CIS_RE_ISO_PUBLICATION_GATE "Require split BIS publication identity before committing a job" OFF)
if(C3_CIS_RE_ISO_PUBLICATION_GATE AND NOT C3_CIS_RE_ISO_SUBMIT_TIMING)
    message(FATAL_ERROR "ISO publication gate requires split submission readback")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ISO_PUBLICATION_GATE=$<BOOL:${C3_CIS_RE_ISO_PUBLICATION_GATE}>)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ISO_SUBMIT_TIMING=$<BOOL:${C3_CIS_RE_ISO_SUBMIT_TIMING}>)
option(C3_CIS_RE_ISO_SCHED_METRICS "Read-only cycle/ISR-stack extrema for custom ISO dispatch" OFF)
if(C3_CIS_RE_ISO_SCHED_METRICS)
    if(NOT C3_CIS_RE_ISO_SCHED_DISPATCH)
        message(FATAL_ERROR "Scheduler metrics require custom ISO dispatch")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "schedulers/common/c3_iso_sched_metrics.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ISO_SCHED_METRICS=$<BOOL:${C3_CIS_RE_ISO_SCHED_METRICS}>)
option(C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE "Test-only protected middle copies of both BIS" OFF)
if(C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE AND NOT C3_CIS_RE_ISO_SCHED_DISPATCH)
    message(FATAL_ERROR "Protected-middle fixture requires custom dispatch")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE=$<BOOL:${C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE}>)
set(C3_CIS_RE_ISO_SCHED_SKIP_PREFIX "0" CACHE STRING "Experimental omitted initial opportunities (0..2)")
set(C3_CIS_RE_ISO_SCHED_EMPTY_EVERY "0" CACHE STRING "Test-only local empty admission every64 attempts;0 disables")
if(NOT C3_CIS_RE_ISO_SCHED_EMPTY_EVERY MATCHES "^(0|64)$" OR
   (NOT C3_CIS_RE_ISO_SCHED_DISPATCH AND NOT C3_CIS_RE_ISO_SCHED_EMPTY_EVERY STREQUAL "0"))
    message(FATAL_ERROR "Empty-admission fixture requires custom dispatch and value0 or64")
endif()
if(NOT C3_CIS_RE_ISO_SCHED_EMPTY_EVERY STREQUAL "0" AND
   NOT C3_CIS_RE_NATIVE_REJECT_EVERY STREQUAL "0")
    message(FATAL_ERROR "Run local and native rejection fixtures separately")
endif()
if(C3_CIS_RE_ISO_SCHED_DISPATCH)
    if(NOT C3_CIS_RE_SPLIT_RESERVATIONS OR NOT C3_CIS_RE_SPLIT_DEFERRED_PUBLISH OR NOT C3_CIS_RE_SPLIT_CANCEL_COPIES)
        message(FATAL_ERROR "Custom ISO dispatch needs split reservations, deferred publication and verified cancellation")
    endif()
    if(NOT C3_CIS_RE_ISO_SCHED_SKIP_PREFIX MATCHES "^[012]$")
        message(FATAL_ERROR "Custom ISO prefix test is restricted to 0..2")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ISO_SCHED_DISPATCH=$<BOOL:${C3_CIS_RE_ISO_SCHED_DISPATCH}>
    C3_CIS_RE_ISO_SCHED_EMPTY_EVERY=${C3_CIS_RE_ISO_SCHED_EMPTY_EVERY}
    C3_CIS_RE_ISO_SCHED_SKIP_PREFIX=${C3_CIS_RE_ISO_SCHED_SKIP_PREFIX})

target_sources(${COMPONENT_LIB} PRIVATE "c3_coex_calendar.c")

target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_timing.c")

target_sources(${COMPONENT_LIB} PRIVATE "c3_start_values.c")

option(C3_CIS_RE_ACL_BACKING_OBSERVER "Read-only map2 backing observations under the allocator-only ACL freeze" OFF)
if(C3_CIS_RE_ACL_BACKING_OBSERVER AND (NOT C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE OR
   C3_CIS_RE_ACL_RADIO_SCOPE_PROBE OR C3_CIS_RE_ACL_ADMISSION_SHADOW))
    message(FATAL_ERROR "Backing observer requires plain ACL allocation probe, no shadow/radio-scope probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_BACKING_OBSERVER=$<BOOL:${C3_CIS_RE_ACL_BACKING_OBSERVER}>)
target_sources(${COMPONENT_LIB} PRIVATE "c3_backing_observation.c")

option(C3_CIS_RE_RX_SPARSE_BACKING_PLAN "Experimental full sparse BIS backing validation before stores" OFF)
if(C3_CIS_RE_RX_SPARSE_BACKING_PLAN AND NOT C3_CIS_RE_DUAL_BIS_RECOVERY)
    message(FATAL_ERROR "Sparse backing experiment requires dual BIS recovery")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_RX_SPARSE_BACKING_PLAN=$<BOOL:${C3_CIS_RE_RX_SPARSE_BACKING_PLAN}>)
target_sources(${COMPONENT_LIB} PRIVATE "c3_rx_backing_plan.c")

option(C3_CIS_RE_ACL_BACKING_STAGE_PROBE "Reversible free-record staging during allocator-only ACL probe; no RF" OFF)
if(C3_CIS_RE_ACL_BACKING_STAGE_PROBE AND (NOT C3_CIS_RE_ACL_BACKING_OBSERVER OR
   NOT C3_CIS_RE_RX_PINNED_HELPERS))
    message(FATAL_ERROR "Backing staging requires backing observer and pinned helpers")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_BACKING_STAGE_PROBE=$<BOOL:${C3_CIS_RE_ACL_BACKING_STAGE_PROBE}>)

option(C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE "Also stage/restore free template0 during no-radio ACL backing test" OFF)
if(C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE AND NOT C3_CIS_RE_ACL_BACKING_STAGE_PROBE)
    message(FATAL_ERROR "Template staging requires backing staging")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE=$<BOOL:${C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE}>)

option(C3_CIS_RE_ACL_BIS_SINGLE_PROBE "One bounded BIS RX publication with live ACL; experimental" OFF)
if(C3_CIS_RE_ACL_BIS_SINGLE_PROBE)
    if(NOT C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE OR NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST)
        message(FATAL_ERROR "Single BIS/ACL requires constructor diagnostic and periodic acquisition")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_bis_single.c")
    if(NOT CONFIG_C3_CIS_RE_ACL_TRACE)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_lld_con_evt_start_cbk_eco"
            "-Wl,--wrap=r_lld_con_frm_cbk")
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_BIS_SINGLE_PROBE=$<BOOL:${C3_CIS_RE_ACL_BIS_SINGLE_PROBE}>)

option(C3_CIS_RE_ACL_BIS_AUDIO_PROBE "Bounded mono audio test with live ACL" OFF)
if(C3_CIS_RE_ACL_BIS_AUDIO_PROBE AND (NOT C3_CIS_RE_ACL_BIS_SINGLE_PROBE OR NOT C3_CIS_RE_I2S_PLAYBACK OR C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
    message(FATAL_ERROR "ACL audio probe requires single-event probe and LC3/I2S")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_BIS_AUDIO_PROBE=$<BOOL:${C3_CIS_RE_ACL_BIS_AUDIO_PROBE}>)

set(C3_CIS_RE_ACL_BIS_AUDIO_SECONDS "20" CACHE STRING "Bounded ACL mono audio diagnostic duration")
if(NOT C3_CIS_RE_ACL_BIS_AUDIO_SECONDS MATCHES "^[0-9]+$" OR C3_CIS_RE_ACL_BIS_AUDIO_SECONDS LESS 1 OR C3_CIS_RE_ACL_BIS_AUDIO_SECONDS GREATER 120)
    message(FATAL_ERROR "ACL audio duration must be1..120seconds")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_BIS_AUDIO_SECONDS=${C3_CIS_RE_ACL_BIS_AUDIO_SECONDS})
set(C3_CIS_RE_ACL_BIS_INTERVAL_UNITS "24" CACHE STRING "ACL audio diagnostic requested interval:24=30ms,48=60ms")
if(NOT C3_CIS_RE_ACL_BIS_INTERVAL_UNITS STREQUAL "24" AND NOT C3_CIS_RE_ACL_BIS_INTERVAL_UNITS STREQUAL "48")
    message(FATAL_ERROR "ACL audio diagnostic interval must be24or48 units")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_BIS_INTERVAL_UNITS=${C3_CIS_RE_ACL_BIS_INTERVAL_UNITS})

# A250us guard diagnostic caused rwble.c:513/FSMERR2. Keep the qualified
# geometry fixed; reject stale experiment scripts rather than ignore the flag.
if(DEFINED C3_CIS_RE_ACL_BIS_GUARD_HUS AND NOT C3_CIS_RE_ACL_BIS_GUARD_HUS STREQUAL "2500")
    message(FATAL_ERROR "Reduced ACL/BIS guard failed on hardware; only2500HUS is supported")
endif()

# Intermediate trailing-only experiment did not exercise its new region.
# Reject stale scripts instead of silently ignoring an unqualified timing flag.
if(DEFINED C3_CIS_RE_ACL_BIS_NEXT_GUARD_HUS AND NOT C3_CIS_RE_ACL_BIS_NEXT_GUARD_HUS STREQUAL "2500")
    message(FATAL_ERROR "Intermediate next-ACL guard is unqualified and removed; only2500HUS is supported")
endif()

option(C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE "One task-only planning pause to qualify later-copy selection" OFF)
if(C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE AND (NOT C3_CIS_RE_ACL_BIS_SINGLE_PROBE OR NOT C3_CIS_RE_ACL_BIS_AUDIO_PROBE))
    message(FATAL_ERROR "Late planning probe requires the bounded BIS/ACL audio diagnostic")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE=$<BOOL:${C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE}>)

target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_protection.c")

option(C3_CIS_RE_ACL_EPOCH_OBSERVE "Observe ACL lifecycle invalidation (not admission)" OFF)
if(C3_CIS_RE_ACL_EPOCH_OBSERVE)
    if(CONFIG_C3_CIS_RE_ACL_TRACE AND NOT CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE)
        message(FATAL_ERROR "ACL trace epoch observation requires arbiter-remove tracing")
    endif()
    if(NOT CONFIG_C3_CIS_RE_ACL_TRACE AND C3_CIS_RE_ACL_BIS_SINGLE_PROBE)
        message(FATAL_ERROR "Epoch-only ACL callbacks do not combine with single-ACL callback probe")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_epoch_hooks.c" "c3_acl_lifecycle_epoch_hooks.c")
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=r_lld_con_start_eco" "-Wl,--wrap=r_lld_con_cleanup"
        "-Wl,--undefined=__wrap_r_lld_con_start_eco" "-Wl,--undefined=__wrap_r_lld_con_cleanup"
        "-Wl,--wrap=r_lld_con_evt_start_cbk_eco" "-Wl,--wrap=r_lld_con_frm_cbk"
        "-Wl,--undefined=__wrap_r_lld_con_evt_start_cbk_eco"
        "-Wl,--undefined=__wrap_r_lld_con_frm_cbk")
    if(NOT C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=r_sch_arb_insert" "-Wl,--wrap=r_sch_arb_remove"
            "-Wl,--undefined=__wrap_r_sch_arb_insert"
            "-Wl,--undefined=__wrap_r_sch_arb_remove")
    endif()
endif()
target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_epoch.c")
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_EPOCH_OBSERVE=$<BOOL:${C3_CIS_RE_ACL_EPOCH_OBSERVE}>)

option(C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT "Read-only controller-task ACL preflight mailbox" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT)
    if(NOT C3_CIS_RE_ACL_EPOCH_OBSERVE OR NOT C3_CIS_RE_ACL_IDENTITY_PROBE OR NOT C3_CIS_RE_CONTROLLER_POLL_PROBE)
        message(FATAL_ERROR "Controller preflight requires epoch, identity and controller poll observers")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_controller_preflight.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT}>)

option(C3_CIS_RE_ACL_PREFLIGHT_WAKE "Diagnostic read-only HCI RSSI kick after mailbox offer" OFF)
if(C3_CIS_RE_ACL_PREFLIGHT_WAKE AND NOT C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT)
    message(FATAL_ERROR "Preflight HCI kick requires controller preflight")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_PREFLIGHT_WAKE=$<BOOL:${C3_CIS_RE_ACL_PREFLIGHT_WAKE}>)

option(C3_CIS_RE_ACL_CONTROLLER_NOOP "Three distinct no-radio native events after controller preflight" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_NOOP)
    if(NOT C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT OR NOT C3_CIS_RE_ACL_PREFLIGHT_WAKE OR (NOT CONFIG_C3_CIS_RE_RX_PARAM_PROBE AND NOT C3_CIS_RE_LEAN_BUILD))
        message(FATAL_ERROR "Controller no-op requires prompted preflight and qualified clock helper")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_controller_noop.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_NOOP=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_NOOP}>)

option(C3_CIS_RE_ARBITER_RECEIPT_REPLAY "Task-only shadow replay of completed own no-radio receipts" OFF)
if(C3_CIS_RE_ARBITER_RECEIPT_REPLAY AND NOT C3_CIS_RE_ACL_CONTROLLER_NOOP)
    message(FATAL_ERROR "Arbiter receipt replay requires existing controller no-op probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ARBITER_RECEIPT_REPLAY=$<BOOL:${C3_CIS_RE_ARBITER_RECEIPT_REPLAY}>)

option(C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH "One selected no-radio batch before ACL" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH AND NOT C3_CIS_RE_ACL_CONTROLLER_NOOP)
    message(FATAL_ERROR "No-radio batch requires controller no-op mode")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH}>)

option(C3_CIS_RE_ACL_CONTROLLER_LEASE "Hold explicit constructor lease across controller no-radio batch" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_LEASE AND (NOT C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH OR NOT C3_CIS_RE_ACL_RADIO_SCOPE))
    message(FATAL_ERROR "Controller lease requires no-radio batch and ACL radio scope")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_LEASE=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_LEASE}>)

option(C3_CIS_RE_ACL_CONTROLLER_STAGE "Stage and restore RX backing across leased no-radio batch" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_STAGE AND (NOT C3_CIS_RE_ACL_CONTROLLER_LEASE OR
   NOT C3_CIS_RE_RX_PINNED_HELPERS OR C3_CIS_RE_ACL_BACKING_STAGE_PROBE OR C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE))
    message(FATAL_ERROR "Controller staging requires lease/pinned helpers and other staging diagnostics OFF")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_STAGE=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_STAGE}>)

option(C3_CIS_RE_ACL_CONTROLLER_RX "One bounded RX programmer event under controller lease" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_RX)
    if(NOT C3_CIS_RE_ACL_CONTROLLER_STAGE OR C3_CIS_RE_ACL_BIS_SINGLE_PROBE)
        message(FATAL_ERROR "Controller RX requires staged lease, other single RX diagnostic OFF")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_controller_rx.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_RX=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_RX}>)

option(C3_CIS_RE_ACL_CONTROLLER_BIS "Use captured BIS source for the bounded controller RX event" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_BIS AND (NOT C3_CIS_RE_ACL_CONTROLLER_RX OR
   NOT CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST OR NOT CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST))
    message(FATAL_ERROR "Controller BIS requires controller RX and periodic acquisition/handoff")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_ACL_CONTROLLER_BIS=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_BIS}>)

option(C3_CIS_RE_ACL_CONTROLLER_REPEAT "Seven independently retired real BIS events, no node reuse" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_REPEAT AND NOT C3_CIS_RE_ACL_CONTROLLER_BIS)
    message(FATAL_ERROR "Controller repeat requires real controller BIS diagnostic")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_REPEAT=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_REPEAT}>)

option(C3_CIS_RE_ACL_CONTROLLER_STEREO "Alternate BIS1/BIS2 in bounded controller repeat diagnostic" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_STEREO AND NOT C3_CIS_RE_ACL_CONTROLLER_REPEAT)
    message(FATAL_ERROR "Controller stereo requires controller repeat")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_STEREO=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_STEREO}>)

option(C3_CIS_RE_ACL_CONTROLLER_BUFFERED "Buffer bounded RX/preflight receipts independently of UART" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_BUFFERED AND NOT C3_CIS_RE_ACL_CONTROLLER_REPEAT)
    message(FATAL_ERROR "Buffered controller receipts require controller repeat")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_BUFFERED=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_BUFFERED}>)

option(C3_CIS_RE_ACL_CONTROLLER_RECYCLE "Qualify one retired node reuse (eight RX events total)" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_RECYCLE AND NOT C3_CIS_RE_ACL_CONTROLLER_BUFFERED)
    message(FATAL_ERROR "Controller recycle requires buffered controller repeat")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_CONTROLLER_RECYCLE=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_RECYCLE}>)

option(C3_CIS_RE_ACL_CONTROLLER_STREAM "Experimental controller-paced two-BIS loop (20 seconds)" OFF)
if(C3_CIS_RE_ACL_CONTROLLER_STREAM AND (NOT C3_CIS_RE_ACL_CONTROLLER_STEREO OR NOT C3_CIS_RE_ACL_CONTROLLER_RECYCLE))
    message(FATAL_ERROR "Controller stream requires stereo and qualified recycle path")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_ACL_CONTROLLER_STREAM=$<BOOL:${C3_CIS_RE_ACL_CONTROLLER_STREAM}>)

if(C3_CIS_RE_ARBITER_RECEIPT_REPLAY AND C3_CIS_RE_ACL_CONTROLLER_STREAM)
    message(FATAL_ERROR "Receipt replay currently supports non-stream no-op task drain only")
endif()

option(C3_CIS_RE_ACL_STREAM_EARLY_END "End owned streaming RX after first valid packet" OFF)
if(C3_CIS_RE_ACL_STREAM_EARLY_END AND NOT C3_CIS_RE_ACL_CONTROLLER_STREAM)
    message(FATAL_ERROR "Stream packet-end requires controller stream")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_EARLY_END=$<BOOL:${C3_CIS_RE_ACL_STREAM_EARLY_END}>)

option(C3_CIS_RE_ACL_STREAM_RECOVERY "Experimental earliest-copy recovery across both BISes" OFF)
if(C3_CIS_RE_ACL_STREAM_RECOVERY AND NOT C3_CIS_RE_ACL_CONTROLLER_STREAM)
    message(FATAL_ERROR "Stream recovery requires controller stream")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_RECOVERY=$<BOOL:${C3_CIS_RE_ACL_STREAM_RECOVERY}>)

option(C3_CIS_RE_ACL_STREAM_PAIR_PROBE "One prequeued first-omitted/third-RX pair alongside ACL" OFF)
if(C3_CIS_RE_ACL_STREAM_PAIR_PROBE AND NOT C3_CIS_RE_ACL_STREAM_RECOVERY)
    message(FATAL_ERROR "Prequeued fallback probe requires stream recovery")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_PAIR_PROBE=$<BOOL:${C3_CIS_RE_ACL_STREAM_PAIR_PROBE}>)

option(C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST "Receive but deliberately discard first-copy payload before prequeued fallback" OFF)
if(C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST AND NOT C3_CIS_RE_ACL_STREAM_PAIR_PROBE)
    message(FATAL_ERROR "First RX loss injection requires the prequeued pair probe")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST=$<BOOL:${C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST}>)

set(C3_CIS_RE_ACL_STREAM_PAIR_BIS "1" CACHE STRING "Selected BIS for one-batch fallback probe")
if(NOT C3_CIS_RE_ACL_STREAM_PAIR_BIS MATCHES "^[12]$")
    message(FATAL_ERROR "Fallback pair probe BIS must be1 or2")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_PAIR_BIS=${C3_CIS_RE_ACL_STREAM_PAIR_BIS})

option(C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST "Inject payload loss in first RX of bounded fallback probe" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST=$<BOOL:${C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST}>)

option(C3_CIS_RE_ACL_STREAM_PAIR_REPEAT "Repeat safely retired prequeued pairs for the bounded20s stream" OFF)
if(C3_CIS_RE_ACL_STREAM_PAIR_REPEAT AND NOT C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST)
    message(FATAL_ERROR "Repeated pairs require real first RX and its qualified retirement handoff")
endif()
set(C3_CIS_RE_ACL_STREAM_PAIR_LEAD_HUS "5000" CACHE STRING "Repeated-pair selection lead; native publication guard remains3075HUS")
if(NOT C3_CIS_RE_ACL_STREAM_PAIR_LEAD_HUS MATCHES "^(3500|4000|5000|6000)$")
    message(FATAL_ERROR "Pair selection lead must be3500,4000,5000 or6000HUS")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_PAIR_REPEAT=$<BOOL:${C3_CIS_RE_ACL_STREAM_PAIR_REPEAT}>
    C3_CIS_RE_ACL_STREAM_PAIR_LEAD_HUS=${C3_CIS_RE_ACL_STREAM_PAIR_LEAD_HUS})

# Separate from the historical single-event guard switches above. Task admission
# only; native ACL duration, programmer lead and stop ownership are unchanged.
set(C3_CIS_RE_ACL_STREAM_SETUP_HUS "1000" CACHE STRING "Experimental controller-stream clearance before ACL")
if(NOT C3_CIS_RE_ACL_STREAM_SETUP_HUS MATCHES "^(1000|2000|2500)$")
    message(FATAL_ERROR "Controller stream setup clearance must be1000,2000or2500HUS")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_STREAM_SETUP_HUS=${C3_CIS_RE_ACL_STREAM_SETUP_HUS})

set(C3_CIS_RE_ACL_STREAM_TAIL_HUS "1000" CACHE STRING "Experimental controller-stream clearance after ACL")
if(NOT C3_CIS_RE_ACL_STREAM_TAIL_HUS MATCHES "^(1000|2000|2500)$")
    message(FATAL_ERROR "Controller stream tail clearance must be1000,2000or2500HUS")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_STREAM_TAIL_HUS=${C3_CIS_RE_ACL_STREAM_TAIL_HUS})

option(C3_CIS_RE_ACL_STREAM_PAIR_DEFER "Hold early tail preparation until exact first queue retirement" OFF)
if(C3_CIS_RE_ACL_STREAM_PAIR_DEFER AND NOT C3_CIS_RE_ACL_STREAM_PAIR_REPEAT)
    message(FATAL_ERROR "Deferred tail requires the repeated real-first pair diagnostic")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_STREAM_PAIR_DEFER=$<BOOL:${C3_CIS_RE_ACL_STREAM_PAIR_DEFER}>)

set(C3_CIS_RE_ACL_STREAM_SECONDS "20" CACHE STRING "Controller stream listening duration in seconds (0=continuous)")
if(NOT C3_CIS_RE_ACL_STREAM_SECONDS MATCHES "^[0-9]+$" OR C3_CIS_RE_ACL_STREAM_SECONDS LESS 0 OR C3_CIS_RE_ACL_STREAM_SECONDS GREATER 120)
    message(FATAL_ERROR "Controller stream duration must be 0 (continuous) or 1..120 seconds")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_ACL_STREAM_SECONDS=${C3_CIS_RE_ACL_STREAM_SECONDS})

option(C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE "Read-only last64 ACL/BIS boundary receipts" OFF)
if(C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE)
    if(NOT C3_CIS_RE_ACL_CONTROLLER_STREAM OR NOT C3_CIS_RE_ACL_EPOCH_OBSERVE OR CONFIG_C3_CIS_RE_ACL_TRACE)
        message(FATAL_ERROR "Boundary receipts require stream/epoch-only ACL wrappers")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "c3_acl_boundary_trace.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE=$<BOOL:${C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE}>)

option(C3_CIS_RE_I2S_WRITE_TRACE "Build-local pinned I2S copy observer" OFF)
option(C3_CIS_RE_I2S_PRESENTATION_START "Preload first48k PCM frame and enable I2S at its presentation target" OFF)
if(C3_CIS_RE_I2S_PRESENTATION_START AND (NOT C3_CIS_RE_I2S_PLAYBACK OR
   NOT C3_CIS_RE_I2S_DMA_BUFFERS STREQUAL "2" OR NOT C3_CIS_RE_PCM_PREBUFFER_FRAMES STREQUAL "1"))
    message(FATAL_ERROR "Presentation start requires I2S playback, two DMA buffers and one-frame prebuffer")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_I2S_PRESENTATION_START=$<BOOL:${C3_CIS_RE_I2S_PRESENTATION_START}>)
set(C3_CIS_RE_I2S_START_RATE_PPM "0" CACHE STRING "Fixed initial I2S rate correction, READY state only, in ppm")
if(NOT C3_CIS_RE_I2S_START_RATE_PPM MATCHES "^-?[0-9]+$" OR
   C3_CIS_RE_I2S_START_RATE_PPM LESS -100 OR C3_CIS_RE_I2S_START_RATE_PPM GREATER 100 OR
   (NOT C3_CIS_RE_I2S_START_RATE_PPM STREQUAL "0" AND NOT C3_CIS_RE_I2S_PRESENTATION_START))
    message(FATAL_ERROR "Initial rate correction requires presentation start and -100..100ppm")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_I2S_START_RATE_PPM=${C3_CIS_RE_I2S_START_RATE_PPM})
option(C3_CIS_RE_I2S_AUTO_RATE "Experimental bounded automatic I2S clock feedback" OFF)
if(C3_CIS_RE_I2S_AUTO_RATE AND (NOT C3_CIS_RE_I2S_PRESENTATION_START OR
   NOT C3_CIS_RE_I2S_WRITE_TRACE OR NOT C3_CIS_RE_I2S_START_RATE_PPM STREQUAL "0"))
    message(FATAL_ERROR "Auto rate requires traced presentation start and zero fixed calibration")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_I2S_AUTO_RATE=$<BOOL:${C3_CIS_RE_I2S_AUTO_RATE}>)
if(C3_CIS_RE_I2S_AUTO_RATE)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_rate_feedback.c" "c3_bis_i2s_fractional.c" "c3_bis_rate_center.c")
endif()
option(C3_CIS_RE_I2S_STREAM_FRACTIONAL "Fractional I2S clock control for controller-stream stereo playback" OFF)
if(C3_CIS_RE_I2S_STREAM_FRACTIONAL AND C3_CIS_RE_I2S_AUTO_RATE)
    message(FATAL_ERROR "Choose either C3_CIS_RE_I2S_AUTO_RATE or C3_CIS_RE_I2S_STREAM_FRACTIONAL, not both")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_I2S_STREAM_FRACTIONAL=$<BOOL:${C3_CIS_RE_I2S_STREAM_FRACTIONAL}>)
if(C3_CIS_RE_I2S_STREAM_FRACTIONAL AND NOT C3_CIS_RE_I2S_AUTO_RATE)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_i2s_fractional.c")
endif()
if(C3_CIS_RE_I2S_WRITE_TRACE)
    if(NOT C3_CIS_RE_I2S_PLAYBACK)
        message(FATAL_ERROR "I2S write tracing requires PCM playback")
    endif()
    idf_component_get_property(c3_trace_lib esp_driver_i2s COMPONENT_LIB)
    idf_component_get_property(c3_trace_dir esp_driver_i2s COMPONENT_DIR)
    set(c3_trace_copy "${CMAKE_CURRENT_BINARY_DIR}/observed_i2s_common.c")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${c3_trace_dir}/i2s_common.c" "${CMAKE_CURRENT_LIST_DIR}/tools/instrument_i2s.py")
    execute_process(COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/tools/instrument_i2s.py"
        "${c3_trace_dir}/i2s_common.c" "${c3_trace_copy}"
        RESULT_VARIABLE c3_trace_result ERROR_VARIABLE c3_trace_error)
    if(NOT c3_trace_result EQUAL 0)
        message(FATAL_ERROR "I2S observer generation failed: ${c3_trace_error}")
    endif()
    get_target_property(c3_trace_sources ${c3_trace_lib} SOURCES)
    set(c3_trace_new_sources "")
    set(c3_trace_replaced 0)
    foreach(c3_source IN LISTS c3_trace_sources)
        if(c3_source MATCHES "(^|/)i2s_common[.]c$")
            list(APPEND c3_trace_new_sources "${c3_trace_copy}")
            math(EXPR c3_trace_replaced "${c3_trace_replaced}+1")
        else()
            list(APPEND c3_trace_new_sources "${c3_source}")
        endif()
    endforeach()
    if(NOT c3_trace_replaced EQUAL 1)
        message(FATAL_ERROR "Expected exactly one reviewed I2S source")
    endif()
    set_property(TARGET ${c3_trace_lib} PROPERTY SOURCES "${c3_trace_new_sources}")
    target_include_directories(${c3_trace_lib} PRIVATE "${c3_trace_dir}")
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_i2s_observer.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_I2S_WRITE_TRACE=$<BOOL:${C3_CIS_RE_I2S_WRITE_TRACE}>)

option(C3_CIS_RE_I2S_FRACTIONAL "Experimental C3 fractional-only I2S actuator" OFF)
if(C3_CIS_RE_I2S_FRACTIONAL AND NOT C3_CIS_RE_I2S_AUTO_RATE)
 message(FATAL_ERROR "Fractional actuator requires automatic rate observation")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_I2S_FRACTIONAL=$<BOOL:${C3_CIS_RE_I2S_FRACTIONAL}>)

option(C3_CIS_RE_I2S_RATE_CENTER "Experimental15s fixed-point I2S drift learning" OFF)
if(C3_CIS_RE_I2S_RATE_CENTER AND NOT C3_CIS_RE_I2S_FRACTIONAL)
 message(FATAL_ERROR "Slow rate centering requires guarded fractional actuation")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_I2S_RATE_CENTER=$<BOOL:${C3_CIS_RE_I2S_RATE_CENTER}>)

option(C3_CIS_RE_SCHED_ROUTE_SNAPSHOT "Task-only read-only installed scheduler route capture" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_ROUTE_SNAPSHOT=$<BOOL:${C3_CIS_RE_SCHED_ROUTE_SNAPSHOT}>)

option(C3_CIS_RE_SCHED_NATIVE_TIMER "Unqualified task-side native timer service binding; no automatic activation" OFF)
if(C3_CIS_RE_SCHED_NATIVE_TIMER AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_ROUTE_SNAPSHOT))
 message(FATAL_ERROR "Native timer binding requires C3 and read-only scheduler route snapshot")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_NATIVE_TIMER=$<BOOL:${C3_CIS_RE_SCHED_NATIVE_TIMER}>)

option(C3_CIS_RE_SCHED_TIMER_MMIO_READBACK "Unqualified read-only timer operand probe; no automatic execution" OFF)
if(C3_CIS_RE_SCHED_TIMER_MMIO_READBACK AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_ROUTE_SNAPSHOT))
 message(FATAL_ERROR "Timer operand probe requires C3 and read-only scheduler route snapshot")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_TIMER_MMIO_READBACK=$<BOOL:${C3_CIS_RE_SCHED_TIMER_MMIO_READBACK}>)

option(C3_CIS_RE_SCHED_NATIVE_CALLBACK "Unqualified task-side native callback seam; no automatic execution" OFF)
if(C3_CIS_RE_SCHED_NATIVE_CALLBACK AND NOT CONFIG_IDF_TARGET_ESP32C3)
 message(FATAL_ERROR "Native callback seam requires pinned C3 target")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_NATIVE_CALLBACK=$<BOOL:${C3_CIS_RE_SCHED_NATIVE_CALLBACK}>)

option(C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER "Unqualified task-side native HS alarm binding; no activation" OFF)
if(C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_ROUTE_SNAPSHOT))
 message(FATAL_ERROR "Native HS binding requires pinned C3 and installed-route observation")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER=$<BOOL:${C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER}>)

option(C3_CIS_RE_SCHED_NATIVE_ENTRY "Unqualified C3 IRAM mailbox entries; no route installation" OFF)
if(C3_CIS_RE_SCHED_NATIVE_ENTRY AND NOT CONFIG_IDF_TARGET_ESP32C3)
    message(FATAL_ERROR "Native scheduler mailbox entries require pinned ESP32-C3")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_NATIVE_ENTRY=$<BOOL:${C3_CIS_RE_SCHED_NATIVE_ENTRY}>)

option(C3_CIS_RE_SCHED_RT_PLACEMENT "Place reconstructed scheduler core functions in IRAM; no runtime activation" OFF)
if(C3_CIS_RE_SCHED_RT_PLACEMENT AND NOT CONFIG_IDF_TARGET_ESP32C3)
    message(FATAL_ERROR "Scheduler RT placement is qualified for compile/link on pinned C3 only")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RT_PLACEMENT=$<BOOL:${C3_CIS_RE_SCHED_RT_PLACEMENT}>)

option(C3_CIS_RE_SCHED_RT_CLOCK "Unqualified ISR-only pinned clock binding; no automatic activation" OFF)
if(C3_CIS_RE_SCHED_RT_CLOCK AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "RT clock requires pinned C3 and scheduler IRAM placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RT_CLOCK=$<BOOL:${C3_CIS_RE_SCHED_RT_CLOCK}>)

option(C3_CIS_RE_SCHED_RT_TIMERS "Unqualified ISR timer service candidates; no automatic activation" OFF)
if(C3_CIS_RE_SCHED_RT_TIMERS AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "RT timers require pinned C3, RT clock and core IRAM placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RT_TIMERS=$<BOOL:${C3_CIS_RE_SCHED_RT_TIMERS}>)

option(C3_CIS_RE_SCHED_ACL_CAPTURE "Unqualified ISR-only read-only ACL capture candidate; no activation" OFF)
if(C3_CIS_RE_SCHED_ACL_CAPTURE AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT OR NOT C3_CIS_RE_ACL_EPOCH_OBSERVE OR NOT C3_CIS_RE_ACL_IDENTITY_PROBE))
    message(FATAL_ERROR "ACL ISR capture requires C3, RT placement/clock, lifecycle epoch and existing task identity capture")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_ACL_CAPTURE=$<BOOL:${C3_CIS_RE_SCHED_ACL_CAPTURE}>)

option(C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY "Unqualified ISR mailbox-to-dispatcher delivery; no activation" OFF)
if(C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_NATIVE_ENTRY OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "IRQ entry delivery requires C3, native mailbox entry and RT clock/placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY=$<BOOL:${C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY}>)

option(C3_CIS_RE_SCHED_RT_KICK "Unqualified ISR kick getter/zero-flag completion; no skip or activation" OFF)
if(C3_CIS_RE_SCHED_RT_KICK AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "ISR kick polling requires C3 and RT clock/placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RT_KICK=$<BOOL:${C3_CIS_RE_SCHED_RT_KICK}>)

option(C3_CIS_RE_SCHED_RT_FRAME "Unqualified ISR completion adapter; no installation" OFF)
if(C3_CIS_RE_SCHED_RT_FRAME AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "RT frame requires C3 RT clock and placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RT_FRAME=$<BOOL:${C3_CIS_RE_SCHED_RT_FRAME}>)

option(C3_CIS_RE_SCHED_PROGRAM_CAPTURE "Unqualified read-only programmer queue capture; no installation" OFF)
if(C3_CIS_RE_SCHED_PROGRAM_CAPTURE AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "Programmer capture requires C3 RT clock and placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_PROGRAM_CAPTURE=$<BOOL:${C3_CIS_RE_SCHED_PROGRAM_CAPTURE}>)

option(C3_CIS_RE_SCHED_PROGRAM_FINISH "Unqualified owned end/skip backend and exact queue retirement stores" OFF)
if(C3_CIS_RE_SCHED_PROGRAM_FINISH AND (NOT C3_CIS_RE_SCHED_PROGRAM_CAPTURE OR NOT C3_CIS_RE_SCHED_RT_FRAME))
    message(FATAL_ERROR "Programmer finish requires capture and native frame adapters")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_PROGRAM_FINISH=$<BOOL:${C3_CIS_RE_SCHED_PROGRAM_FINISH}>)

option(C3_CIS_RE_SCHED_PUBLICATION "Unqualified native root/list publication; no activation" OFF)
if(C3_CIS_RE_SCHED_PUBLICATION AND (NOT C3_CIS_RE_SCHED_RT_PLACEMENT OR NOT C3_CIS_RE_SCHED_RT_CLOCK))
    message(FATAL_ERROR "Native publication requires C3 RT clock and placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_PUBLICATION=$<BOOL:${C3_CIS_RE_SCHED_PUBLICATION}>)

option(C3_CIS_RE_SCHED_RT_CALLBACK "Unqualified ISR native a0 callback seam" OFF)
if(C3_CIS_RE_SCHED_RT_CALLBACK AND (NOT C3_CIS_RE_SCHED_RT_PLACEMENT OR NOT C3_CIS_RE_SCHED_RT_CLOCK))
    message(FATAL_ERROR "RT callbacks require C3 RT placement and clock")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RT_CALLBACK=$<BOOL:${C3_CIS_RE_SCHED_RT_CALLBACK}>)
option(C3_CIS_RE_SCHED_ENGINE_NATIVE "Unqualified native callback/publication engine composition" OFF)
if(C3_CIS_RE_SCHED_ENGINE_NATIVE AND (NOT C3_CIS_RE_SCHED_RT_CALLBACK OR NOT C3_CIS_RE_SCHED_PUBLICATION OR NOT C3_CIS_RE_SCHED_PROGRAM_CAPTURE))
    message(FATAL_ERROR "Native engine requires RT callbacks, publication and programmer capture")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_ENGINE_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_ENGINE_NATIVE}>)

option(C3_CIS_RE_SCHED_RUNTIME_NATIVE "Unqualified native runtime and explicit entry binding; no route installer" OFF)
if(C3_CIS_RE_SCHED_RUNTIME_NATIVE AND (NOT C3_CIS_RE_SCHED_ENGINE_NATIVE OR NOT C3_CIS_RE_SCHED_PROGRAM_FINISH OR NOT C3_CIS_RE_SCHED_RT_KICK OR NOT C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY))
    message(FATAL_ERROR "Native runtime requires native engine, finish, kick and ISR delivery")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_RUNTIME_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_RUNTIME_NATIVE}>)

option(C3_CIS_RE_SCHED_PROGRAM_GUARD "Unqualified common packet-programmer pre-write backing guard" OFF)
if(C3_CIS_RE_SCHED_PROGRAM_GUARD AND (NOT C3_CIS_RE_SCHED_ENGINE_NATIVE OR NOT C3_CIS_RE_SCHED_PROGRAM_CAPTURE))
    message(FATAL_ERROR "Programmer guard requires native engine and programmer capture")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_PROGRAM_GUARD=$<BOOL:${C3_CIS_RE_SCHED_PROGRAM_GUARD}>)

option(C3_CIS_RE_SCHED_AUX_NATIVE "Unqualified native alarm/planner/slice publication" OFF)
if(C3_CIS_RE_SCHED_AUX_NATIVE AND (NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "Native auxiliary publication requires RT clock and placement")
endif()
if(C3_CIS_RE_SCHED_ENGINE_NATIVE AND NOT C3_CIS_RE_SCHED_AUX_NATIVE)
    message(FATAL_ERROR "Native engine requires auxiliary alarm/planner/slice publication")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_AUX_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_AUX_NATIVE}>)

option(C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE "Unqualified ISR slice-entry/publication/restart composition; no installer" OFF)
if(C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_AUX_NATIVE OR NOT C3_CIS_RE_SCHED_PUBLICATION))
    message(FATAL_ERROR "Native slice entries require C3 auxiliary and arbiter publication")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE}>)

option(C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY "Unqualified saved-MIE task entry/publication gate; no clock-reader fallback" OFF)
if(C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_RT_CLOCK OR NOT C3_CIS_RE_SCHED_RT_PLACEMENT))
    message(FATAL_ERROR "Excluded task entry requires C3 RT clock/placement")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY=$<BOOL:${C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY}>)

option(C3_CIS_RE_SCHED_REMOVE_NATIVE "Unqualified arbiter remove entry/publication/timer composition; no installer" OFF)
if(C3_CIS_RE_SCHED_REMOVE_NATIVE AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_PUBLICATION OR NOT C3_CIS_RE_SCHED_AUX_NATIVE OR NOT C3_CIS_RE_SCHED_RT_TIMERS))
    message(FATAL_ERROR "Native arbiter remove requires C3 publications and RT timers")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_REMOVE_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_REMOVE_NATIVE}>)

option(C3_CIS_RE_SCHED_INSERT_NATIVE "Unqualified ROM-profile arbiter insertion entry; no installer" OFF)
if(C3_CIS_RE_SCHED_INSERT_NATIVE AND NOT C3_CIS_RE_SCHED_REMOVE_NATIVE)
    message(FATAL_ERROR "Native insertion requires bound shared arbiter removal/publication/timer services")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_INSERT_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_INSERT_NATIVE}>)

if(NOT C3_CIS_RE_LEAN_BUILD)
    target_sources(${COMPONENT_LIB} PRIVATE "schedulers/global_mode_b/c3_sched_alarm_entry.c" "schedulers/global_mode_b/c3_sched_alarm_entry_native.c" "schedulers/global_mode_b/c3_sched_plan_entry.c" "schedulers/global_mode_b/c3_sched_plan_entry_native.c" "schedulers/global_mode_b/c3_sched_init_entry.c" "schedulers/global_mode_b/c3_sched_init_entry_native.c" "schedulers/global_mode_b/c3_sched_entry_catalog.c" "schedulers/global_mode_b/c3_sched_route_bundle.c")
endif()
option(C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE "Unqualified alarm entry/publication/HS composition" OFF)
if(C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE AND (NOT C3_CIS_RE_SCHED_REMOVE_NATIVE OR NOT C3_CIS_RE_SCHED_RT_TIMERS))
    message(FATAL_ERROR "Native alarm entries require shared arbiter owner and RT timers")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE}>)
option(C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE "Unqualified planner entry/query/publication composition" OFF)
if(C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE AND NOT C3_CIS_RE_SCHED_REMOVE_NATIVE)
    message(FATAL_ERROR "Native planner entries require shared arbiter owner")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE}>)
option(C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE "Unqualified quiescent native scheduler init entries" OFF)
if(C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE AND NOT C3_CIS_RE_SCHED_REMOVE_NATIVE)
    message(FATAL_ERROR "Native init entries require shared arbiter owner")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE=$<BOOL:${C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE}>)
option(C3_CIS_RE_SCHED_ENTRY_CATALOG "Discover all disabled native entry addresses; no installer" OFF)
if(C3_CIS_RE_SCHED_ENTRY_CATALOG AND (NOT C3_CIS_RE_SCHED_RUNTIME_NATIVE OR NOT C3_CIS_RE_SCHED_INSERT_NATIVE OR NOT C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE OR NOT C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE OR NOT C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE OR NOT C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE OR NOT C3_CIS_RE_SCHED_PROGRAM_GUARD))
    message(FATAL_ERROR "Full entry catalog requires runtime, arbiter, slice, alarm, planner, init and programmer guard")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_ENTRY_CATALOG=$<BOOL:${C3_CIS_RE_SCHED_ENTRY_CATALOG}>)

if(NOT C3_CIS_RE_LEAN_BUILD)
    target_sources(${COMPONENT_LIB} PRIVATE "schedulers/global_mode_b/c3_sched_route_handoff.c" "schedulers/global_mode_b/c3_sched_route_handoff_native.c" "schedulers/global_mode_b/c3_sched_bootstrap_services.c" "schedulers/global_mode_b/c3_sched_owner.c")
endif()
option(C3_CIS_RE_SCHED_ROUTE_HANDOFF "Unqualified explicit frozen-task IP table pointer publication; no player caller" OFF)
if(C3_CIS_RE_SCHED_ROUTE_HANDOFF AND (NOT CONFIG_IDF_TARGET_ESP32C3 OR NOT C3_CIS_RE_SCHED_ENTRY_CATALOG))
    message(FATAL_ERROR "Route handoff requires C3 and all native entry groups")
endif()
if(C3_CIS_RE_SCHED_ROUTE_HANDOFF)
    set_source_files_properties(
        "schedulers/common/c3_iso_scheduler.c"
        "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"
        "schedulers/global_mode_b/c3_sched_bridge.c"
        "schedulers/global_mode_b/c3_sched_engine.c"
        "schedulers/global_mode_b/c3_sched_engine_native.c"
        "schedulers/global_mode_b/c3_sched_events.c"
        "schedulers/global_mode_b/c3_sched_programmer.c"
        "schedulers/global_mode_b/c3_sched_publication.c"
        "schedulers/global_mode_b/c3_sched_publication_native.c"
        "schedulers/global_mode_b/c3_sched_aux_publication.c"
        "schedulers/global_mode_b/c3_sched_aux_native.c"
        "schedulers/global_mode_b/c3_sched_writeback.c"
        "schedulers/global_mode_b/c3_sched_dispatch.c"
        "schedulers/global_mode_b/c3_sched_entry.c"
        "schedulers/global_mode_b/c3_sched_entry_delivery.c"
        "schedulers/global_mode_b/c3_sched_callback_native.c"
        "schedulers/global_mode_b/c3_sched_callback_owner.c"
        "schedulers/global_mode_b/c3_sched_callback_irq.c"
        "schedulers/global_mode_b/c3_sched_timer_service.c"
        "schedulers/global_mode_b/c3_sched_timer_native.c"
        "schedulers/global_mode_b/c3_sched_rt_timers.c"
        "schedulers/global_mode_b/c3_sched_rt_clock.c"
        "schedulers/global_mode_b/c3_sched_finish_native.c"
        "schedulers/global_mode_b/c3_sched_frame.c"
        "schedulers/global_mode_b/c3_sched_frame_native.c"
        "schedulers/global_mode_b/c3_sched_insert_native.c"
        "schedulers/global_mode_b/c3_sched_insert_service.c"
        "schedulers/global_mode_b/c3_sched_arb_native.c"
        "schedulers/global_mode_b/c3_sched_native_event.c"
        "schedulers/global_mode_b/c3_sched_retry.c"
        "schedulers/global_mode_b/c3_sched_remove_native.c"
        "schedulers/global_mode_b/c3_sched_remove_service.c"
        "schedulers/global_mode_b/c3_sched_kick.c"
        "schedulers/global_mode_b/c3_sched_runtime.c"
        "schedulers/global_mode_b/c3_sched_runtime_native.c"
        "schedulers/global_mode_b/c3_sched_program_capture.c"
        "schedulers/global_mode_b/c3_sched_program_guard.c"
        "schedulers/global_mode_b/c3_sched_program_observe.c"
        "schedulers/global_mode_b/c3_sched_program_finish.c"
        PROPERTIES COMPILE_OPTIONS "-O2"
    )
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_SCHED_ROUTE_HANDOFF=$<BOOL:${C3_CIS_RE_SCHED_ROUTE_HANDOFF}>)


option(C3_SCHED_AUDIT "Check the flat scheduler wait-list before insertion" OFF)
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_SCHED_AUDIT=$<BOOL:${C3_SCHED_AUDIT}>)
option(C3_CIS_RE_RT_SCHED "Flat zero-allocation hard-realtime BLE arbiter/programmer replacement" OFF)
if(C3_CIS_RE_RT_SCHED)
    target_sources(${COMPONENT_LIB} PRIVATE "schedulers/rt_flat/c3_rt_sched.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_RT_SCHED=$<BOOL:${C3_CIS_RE_RT_SCHED}>)

if(C3_CIS_RE_LEAN_BUILD AND (NOT C3_CIS_RE_RT_SCHED OR NOT C3_CIS_RE_ACL_CONTROLLER_STREAM))
    message(FATAL_ERROR "Lean build requires C3_CIS_RE_RT_SCHED and C3_CIS_RE_ACL_CONTROLLER_STREAM")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC C3_CIS_RE_LEAN_BUILD=$<BOOL:${C3_CIS_RE_LEAN_BUILD}>)

if(C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES AND
   ((NOT C3_CIS_RE_SCHED_ROUTE_HANDOFF AND NOT C3_CIS_RE_RT_SCHED) OR NOT C3_CIS_RE_ACL_CONTROLLER_STREAM))
    message(FATAL_ERROR "Mixed replacement routes require scheduler handoff or RT sched and the controller stream")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES=$<BOOL:${C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES}>)

option(C3_CIS_RE_STANDALONE_STREAM "Autonomous continuous BIS playback without requiring an ACL connection; leaves LLM slots 0..1 free for dynamic BLE adv/ACL" OFF)
if(C3_CIS_RE_STANDALONE_STREAM AND
   (NOT C3_CIS_RE_ACL_CONTROLLER_STREAM OR (NOT C3_CIS_RE_RT_SCHED AND NOT C3_CIS_RE_SCHED_ROUTE_HANDOFF)))
    message(FATAL_ERROR "Standalone stream requires C3_CIS_RE_ACL_CONTROLLER_STREAM and either C3_CIS_RE_RT_SCHED or C3_CIS_RE_SCHED_ROUTE_HANDOFF")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_STANDALONE_STREAM=$<BOOL:${C3_CIS_RE_STANDALONE_STREAM}>)

option(C3_CIS_RE_ACL_STREAM_PROFILE "Profile mixed controller stream callbacks and decode timings" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_PROFILE=$<BOOL:${C3_CIS_RE_ACL_STREAM_PROFILE}>)

option(C3_CIS_RE_ACL_STREAM_ISR_CHAIN "ISR-chained BIS rearming for controller stream" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_ACL_STREAM_ISR_CHAIN=$<BOOL:${C3_CIS_RE_ACL_STREAM_ISR_CHAIN}>)
if(C3_CIS_RE_ACL_STREAM_ISR_CHAIN)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_bis_isr_rearm.c")
endif()

option(C3_CIS_RE_HW_DEBUG_GUARD "Hardware debug guard rails for mixed ACL/BIS controller stream" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_HW_DEBUG_GUARD=$<BOOL:${C3_CIS_RE_HW_DEBUG_GUARD}>)
if(C3_CIS_RE_HW_DEBUG_GUARD)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_hw_debug.c")
endif()

option(C3_CIS_RE_IRQ_PRIORITY_SHAPING "IRQ priority shaping for mixed ACL/BIS audio/RMT interrupts" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_IRQ_PRIORITY_SHAPING=$<BOOL:${C3_CIS_RE_IRQ_PRIORITY_SHAPING}>)
if(C3_CIS_RE_IRQ_PRIORITY_SHAPING)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_intr_priority.c")
endif()

option(C3_CIS_RE_RMT_COPY_RECOVERY "Hardware-timed RMT copy recovery for missed BIS copies" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RMT_COPY_RECOVERY=$<BOOL:${C3_CIS_RE_RMT_COPY_RECOVERY}>)
if(C3_CIS_RE_RMT_COPY_RECOVERY)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rmt_copy_recovery.c")
endif()

option(C3_CIS_RE_RMT_SEQUENCER "RMT hardware sequencer backend" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RMT_SEQUENCER=$<BOOL:${C3_CIS_RE_RMT_SEQUENCER}>)
if(C3_CIS_RE_RMT_SEQUENCER)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rmt_sequencer.c")
endif()

option(C3_CIS_RE_RMT_RADIO_PROF "RMT hardware radio profiler" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RMT_RADIO_PROF=$<BOOL:${C3_CIS_RE_RMT_RADIO_PROF}>)
if(C3_CIS_RE_RMT_RADIO_PROF)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rmt_radio_prof.c")
endif()

option(C3_CIS_RE_RMT_WATCHDOG "RMT hardware BIS-arrival deadline watchdog" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_RMT_WATCHDOG=$<BOOL:${C3_CIS_RE_RMT_WATCHDOG}>)
if(C3_CIS_RE_RMT_WATCHDOG)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rmt_watchdog.c")
endif()

if(C3_CIS_RE_RMT_SEQUENCER OR C3_CIS_RE_RMT_RADIO_PROF OR C3_CIS_RE_RMT_WATCHDOG)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_rmt_core.c")
endif()

option(C3_CIS_RE_CIS_ACL_CS_ACK "Experimental hijacked ACL Peripheral CS for 150us CIS ACKs" OFF)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_CIS_ACL_CS_ACK=$<BOOL:${C3_CIS_RE_CIS_ACL_CS_ACK}>)
if(C3_CIS_RE_CIS_ACL_CS_ACK)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_cis_acl_cs.c")
endif()

option(C3_CIS_RE_BIS_BROADCASTER_RF "Experimental ESP32-C3 BIS Broadcaster RF TX backend (FORMAT=28 + BIGInfo ACAD)" OFF)
if(C3_CIS_RE_BIS_BROADCASTER_RF AND (NOT C3_CIS_RE_RT_SCHED OR NOT C3_CIS_RE_NATIVE_BACKEND))
    message(FATAL_ERROR "C3_CIS_RE_BIS_BROADCASTER_RF requires C3_CIS_RE_RT_SCHED and C3_CIS_RE_NATIVE_BACKEND")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_BIS_BROADCASTER_RF=$<BOOL:${C3_CIS_RE_BIS_BROADCASTER_RF}>)
if(C3_CIS_RE_BIS_BROADCASTER_RF)
    target_sources(${COMPONENT_LIB} PRIVATE "c3_per_adv_biginfo.c" "c3_bis_tx_driver.c")
endif()

option(C3_CIS_RE_CIS_CENTRAL_RF "Experimental ESP32-C3 BLE 5.2+ CIS Central RF backend (FORMAT=2 + LLCP 4-hook shim + HW-AES CCM)" OFF)
if(CONFIG_C3_CIS_RE_CIS_CENTRAL_RF)
    set(C3_CIS_RE_CIS_CENTRAL_RF ON)
endif()
if(C3_CIS_RE_CIS_CENTRAL_RF AND (NOT C3_CIS_RE_RT_SCHED OR NOT C3_CIS_RE_NATIVE_BACKEND))
    message(FATAL_ERROR "C3_CIS_RE_CIS_CENTRAL_RF requires C3_CIS_RE_RT_SCHED and C3_CIS_RE_NATIVE_BACKEND")
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_CIS_CENTRAL_RF=$<BOOL:${C3_CIS_RE_CIS_CENTRAL_RF}>)
if(C3_CIS_RE_CIS_CENTRAL_RF)
    target_sources(${COMPONENT_LIB} PRIVATE
        "c3_cis_crypto.c"
        "c3_cis_llcp_central.c"
        "c3_cis_central_driver.c")
endif()

option(C3_CIS_RE_IEEE802154 "Experimental IEEE 802.15.4 software PHY/MAC over RW-BLE 2M PHY" OFF)
if(CONFIG_C3_IEEE802154_ENABLE)
    set(C3_CIS_RE_IEEE802154 ON)
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    C3_CIS_RE_IEEE802154=$<BOOL:${C3_CIS_RE_IEEE802154}>)
if(C3_CIS_RE_IEEE802154)
    if(CONFIG_IEEE802154_ENABLED)
        message(FATAL_ERROR "CONFIG_C3_IEEE802154_ENABLE cannot be combined with stock CONFIG_IEEE802154_ENABLED")
    endif()
    if(NOT C3_CIS_RE_RT_SCHED)
        message(FATAL_ERROR "CONFIG_C3_IEEE802154_ENABLE requires C3_CIS_RE_RT_SCHED=ON")
    endif()
    target_include_directories(${COMPONENT_LIB} PUBLIC
        "${IDF_PATH}/components/ieee802154/include")
    target_sources(${COMPONENT_LIB} PRIVATE
        "c3_i154_phy.c"
        "c3_i154_mac.c"
        "c3_i154_radio.c"
        "c3_i154_api.c"
        "c3_i154_unsupported.c")
endif()
