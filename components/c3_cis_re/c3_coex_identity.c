#include "c3_coex_identity.h"
#include <stddef.h>

c3_coex_plan_result_t c3_coex_backing_plan(const c3_coex_identity_t *s,
    uint16_t handle, unsigned jobs, c3_coex_backing_plan_t *out)
{
    if (!s || !out || !jobs || jobs > 7u) return C3_COEX_PLAN_ARGUMENT;
    if (s->count > 10u || handle >= s->count ||
        s->flags != (C3_COEX_ID_MANAGER | C3_COEX_ID_LINK | C3_COEX_ID_RECORD) ||
        s->link_mask != (uint16_t)(1u << handle) || s->link_id != handle ||
        /* con_start+0x2d6..0x314 validates ID<32 and stores0x0800|ID at+2.
         * Accept that exact ACL binding, not an invented low-byte mask. */
        s->record_id != (uint16_t)(0x0800u | handle) ||
        !s->states[handle] || !s->manager || !s->link_env || !s->record)
        return C3_COEX_PLAN_IDENTITY;
    /* Current reconstructed constructor writes template0 before scheduling.
     * Never propose coexistence backing if that template IS the ACL record. */
    if (!handle) return C3_COEX_PLAN_TEMPLATE;
    c3_coex_backing_plan_t plan = {0};
    for (unsigned id = 1u; id < s->count && plan.count < jobs; ++id) {
        /* Allocator evidence: only raw manager state0 is free. Treat every
         * other value as busy without assigning undocumented state names. */
        if (s->states[id] || (s->link_mask & (1u << id))) continue;
        plan.activity[plan.count++] = (uint8_t)id;
        plan.mask |= (uint16_t)(1u << id);
    }
    if (plan.count != jobs) return C3_COEX_PLAN_CAPACITY;
    *out = plan;
    return C3_COEX_PLAN_OK;
}

c3_coex_plan_result_t c3_coex_backing_ordered(const c3_coex_identity_t *s,
    uint16_t handle,const uint8_t *activities,unsigned jobs,c3_coex_backing_plan_t *out)
{
    if(!activities || !out)return C3_COEX_PLAN_ARGUMENT;
    c3_coex_backing_plan_t available;
    c3_coex_plan_result_t rc=c3_coex_backing_plan(s,handle,jobs,&available);
    if(rc!=C3_COEX_PLAN_OK)return rc;
    c3_coex_backing_plan_t ordered={0};
    for(unsigned job=0;job<jobs;++job) {
        unsigned id=activities[job];
        if(!id || id>=s->count || s->states[id] ||
           (s->link_mask&(1u<<id)) || (ordered.mask&(1u<<id)))return C3_COEX_PLAN_MAP;
        ordered.activity[job]=(uint8_t)id;
        ordered.mask|=(uint16_t)(1u<<id);
        ++ordered.count;
    }
    *out=ordered;
    return C3_COEX_PLAN_OK;
}

bool c3_coex_freeze_candidate(const c3_coex_identity_t *s, uint16_t handle)
{
    c3_coex_backing_plan_t plan;
    if (c3_coex_backing_plan(s,handle,7u,&plan) != C3_COEX_PLAN_OK ||
        s->states[0] != 6u || s->states[handle] != 9u) return false;
    for (unsigned i=1u;i<s->count;++i)
        if (i!=handle && s->states[i]) return false;
    return true;
}

bool c3_coex_same_acl(const c3_coex_identity_t *a,
    const c3_coex_identity_t *b,uint16_t handle)
{
    return a && b && c3_coex_freeze_candidate(a,handle) &&
        c3_coex_freeze_candidate(b,handle) && a->count==b->count &&
        a->manager==b->manager && a->link_env==b->link_env &&
        a->record==b->record && a->access_address==b->access_address &&
        a->crc_init==b->crc_init;
}

bool c3_coex_probe_candidate(const c3_coex_identity_t *s,uint16_t handle)
{
    if(!s)return false;
    if(s->states[0]==6u)return c3_coex_freeze_candidate(s,handle);
    if(s->states[0]!=0u)return false;
    /* Predicate reuse on a COMPONENT COPY, never a native state write. */
    c3_coex_identity_t copy=*s;copy.states[0]=6u;
    return c3_coex_freeze_candidate(&copy,handle);
}
bool c3_coex_probe_same_acl(const c3_coex_identity_t *a,const c3_coex_identity_t *b,uint16_t handle)
{
    return c3_coex_probe_candidate(a,handle) && c3_coex_probe_candidate(b,handle) &&
        a->states[0]==b->states[0] && a->count==b->count && a->manager==b->manager &&
        a->link_env==b->link_env && a->record==b->record &&
        a->access_address==b->access_address && a->crc_init==b->crc_init;
}
