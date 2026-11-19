option(C3_SAMPLE_SCHED_ALARM_PROBE "Exercise the custom alarm model using GPTimer" OFF)
set(scheduler "${CMAKE_CURRENT_LIST_DIR}/../../../components/c3_cis_re")
idf_component_register(
    SRCS "main.c"
        "${scheduler}/c3_sched_routes.c"
        "${scheduler}/c3_sched_rt_clock.c"
        "${scheduler}/c3_sched_alarm_native.c"
        "${scheduler}/c3_sched_alarm_service.c"
        "${scheduler}/c3_sched_timer_native.c"
        "${scheduler}/c3_sched_timer_readback.c"
    PRIV_INCLUDE_DIRS "${scheduler}/include"
    PRIV_REQUIRES bt freertos log esp_driver_gptimer
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_CIS_RE_SCHED_ROUTE_SNAPSHOT=1
    C3_CIS_RE_SCHED_TIMER_MMIO_READBACK=1
)

if(C3_SAMPLE_SCHED_ALARM_PROBE)
    target_sources(${COMPONENT_LIB} PRIVATE "alarm_probe.c" "${scheduler}/c3_sched_alarm.c")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    C3_SAMPLE_SCHED_ALARM_PROBE=$<BOOL:${C3_SAMPLE_SCHED_ALARM_PROBE}>
)
