#include "c3_sched_rt.h"
#include "c3_sched_timer_owner.h"
#include <stddef.h>
static C3_SCHED_RT bool  owner_valid(c3_timer_owner_t o){return o==C3_TIMER_NATIVE||o==C3_TIMER_COMPONENT;}
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  quiet(const c3_sched_timer_quiescence_t *q,uint32_t epoch)
{return q&&q->epoch==epoch&&q->complete&&q->serialized&&q->producer_frozen&&
 q->timer_disabled&&q->sleep_mirror_disabled&&q->irq_quiescent&&q->callbacks_quiescent&&
 q->programmer_empty&&q->calendar_empty;}
static C3_SCHED_RT bool  ticket_matches(const c3_sched_timer_owner_t *s,c3_sched_timer_ticket_t t)
{return s&&s->transferring&&!s->uncertain&&s->epoch==t.epoch&&s->ticket==t.ticket&&
 s->owner==t.from&&s->next==t.to;}
C3_SCHED_RT bool  c3_sched_timer_owner_init(c3_sched_timer_owner_t *s,uint32_t epoch,c3_timer_owner_t o)
{if(!s||!epoch||!owner_valid(o))return false;*s=(c3_sched_timer_owner_t){.epoch=epoch,.owner=o};return true;}
C3_SCHED_RT bool  c3_sched_timer_transfer_begin(c3_sched_timer_owner_t *s,c3_timer_owner_t to,
 const c3_sched_timer_quiescence_t *q,c3_sched_timer_ticket_t *out)
{
 if(!s||!out||!q||overlap(s,sizeof *s,out,sizeof *out)||overlap(s,sizeof *s,q,sizeof *q)||
    overlap(out,sizeof *out,q,sizeof *q)||!s->epoch||!owner_valid(s->owner)||!owner_valid(to)||
    to==s->owner||s->transferring||s->uncertain||s->ticket==UINT32_MAX||
    s->epoch==UINT32_MAX||!quiet(q,s->epoch))return false;
 c3_sched_timer_ticket_t t={s->epoch,s->ticket+1,s->owner,to};
 s->ticket=t.ticket;s->next=to;s->transferring=true;*out=t;return true;
}
C3_SCHED_RT bool  c3_sched_timer_transfer_complete(c3_sched_timer_owner_t *s,c3_sched_timer_ticket_t t,
 const c3_sched_timer_quiescence_t *q,bool routes)
{
 if(!ticket_matches(s,t)||!q||overlap(s,sizeof *s,q,sizeof *q)||!routes||!quiet(q,t.epoch))return false;
 s->owner=s->next;s->next=0;s->transferring=false;++s->epoch;return true;
}
C3_SCHED_RT bool  c3_sched_timer_transfer_unknown(c3_sched_timer_owner_t *s,c3_sched_timer_ticket_t t)
{if(!ticket_matches(s,t))return false;s->uncertain=true;return true;}
C3_SCHED_RT bool  c3_sched_timer_owner_matches(const c3_sched_timer_owner_t *s,uint32_t epoch,c3_timer_owner_t o)
{return s&&epoch&&s->epoch==epoch&&owner_valid(o)&&s->owner==o&&!s->transferring&&!s->uncertain;}

static bool pair_buffers(const c3_sched_timer_owner_t *hs,const c3_sched_timer_owner_t *hus,
 const c3_sched_timer_quiescence_t proof[2],const c3_sched_timer_ticket_t tickets[2])
{
 if(!hs||!hus||!proof||!tickets||overlap(hs,sizeof *hs,hus,sizeof *hus))return false;
 const size_t proof_size=2*sizeof *proof,ticket_size=2*sizeof *tickets;
 return !overlap(hs,sizeof *hs,proof,proof_size)&&!overlap(hus,sizeof *hus,proof,proof_size)&&
  !overlap(hs,sizeof *hs,tickets,ticket_size)&&!overlap(hus,sizeof *hus,tickets,ticket_size)&&
  !overlap(proof,proof_size,tickets,ticket_size);
}
bool c3_sched_timer_pair_begin(c3_sched_timer_owner_t *hs,c3_sched_timer_owner_t *hus,
 c3_timer_owner_t to,const c3_sched_timer_quiescence_t proof[2],c3_sched_timer_ticket_t tickets[2])
{
 if(!pair_buffers(hs,hus,proof,tickets)||hs->owner!=hus->owner)return false;
 c3_sched_timer_owner_t staged_hs=*hs,staged_hus=*hus;
 c3_sched_timer_ticket_t staged_tickets[2];
 if(!c3_sched_timer_transfer_begin(&staged_hs,to,&proof[0],&staged_tickets[0])||
    !c3_sched_timer_transfer_begin(&staged_hus,to,&proof[1],&staged_tickets[1]))return false;
 *hs=staged_hs;
 *hus=staged_hus;
 tickets[0]=staged_tickets[0];
 tickets[1]=staged_tickets[1];
 return true;
}
bool c3_sched_timer_pair_complete(c3_sched_timer_owner_t *hs,c3_sched_timer_owner_t *hus,
 const c3_sched_timer_ticket_t tickets[2],const c3_sched_timer_quiescence_t proof[2],bool routes_verified)
{
 if(!pair_buffers(hs,hus,proof,tickets)||tickets[0].from!=tickets[1].from||
    tickets[0].to!=tickets[1].to)return false;
 c3_sched_timer_owner_t staged_hs=*hs,staged_hus=*hus;
 if(!c3_sched_timer_transfer_complete(&staged_hs,tickets[0],&proof[0],routes_verified)||
    !c3_sched_timer_transfer_complete(&staged_hus,tickets[1],&proof[1],routes_verified))return false;
 *hs=staged_hs;
 *hus=staged_hus;
 return true;
}
