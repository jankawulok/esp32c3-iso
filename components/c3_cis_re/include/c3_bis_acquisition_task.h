#pragma once
#include "c3_bis_acquisition_drain.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
/* Fixed resident task. Zero initialize, start from one serialized task caller.
 * All referenced storage remains alive; no delete/rebind while task exists.
 * Same20ms cadence/2048 depth as baseline. Optional tick is task-side metrics.
 * Failed drain retains storage and suspends task; reset/analyze before reuse. */
typedef struct {
    StaticTask_t tcb;
    StackType_t stack[2048];
    TaskHandle_t handle;
    bool scan_started;
    c3_bis_acquisition_drain_t *drain;
    c3_bis_acquisition_observers_t observers;
    void *context;
    void (*tick)(void *);
    atomic_bool failed;
} c3_bis_acquisition_task_t;
bool c3_bis_acquisition_task_start(c3_bis_acquisition_task_t *,
    c3_bis_acquisition_drain_t *,const c3_bis_acquisition_observers_t *,
    void *context,void (*tick)(void *));

/* Task-only acquisition startup: starts/reuses resident drain, enables
 * acquisition and starts existing passive1M scan policy. NimBLE status return.
 * One serialized caller; reset scan_started only after the owner has confirmed
 * prior scan/PA release, as part of existing rearm/recovery. */
int c3_bis_acquisition_start(c3_bis_acquisition_task_t *,
    c3_bis_acquisition_drain_t *,const c3_bis_acquisition_observers_t *,
    void *context,void (*tick)(void *),uint8_t own_addr_type,bool duplicates);
