option(C3_SAMPLE_SCHED_ALARM_PROBE "Exercise the custom alarm model using GPTimer" OFF)
option(C3_SAMPLE_SCHED_TABLE_SWAP "Exercise reversible identical-table publication" OFF)
option(C3_SAMPLE_SCHED_CHANGED_ROUTE "Exercise one reversible planner NULL route" OFF)
option(C3_SAMPLE_SCHED_ADV_ROUTE "Observe stock insertion during bounded advertising" OFF)
option(C3_SAMPLE_SCHED_ADV_STOCK "Run advertising without table interception" OFF)
option(C3_SAMPLE_SCHED_HS_ROUTE "Use the controller HS IRQ for one custom alarm" OFF)
option(C3_SAMPLE_SCHED_HOOK_GUARD "Trap if the preserved ROM hook is called during joint timer dispatch" OFF)
option(C3_SAMPLE_SCHED_HUS_ROUTE "Measure two native HUS preparation deadlines" OFF)
option(C3_SAMPLE_ACL_PROGRAM_TRACE "Trace stock ACL programmer submissions" OFF)
option(C3_SAMPLE_ACL_HOOK_TRACE "Run a connectable ACL-only probe with fixed-ring LLD tracing" OFF)
option(C3_SAMPLE_SCHED_ACL_TABLE_COPY "Publish an identical route-table copy briefly during an ACL connection" OFF)
option(C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER "Temporarily route live ACL inserts through a narrow replacement forwarder" OFF)
set(scheduler "${CMAKE_CURRENT_LIST_DIR}/../../../components/c3_cis_re")
if(C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT)
    file(GLOB scheduler_sources CONFIGURE_DEPENDS "${scheduler}/schedulers/global_mode_b/c3_sched_*.c")
    list(APPEND scheduler_sources "${scheduler}/schedulers/common/c3_iso_scheduler.c"
        "${scheduler}/schedulers/global_mode_b/c3_iso_arbiter_shadow.c" "${scheduler}/c3_acl_timing.c")
else()
    set(scheduler_sources "${scheduler}/schedulers/global_mode_b/c3_sched_routes.c"
        "${scheduler}/schedulers/global_mode_b/c3_sched_rt_clock.c"
        "${scheduler}/schedulers/global_mode_b/c3_sched_alarm_native.c"
        "${scheduler}/schedulers/global_mode_b/c3_sched_alarm_service.c"
        "${scheduler}/schedulers/global_mode_b/c3_sched_timer_native.c"
        "${scheduler}/schedulers/global_mode_b/c3_sched_timer_readback.c")
endif()
idf_component_register(
    SRCS "main.c" ${scheduler_sources}
    PRIV_INCLUDE_DIRS "${scheduler}/include" "${scheduler}/priv_include"
        "${scheduler}/schedulers/common/include"
        "${scheduler}/schedulers/common/priv_include"
        "${scheduler}/schedulers/global_mode_b/include"
        "${scheduler}/schedulers/global_mode_b/priv_include"
    PRIV_REQUIRES bt freertos log nvs_flash esp_driver_gptimer
)
if(C3_SAMPLE_SCHED_LIVE_NO_RADIO AND NOT C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT)
    message(FATAL_ERROR "Live no-radio run requires C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON")
endif()
if(C3_SAMPLE_SCHED_LIVE_ACL AND NOT C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT)
    message(FATAL_ERROR "Live ACL run requires C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON")
endif()
if(C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL AND NOT C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT)
    message(FATAL_ERROR "Live LE Audio control run requires C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON")
endif()
if((C3_SAMPLE_SCHED_LIVE_NO_RADIO AND C3_SAMPLE_SCHED_LIVE_ACL) OR
   (C3_SAMPLE_SCHED_LIVE_NO_RADIO AND C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL) OR
   (C3_SAMPLE_SCHED_LIVE_ACL AND C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL))
    message(FATAL_ERROR "Select only one of C3_SAMPLE_SCHED_LIVE_NO_RADIO, C3_SAMPLE_SCHED_LIVE_ACL, or C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=$<BOOL:${C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT}>
    C3_SAMPLE_SCHED_LIVE_NO_RADIO=$<BOOL:${C3_SAMPLE_SCHED_LIVE_NO_RADIO}>
    C3_SAMPLE_SCHED_LIVE_ACL=$<BOOL:${C3_SAMPLE_SCHED_LIVE_ACL}>
    C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL=$<BOOL:${C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL}>
    C3_CIS_RE_SCHED_ROUTE_SNAPSHOT=1
    C3_CIS_RE_SCHED_TIMER_MMIO_READBACK=1
)

