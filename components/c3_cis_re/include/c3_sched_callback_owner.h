#pragma once
#include "c3_sched_engine.h"
#include "c3_sched_callback_native.h"
/* Serialized component-owner check during an engine driver invocation only.
 * Independently supplied owner epochs must match; exact callback identity,
 * retained submission, current modeled ownership/geometry and copied native operands
 * must agree. Rejects planner domain (separate lifecycle).
 * No native dereference/call, mutation or allocation. This proves only component
 * ownership plus snapshot agreement, NOT native lifetime/backing, entry, awake
 * state, ISR suitability or permission to invoke. Snapshot capture and producer
 * identity remain the caller's responsibility. Serialized access required;
 * optional RT placement alone is not ISR qualification. */
bool c3_sched_callback_owner_matches(const c3_sched_engine_t *,
 uint32_t hs_epoch,uint32_t hus_epoch,const c3_sched_callback_request_t *,
 const void *stable_prefix,size_t);

/* ACL composition: also require ACL family and agreement with a separately
 * captured native ACL source. Same serialization and external-lifetime limits;
 * this is not the native invocation gate's complete verify_context callback. */
#include "c3_sched_acl_source.h"
bool c3_sched_callback_acl_matches(const c3_sched_engine_t *,
 uint32_t hs_epoch,uint32_t hus_epoch,const c3_acl_timing_snapshot_t *,
 uint32_t lifecycle_epoch,const c3_sched_callback_request_t *,const void *,size_t);
