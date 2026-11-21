#pragma once
#include "c3_sched_timer_service.h"
/* Context is caller-preallocated and immutable while bound. read is a separately
 * qualified serialized readback service; this component supplies no MMIO reader.
 * Native binding defaults OFF. No handover, route installation or IRQ masking.
 * Caller proves controller initialized, exclusive access and real component
 * ownership; the software owner object cannot establish those facts. */
typedef struct {
 const c3_sched_timer_owner_t *owner;
 uint32_t epoch;
 void *read_context;
 bool (*read)(void *,c3_sched_timer_readback_t *);
} c3_sched_timer_native_t;
/* Task-only. When enabled, verifies the installed setter matches the pinned SDK
 * linker thunk before exposing a service. Each set rechecks that route and
 * owner. Calls use verified raw a0/a1 register convention, not a guessed C ABI.
 * False preserves output; no fallback to MMIO or another setter. */
bool c3_sched_timer_native_bind(const c3_sched_timer_native_t *,c3_sched_timer_service_t *);
/* Separate default-OFF MMIO readback EXPERIMENT, usable before takeover.
 * Service-compatible callback; context ignored. Requires enabled controller,
 * normal task, caller-held awake/exclusive-access proof and caller-owned DRAM
 * output. Reads pinned operands twice; no writes, IRQ clear, retries or timer
 * calls. Register echo/read semantics and race coverage are UNQUALIFIED.
 * Equal samples are advisory only. Disabled/unstable/error preserves output. */
bool c3_sched_timer_native_readback(void *,c3_sched_timer_readback_t *);

/* Internal pinned MMIO sample. Caller holds an awake controller boundary. */
c3_sched_timer_readback_t c3_sched_timer_sample_operands(void);
