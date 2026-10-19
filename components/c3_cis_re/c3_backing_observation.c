#include "c3_backing_observation.h"
#include <stddef.h>
static bool overlaps(uintptr_t a,uintptr_t b)
{ return a<b+C3_RX_RECORD_BYTES && b<a+C3_RX_RECORD_BYTES; }
static bool record_address(uintptr_t p)
{ return p>=0x3fc80000u && p<=0x3fce0000u-C3_RX_RECORD_BYTES && !(p&1u); }
bool c3_backing_observation_validate(const c3_backing_observation_t *s,uint16_t handle,
    const uint8_t *activities,unsigned jobs,uint16_t *out)
{
    if(!s || !activities || !out || !jobs || jobs>7u || s->count!=jobs ||
       !c3_coex_probe_same_acl(&s->before,&s->after,handle) ||
       !record_address(s->before.record) || !record_address(s->source) ||
       (s->source_identity&31u) || overlaps(s->source,s->before.record))return false;
    c3_coex_backing_plan_t before,after;
    if(c3_coex_backing_ordered(&s->before,handle,activities,jobs,&before)!=C3_COEX_PLAN_OK ||
       c3_coex_backing_ordered(&s->after,handle,activities,jobs,&after)!=C3_COEX_PLAN_OK)return false;
    uint16_t mask;
    if(!c3_rx_record_targets_validate(s->source,s->before.count,s->targets,jobs,&mask) ||
       mask!=before.mask || mask!=after.mask)return false;
    for(unsigned i=0;i<jobs;++i)
        if(s->targets[i].activity!=activities[i] ||
           overlaps(s->targets[i].address,s->before.record))return false;
    *out=mask;return true;
}
bool c3_backing_observation_same(const c3_backing_observation_t *a,
    const c3_backing_observation_t *b,uint16_t handle,const uint8_t *activities,unsigned jobs)
{
    uint16_t am,bm;
    if(!c3_backing_observation_validate(a,handle,activities,jobs,&am) ||
       !c3_backing_observation_validate(b,handle,activities,jobs,&bm) || am!=bm ||
       !c3_coex_probe_same_acl(&a->after,&b->before,handle) || a->source!=b->source ||
       a->source_identity!=b->source_identity)return false;
    for(unsigned i=0;i<jobs;++i)
        if(a->targets[i].address!=b->targets[i].address ||
           a->targets[i].native_identity!=b->targets[i].native_identity)return false;
    return true;
}
