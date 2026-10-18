#pragma once
#include "c3_radio_jobs.h"
#if C3_CIS_RE_SPLIT_RESERVATIONS
bool c3_split_radio_reset(void);
bool c3_split_radio_insert(uintptr_t parent,const c3_radio_job_spec_t specs[7]);
bool c3_split_radio_running(uintptr_t parent);
bool c3_split_radio_active(uintptr_t parent,uintptr_t active);
bool c3_split_radio_bind(uintptr_t parent,const c3_radio_jobs_t *pool);
bool c3_split_radio_retire(uintptr_t parent,uint32_t token);
bool c3_split_radio_retired(uintptr_t parent);
void c3_split_radio_log(void);
#endif
