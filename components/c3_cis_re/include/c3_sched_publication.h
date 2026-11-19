#pragma once
#include "c3_sched_engine.h"
/* Original ROM init calls list_init at root+0 and root+12. list_init clears
 * head+0/tail+4; root+8 is the active pointer. These are byte snapshots only. */
#define C3_SCHED_PUBLICATION_ROOT_BYTES 20u
typedef struct {c3_sched_key_t key;uintptr_t cookie;uint8_t raw[36];} c3_sched_publication_source_t;
typedef struct {c3_sched_key_t key;uintptr_t cookie;uint8_t before[36],after[36];} c3_sched_publication_node_t;
typedef struct {
 uint32_t generation,revision,hs_epoch,hus_epoch;
 uint8_t before[20],after[20],count;
 c3_sched_publication_node_t nodes[C3_ISO_SCHED_CAPACITY];
} c3_sched_publication_plan_t;
/* Capture inputs must be source-lifetime protected, stable and complete for
 * CURRENT arbiter owners. Old native root identity/previous publication must be
 * independently authenticated by the caller; these bytes cannot prove it.
 * Planner writes staging scratch only (may change on failure). It preserves all
 * producer bytes except verified node+0 links and +4/+8/+16/+20/+22 geometry. */
bool c3_sched_publication_build(const c3_sched_engine_t *,const uint8_t roots[20],
 const c3_sched_publication_source_t *,unsigned count,c3_sched_publication_plan_t *);
/* Strict plan/model validation; no native reads. */
bool c3_sched_publication_valid(const c3_sched_engine_t *,const c3_sched_publication_plan_t *);
typedef struct {
 void *context;
 bool (*read)(void *,uint8_t roots[20],c3_sched_publication_source_t *,unsigned capacity,unsigned *count);
 bool (*write)(void *,const c3_sched_publication_plan_t *);
} c3_sched_publication_driver_t;
typedef struct {
 c3_sched_publication_plan_t plan;
 c3_sched_publication_source_t sources[C3_ISO_SCHED_CAPACITY];
 uint8_t roots[20],expected[20];
 uint32_t generation,commits;
 bool initialized,busy,uncertain;
} c3_sched_publication_t;
/* Initialize only when native roots AND component arbiter/calendar are empty.
 * Does not infer timer ownership, native quiescence or source lifetime. */
bool c3_sched_publication_init(c3_sched_publication_t *,const c3_sched_engine_t *,const uint8_t roots[20]);
/* Serialized sync: compare cached previous roots, build, write and independently
 * read back complete roots/node prefixes. Unknown partial writes fault owner;
 * no rollback, fallback to a second arbiter, or backing release. */
bool c3_sched_publication_sync(c3_sched_publication_t *,c3_sched_engine_t *,const c3_sched_publication_driver_t *);
