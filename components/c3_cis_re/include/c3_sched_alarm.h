#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define C3_SCHED_ALARM_CAPACITY 8u
/* Component records, NOT native layout. Serialized task/offline core only. */
typedef struct {uint32_t id,coarse,callback_raw;uintptr_t cookie;} c3_sched_alarm_node_t;
typedef struct {
 c3_sched_alarm_node_t pending[C3_SCHED_ALARM_CAPACITY],callback;
 uint32_t generation,revision,last_id;
 uint8_t count;bool callback_live;
} c3_sched_alarm_t;
typedef struct {uint32_t next_raw,coarse,callback_raw;} c3_sched_alarm_prefix_t;
bool c3_sched_alarm_decode(const void *,size_t,c3_sched_alarm_prefix_t *);
/* Init fresh/quiescent storage only, never a reset of held callback ownership. */
bool c3_sched_alarm_init(c3_sched_alarm_t *,uint32_t generation);
/* Raw native clamp: set uses threshold500 HUS; prog uses400. Output coarse only.
 * No fine-time preparation setter is used; these alarms use the HS service. */
bool c3_sched_alarm_clamp(uint32_t requested,uint32_t now_coarse,uint32_t now_fine,
 bool programming,uint32_t *);
/* Admission copies identity; null callback refuses (native due path asserts).
 * Queued duplicate cookie refuses. Popped callback may reinsert same cookie as
 * a separate id. Equal deadlines insert newest first. False preserves state/out. */
bool c3_sched_alarm_set(c3_sched_alarm_t *,uintptr_t cookie,uint32_t coarse,
 uint32_t callback_raw,uint32_t now_coarse,uint32_t now_fine,uint32_t *id,bool *rearm);
/* raw_status0 removed,2 absent; head removal rearms only if a head remains.
 * Clearing last native alarm does not itself disable the timer. Null cookie
 * refuses: native null/empty-list behavior is outside this component contract. */
bool c3_sched_alarm_clear(c3_sched_alarm_t *,uintptr_t cookie,uint8_t *raw_status,bool *rearm);
/* Pop before callback. Caller supplies fresh time for EVERY dispatch iteration.
 * No callback invoked. Complete retains successor of same cookie. */
bool c3_sched_alarm_take(c3_sched_alarm_t *,uint32_t now_coarse,c3_sched_alarm_node_t *);
bool c3_sched_alarm_complete(c3_sched_alarm_t *,uint32_t generation,uint32_t id);
/* Apply native prog clamp to head and emit coarse target; empty emits ffffffff.
 * No MMIO/native calls. May preserve native head shift across following entries;
 * does not silently sort the list after changing head time. */
bool c3_sched_alarm_program(c3_sched_alarm_t *,uint32_t now_coarse,uint32_t now_fine,uint32_t *target);

/* Private consistency check; not native ownership permission. */
bool c3_sched_alarm_valid(const c3_sched_alarm_t *);
