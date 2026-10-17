#include "c3_handoff_idle.h"
bool c3_handoff_retained_scan_idle(const c3_handoff_idle_snapshot_t *s)
{
    if(!s || !s->count || s->count>10u || s->states[0]!=6u ||
       s->scan_env || s->arb_head || s->arb_active || s->arb_secondary ||
       s->consumer>=16u || s->producer>=16u || s->consumer!=s->producer ||
       s->valid_entries)return false;
    for(unsigned i=1;i<s->count;i++)if(s->states[i])return false;
    return true;
}
