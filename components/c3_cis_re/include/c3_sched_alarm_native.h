#pragma once
#include "c3_sched_alarm_service.h"
/* Preallocated immutable context for the independent HS/alarm timer owner.
 * Caller independently proves native route ownership, controller init/awake,
 * source lifetime and exclusive serialization; software epoch is not that proof.
 * read must be separately qualified; binding preflights current consistency. */
typedef struct {
 const c3_sched_timer_owner_t *owner;
 uint32_t epoch;
 void *read_context;
 bool (*read)(void *,c3_sched_alarm_readback_t *);
} c3_sched_alarm_native_t;
/* Default OFF via C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER. Task-only C3 ECO3+.
 * Resolves the installed modules+2d4 HS setter against SDK linker thunk before
 * binding and before each set/read; no fallback through a direct ROM address.
 * Coarse input is placed in raw a0, return registers ignored. No guessed native
 * C prototype, route installation, IRQ masking or automatic activation.
 * False preserves output. Returning from set is NOT programming confirmation. */
bool c3_sched_alarm_native_bind(const c3_sched_alarm_native_t *,c3_sched_alarm_service_t *);
/* Independent read-only experiment, default OFF under existing
 * C3_CIS_RE_SCHED_TIMER_MMIO_READBACK. Context ignored. Reads HS control400,
 * rwip_env+0 and compare600310e8 twice with I/O fences, no device writes. Requires
 * enabled controller/task/caller-owned DRAM output plus externally held awake/
 * exclusive-access proof. Equal samples remain advisory: echo/read semantics,
 * ABA, IRQ state, ISR/cache safety and actual handover are UNQUALIFIED. */
bool c3_sched_alarm_native_readback(void *,c3_sched_alarm_readback_t *);
