#pragma once
#include "c3_bis_plan.h"
/* Experimental one-event task API. Reusable only after verified clean release.
 * False may retain ownership; callers must stop on failure. */
bool c3_acl_bis_single_run(uint16_t handle,const c3_biginfo_t *,const c3_bis_plan_t *);
bool c3_acl_bis_single_retired(void);
/* Existing native end wrapper brackets the qualified queue pop, not a new ABI. */
unsigned c3_acl_bis_single_end_before(void);
void c3_acl_bis_single_end_after(unsigned ticket);
