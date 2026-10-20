#pragma once
#include "c3_bis_plan.h"
/* Experimental one-event task API. Reusable only after verified clean release.
 * False may retain ownership; callers must stop on failure. */
bool c3_acl_bis_single_run(uint16_t handle,const c3_biginfo_t *,const c3_bis_plan_t *);
bool c3_acl_bis_single_retired(void);
/* Existing native end wrapper brackets the qualified queue pop, not a new ABI. */
unsigned c3_acl_bis_single_end_before(void);
void c3_acl_bis_single_end_after(unsigned ticket);

/* Task-only borrowed payload. Missing opportunity has length0. Consumer must
 * copy immediately and return false to request a clean stop. Diagnostic only. */
typedef bool (*c3_acl_bis_sink_t)(const uint8_t *,unsigned,uint16_t,void *);
bool c3_acl_bis_stream_run(uint16_t,const c3_biginfo_t *,const c3_bis_plan_t *,
    unsigned seconds,c3_acl_bis_sink_t,void *);

/* Read-only error-IRQ observation into caller-owned persistent storage.
 * Component record format, not a native ABI; no ownership permission granted. */
void c3_acl_bis_fault_observation(volatile uint32_t out[24]);

/* Ordered diagnostic observations: kinds 1/2 ACL start, 3/4 ACL frame,
 * 5 BIS push, 6 BIS frame, 7 deadline, 8/9 queue retirement wrapper. */
void c3_acl_bis_transition(unsigned kind, uintptr_t arg0, uintptr_t arg1);
void c3_acl_bis_transition_drain(void);

/* Read-only native boundary pairing; never a queue-retirement receipt. */
void c3_acl_bis_budget_start(uintptr_t env);
void c3_acl_bis_budget_frame(uintptr_t coarse,uintptr_t token,uintptr_t status);
void c3_acl_bis_budget_prepared(uintptr_t env);
/* Sole consumer is the existing probe logger task. */
void c3_acl_bis_progress_drain(void);
