#pragma once
#include "c3_sched_dispatch.h"
#include "c3_sched_rt_clock.h"
typedef enum {
 C3_SCHED_KICK_REFUSED=0,C3_SCHED_KICK_SKIP_PENDING,
 C3_SCHED_KICK_COMPLETED,C3_SCHED_KICK_UNCERTAIN
} c3_sched_kick_result_t;
/* Pure classification of two raw byte-getter results. Does not authenticate
 * their origin/scope, call native code, clear a flag or acknowledge completion.
 * COMPLETED here means stable zero observations only; no dispatch is changed. */
c3_sched_kick_result_t c3_sched_kick_observation(uint32_t before,uint32_t after);
/* Default OFF. ISR/MIE-clear native getter polling candidate. Exact prepared
 * clock owners/ticket and current pending serial must match this engine; getter
 * must be in IRAM. Stable zero can complete the component barrier. Any stable
 * nonzero returns SKIP_PENDING without calling updater/skip or changing state.
 * Unexpected values/context change latch component uncertainty and retain the
 * barrier. Native flag is NEVER written; no radio descriptor is retired here.
 * Caller separately qualifies native entry/awake/lifetime and queue scope.
 * No route installation, automatic caller, task fallback, allocation or logs. */
c3_sched_kick_result_t c3_sched_kick_native_poll(c3_sched_dispatch_t *,c3_sched_engine_t *,
 c3_sched_dispatch_ticket_t,uint32_t serial,const c3_sched_rt_clock_t *);
#include "c3_sched_finish_native.h"
/* Separate default-OFF full service: known nonempty leased queue + state6,
 * qualified capture, updater(0), owned bounded skip with per-entry receipts,
 * then fresh stable getter poll before acknowledging the same barrier. No
 * stock skip call or descriptor-field writes. Any ambiguity retains barrier. */
c3_sched_kick_result_t c3_sched_kick_native_service(c3_sched_dispatch_t *,c3_sched_engine_t *,
 c3_sched_dispatch_ticket_t,uint32_t serial,const c3_sched_rt_clock_t *,
 c3_sched_finish_t *,const c3_sched_finish_native_io_t *);