if(C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT)
    foreach(feature RT_PLACEMENT RT_CLOCK RT_TIMERS NATIVE_ENTRY
            ENTRY_IRQ_DELIVERY RT_KICK RT_FRAME PROGRAM_CAPTURE PROGRAM_FINISH
            PUBLICATION RT_CALLBACK ENGINE_NATIVE RUNTIME_NATIVE PROGRAM_GUARD
            AUX_NATIVE SLICE_ENTRY_NATIVE EXCLUDED_TASK_ENTRY REMOVE_NATIVE
            INSERT_NATIVE ALARM_ENTRY_NATIVE PLAN_ENTRY_NATIVE INIT_ENTRY_NATIVE
            ENTRY_CATALOG ROUTE_HANDOFF)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE C3_CIS_RE_SCHED_${feature}=1)
    endforeach()
endif()

if(C3_SAMPLE_SCHED_ALARM_PROBE)
    target_sources(${COMPONENT_LIB} PRIVATE "alarm_probe.c")
endif()
if(C3_SAMPLE_ACL_HOOK_TRACE)
    target_sources(${COMPONENT_LIB} PRIVATE "${scheduler}/c3_acl_trace.c")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE CONFIG_C3_CIS_RE_ACL_TRACE=1)
    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=r_lld_con_evt_start_cbk_eco"
        "-Wl,--wrap=r_lld_con_frm_cbk"
        "-Wl,--wrap=r_lld_con_tx_prog"
        "-Wl,--wrap=r_lld_con_rx"
        "-Wl,--wrap=r_rwip_timer_hus_set"
        "-Wl,--wrap=r_sch_arb_insert"
        "-Wl,--wrap=r_sch_prog_rx_isr"
        "-Wl,--wrap=r_sch_prog_tx_isr"
        "-Wl,--wrap=r_sch_prog_skip_isr"
        "-Wl,--wrap=r_sch_prog_end_isr_hack")
endif()
if(C3_SAMPLE_ACL_PROGRAM_TRACE)
    if(NOT C3_SAMPLE_ACL_HOOK_TRACE)
        message(FATAL_ERROR "Programmer tracing requires C3_SAMPLE_ACL_HOOK_TRACE")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE CONFIG_C3_CIS_RE_PROGRAM_TRACE=1)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_sch_prog_push")
endif()
if((C3_SAMPLE_SCHED_ACL_TABLE_COPY OR C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER) AND
   NOT C3_SAMPLE_ACL_HOOK_TRACE)
    message(FATAL_ERROR "ACL route publication probes require C3_SAMPLE_ACL_HOOK_TRACE")
endif()
if(NOT C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT AND (C3_SAMPLE_SCHED_ALARM_PROBE OR C3_SAMPLE_SCHED_HS_ROUTE))
    target_sources(${COMPONENT_LIB} PRIVATE "${scheduler}/schedulers/global_mode_b/c3_sched_alarm.c")
endif()
if(NOT C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT AND (C3_SAMPLE_SCHED_HUS_ROUTE OR C3_SAMPLE_SCHED_ADV_ROUTE OR C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER))
    target_sources(${COMPONENT_LIB} PRIVATE "${scheduler}/schedulers/global_mode_b/c3_iso_arbiter_shadow.c"
        "${scheduler}/schedulers/common/c3_iso_scheduler.c" "${scheduler}/schedulers/global_mode_b/c3_sched_native_event.c")
endif()
if(C3_SAMPLE_SCHED_HOOK_GUARD AND NOT (C3_SAMPLE_SCHED_HS_ROUTE AND C3_SAMPLE_SCHED_HUS_ROUTE))
    message(FATAL_ERROR "Hook guard requires both timer probes")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_SAMPLE_SCHED_HOOK_GUARD=$<BOOL:${C3_SAMPLE_SCHED_HOOK_GUARD}>
    C3_SAMPLE_SCHED_HUS_ROUTE=$<BOOL:${C3_SAMPLE_SCHED_HUS_ROUTE}>
    C3_SAMPLE_SCHED_HS_ROUTE=$<BOOL:${C3_SAMPLE_SCHED_HS_ROUTE}>
    C3_SAMPLE_SCHED_ADV_STOCK=$<BOOL:${C3_SAMPLE_SCHED_ADV_STOCK}>
    C3_SAMPLE_SCHED_ADV_ROUTE=$<BOOL:${C3_SAMPLE_SCHED_ADV_ROUTE}>
    C3_SAMPLE_SCHED_CHANGED_ROUTE=$<BOOL:${C3_SAMPLE_SCHED_CHANGED_ROUTE}>
    C3_SAMPLE_SCHED_TABLE_SWAP=$<BOOL:${C3_SAMPLE_SCHED_TABLE_SWAP}>
    C3_SAMPLE_SCHED_ALARM_PROBE=$<BOOL:${C3_SAMPLE_SCHED_ALARM_PROBE}>
    C3_SAMPLE_ACL_HOOK_TRACE=$<BOOL:${C3_SAMPLE_ACL_HOOK_TRACE}>
    C3_SAMPLE_SCHED_ACL_TABLE_COPY=$<BOOL:${C3_SAMPLE_SCHED_ACL_TABLE_COPY}>
    C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER=$<BOOL:${C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER}>
)
