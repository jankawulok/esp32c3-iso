#pragma once
#include "c3_radio_jobs.h"
#if C3_CIS_RE_SPLIT_RESERVATIONS
bool c3_split_radio_reset(void);
bool c3_split_radio_insert(uintptr_t parent,const c3_radio_job_spec_t specs[7]);
bool c3_split_radio_running(uintptr_t parent);
bool c3_split_radio_active(uintptr_t parent,uintptr_t active);
/* Controller-serialized check before a deferred programmer submission. */
bool c3_split_radio_dispatch_matches(uintptr_t parent,unsigned slot,uint32_t token);
bool c3_split_radio_bind(uintptr_t parent,const c3_radio_jobs_t *pool);
#if C3_CIS_RE_ISO_SCHED_DISPATCH
#include "c3_radio_group.h"
/* Controller-serialized bootstrap, including non-prefix holes. Omitted jobs
 * have never reached either
 * native arbiter or programmer; account them only after group acquisition. */
unsigned c3_split_radio_first(uintptr_t parent);
bool c3_split_radio_omit_unsubmitted(uintptr_t parent,c3_radio_jobs_t *,c3_radio_group_t *);
/* One-shot receipt for zero calls, or a separately proven ROM late rejection. */
bool c3_split_radio_take_retry(uintptr_t parent);
#endif
bool c3_split_radio_retire(uintptr_t parent,uint32_t token);
bool c3_split_radio_retired(uintptr_t parent);
void c3_split_radio_log(void);
#include "c3_coex_calendar.h"
/* Normal-task read-only capture; a snapshot is never ACL permission. */
bool c3_split_radio_calendar_snapshot(c3_coex_calendar_snapshot_t *);
#if C3_CIS_RE_SPLIT_CANCEL_COPIES
#include "c3_radio_group.h"
void c3_split_radio_accept(uint32_t event,uint16_t counter,uint32_t anchor_coarse,
    uint32_t anchor_fine,uint8_t bis,uint8_t copy);
bool c3_split_radio_cancel(uintptr_t parent,uint32_t token,
    c3_radio_jobs_t *pool,c3_radio_group_t *group);
#endif
#endif
