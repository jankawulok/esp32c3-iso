#pragma once
#include "c3_sched_alarm.h"
#include "c3_sched_timer_service.h"
/* HS timer operands, distinct from HUS: control mask400, rwip_env+0 and
 * compare600310e8. Supplied observations, not native memory layout. */
typedef struct {uint32_t sleep_coarse,control,coarse;bool complete,stable;} c3_sched_alarm_readback_t;
typedef struct {
 void *context;
 bool (*now)(void *,uint32_t *,uint32_t *);
 bool (*set)(void *,uint32_t coarse);
 bool (*read)(void *,c3_sched_alarm_readback_t *);
} c3_sched_alarm_service_t;
bool c3_sched_alarm_readback_matches(const c3_sched_alarm_readback_t *,uint32_t coarse);
bool c3_sched_alarm_readback_pair(const c3_sched_alarm_readback_t *,const c3_sched_alarm_readback_t *,c3_sched_alarm_readback_t *);
/* Task-side serialized HS command. Stage head clamp in caller-preallocated
 * disjoint workspace; commit model only after readback, fresh time and unchanged
 * original generation/revision. Any unconfirmed post-write outcome latches both
 * command and owner uncertain. No native binding or route installation here.
 * A confirmed command is not sleep/IRQ/RF qualification or handover proof. */
c3_sched_timer_command_result_t c3_sched_alarm_service_apply(c3_sched_alarm_t *,
 c3_sched_timer_owner_t *,uint32_t epoch,c3_sched_timer_command_t *,
 const c3_sched_alarm_service_t *,uint32_t *confirmed_coarse,c3_sched_alarm_t *workspace);
bool c3_sched_alarm_transfer_begin_readback(c3_sched_timer_owner_t *,c3_timer_owner_t,
 const c3_sched_timer_quiescence_t *,const c3_sched_alarm_readback_t *,c3_sched_timer_ticket_t *);
bool c3_sched_alarm_transfer_complete_readback(c3_sched_timer_owner_t *,c3_sched_timer_ticket_t,
 const c3_sched_timer_quiescence_t *,const c3_sched_alarm_readback_t *,bool routes_verified);
