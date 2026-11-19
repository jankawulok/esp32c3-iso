#pragma once
#include "c3_sched_engine.h"
#define C3_SCHED_AUX_NODES (C3_SCHED_ALARM_CAPACITY+C3_SCHED_PLAN_CAPACITY)
typedef enum {C3_AUX_ALARM=1,C3_AUX_PLAN} c3_sched_aux_kind_t;
/* Captured regions, not a native layout: two list roots8 each, slice env96,
 * slice result8, standalone time-MSB byte and conflict-pointer word. */
typedef struct {uint8_t alarm[8],plan[8],slice[96],params[8],msb;uint32_t conflict;} c3_sched_aux_image_t;
typedef struct {c3_sched_aux_kind_t kind;uint32_t id;uintptr_t cookie;uint8_t raw[28];} c3_sched_aux_source_t;
typedef struct {c3_sched_aux_source_t source;uint8_t after[28];} c3_sched_aux_node_t;
typedef struct {
 c3_sched_aux_image_t before,after;
 c3_sched_aux_node_t nodes[C3_SCHED_AUX_NODES];
 uint32_t generation,alarm_revision,plan_revision,slice_revision,hs_epoch,hus_epoch;
 uint8_t count;
} c3_sched_aux_plan_t;
/* Preallocated staging output may change on failure. Source lifetimes and old
 * roots must independently be authenticated. New desired_conflict is zero or
 * the current query's registered planner cookie. An unchanged cached raw pointer
 * may be preserved after native removal; that opaque value grants NO lifetime,
 * dereference, callback or backing-reuse permission. Native write still requires
 * the full exact before image. No new unregistered pointer may be introduced. */
bool c3_sched_aux_build(const c3_sched_engine_t *,const c3_sched_aux_image_t *,
 const c3_sched_aux_source_t *,unsigned count,uintptr_t desired_conflict,c3_sched_aux_plan_t *);
bool c3_sched_aux_valid(const c3_sched_engine_t *,const c3_sched_aux_plan_t *);
typedef struct {
 void *context;
 bool (*read)(void *,c3_sched_aux_image_t *,c3_sched_aux_source_t *,unsigned capacity,unsigned *count);
 bool (*write)(void *,const c3_sched_aux_plan_t *);
} c3_sched_aux_driver_t;
typedef struct {
 c3_sched_aux_plan_t plan;
 c3_sched_aux_image_t image;
 c3_sched_aux_source_t sources[C3_SCHED_AUX_NODES];
 c3_sched_aux_image_t expected;
 uintptr_t conflict;
 uint32_t generation,commits;
 bool initialized,busy,uncertain;
} c3_sched_aux_publication_t;
/* Fresh/empty engine only. Import protected initial native slice/MSB state so
 * opaque bytes and native limits survive takeover; never resets held records. */
bool c3_sched_aux_import_empty(c3_sched_engine_t *,const c3_sched_aux_image_t *);
bool c3_sched_aux_init(c3_sched_aux_publication_t *,const c3_sched_engine_t *,const c3_sched_aux_image_t *);
bool c3_sched_aux_sync(c3_sched_aux_publication_t *,c3_sched_engine_t *,const c3_sched_aux_driver_t *);
