#include "c3_sched_rt.h"
#include "c3_sched_entry.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif
static C3_SCHED_RT bool same(c3_sched_dispatch_ticket_t a,c3_sched_dispatch_ticket_t b)
{return a.generation==b.generation&&a.hs_epoch==b.hs_epoch&&a.hus_epoch==b.hus_epoch;}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
bool c3_sched_entry_box_arm(c3_sched_entry_box_t *b,c3_sched_dispatch_ticket_t t)
{
 if(!b||b->armed||b->fault||b->pending||b->unexpected||!t.generation||!t.hs_epoch||!t.hus_epoch)return false;
 b->ticket=t;b->armed=1;return true;
}
bool c3_sched_entry_box_disarm(c3_sched_entry_box_t *b,c3_sched_dispatch_ticket_t t)
{
 if(!b||b->armed!=1||b->fault||b->pending||b->unexpected||!same(t,b->ticket))return false;
 b->armed=0;return true;
}
bool IRAM_ATTR c3_sched_entry_box_post(c3_sched_entry_box_t *b,uint32_t bits)
{
 if(!b||!bits||(bits&~C3_DISPATCH_ALL))return false;
 b->pending|=bits;
 if(b->armed!=1||b->fault) {b->unexpected|=bits;b->fault=1;return false;}
 return true;
}
C3_SCHED_RT bool c3_sched_entry_box_take(c3_sched_entry_box_t *b,c3_sched_dispatch_ticket_t t,uint32_t *out)
{
 if(!b||!out||overlap(b,sizeof *b,out,sizeof *out)||b->armed!=1||b->fault||
    !same(t,b->ticket)||(b->pending&~C3_DISPATCH_ALL))return false;
 uint32_t bits=b->pending;b->pending=0;*out=bits;return true;
}
C3_SCHED_RT bool c3_sched_entry_box_fail(c3_sched_entry_box_t *b,c3_sched_dispatch_ticket_t t,uint32_t bits)
{
 if(!b||!bits||(bits&~C3_DISPATCH_ALL))return false;
 b->pending|=bits;b->fault=1;
 if(!same(t,b->ticket)||b->armed!=1)b->unexpected|=bits;
 return true;
}
