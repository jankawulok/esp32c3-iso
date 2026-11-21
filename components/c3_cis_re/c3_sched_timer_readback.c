#include "c3_sched_rt.h"
#include "c3_sched_timer_readback.h"
#include <stddef.h>
#if defined(ESP_PLATFORM) && C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE
#include "esp_attr.h"
#define TIMER_READBACK_IRAM IRAM_ATTR
#else
#define TIMER_READBACK_IRAM C3_SCHED_RT
#endif
static TIMER_READBACK_IRAM bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
TIMER_READBACK_IRAM bool  c3_sched_timer_readback_matches(const c3_sched_timer_readback_t *r,c3_iso_timer_target_t t)
{
 if(!r||!r->complete||!r->stable)return false;
 if(t.coarse==UINT32_MAX)return t.fine==0&&!(r->control&0x800u)&&r->sleep_coarse==UINT32_MAX;
 return t.coarse<=0x0fffffffu&&t.fine<625&&(r->control&0x800u)&&
        r->sleep_coarse==t.coarse&&r->coarse==t.coarse&&r->fine_raw==624u-t.fine;
}
static C3_SCHED_RT bool  disabled(const c3_sched_timer_readback_t *r)
{return c3_sched_timer_readback_matches(r,(c3_iso_timer_target_t){UINT32_MAX,0});}
C3_SCHED_RT bool  c3_sched_timer_transfer_begin_readback(c3_sched_timer_owner_t *s,c3_timer_owner_t to,
 const c3_sched_timer_quiescence_t *q,const c3_sched_timer_readback_t *r,c3_sched_timer_ticket_t *out)
{
 if(!s||!q||!r||!out||overlap(s,sizeof *s,q,sizeof *q)||overlap(s,sizeof *s,r,sizeof *r)||
    overlap(out,sizeof *out,q,sizeof *q)||overlap(out,sizeof *out,r,sizeof *r)||!disabled(r))return false;
 c3_sched_timer_quiescence_t checked=*q;
 checked.timer_disabled=true;checked.sleep_mirror_disabled=true;
 return c3_sched_timer_transfer_begin(s,to,&checked,out);
}
C3_SCHED_RT bool  c3_sched_timer_transfer_complete_readback(c3_sched_timer_owner_t *s,c3_sched_timer_ticket_t t,
 const c3_sched_timer_quiescence_t *q,const c3_sched_timer_readback_t *r,bool routes)
{
 if(!s||!q||!r||overlap(s,sizeof *s,q,sizeof *q)||overlap(s,sizeof *s,r,sizeof *r)||!disabled(r))return false;
 c3_sched_timer_quiescence_t checked=*q;
 checked.timer_disabled=true;checked.sleep_mirror_disabled=true;
 return c3_sched_timer_transfer_complete(s,t,&checked,routes);
}
TIMER_READBACK_IRAM bool  c3_sched_timer_readback_pair(const c3_sched_timer_readback_t *a,
 const c3_sched_timer_readback_t *b,c3_sched_timer_readback_t *out)
{
 if(!a||!b||!out||!a->complete||!b->complete||
    overlap(a,sizeof *a,out,sizeof *out)||overlap(b,sizeof *b,out,sizeof *out)||
    a->sleep_coarse!=b->sleep_coarse||a->control!=b->control||
    a->coarse!=b->coarse||a->fine_raw!=b->fine_raw)return false;
 c3_sched_timer_readback_t r=*b;r.stable=true;*out=r;return true;
}
