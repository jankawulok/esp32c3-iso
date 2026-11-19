#include "c3_sched_entry.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_sched_dispatch_ticket_t ticket={1,2,3};
static void lifecycle(void)
{
 c3_sched_entry_box_t b={0},saved;uint32_t bits=0x55;
 assert(c3_sched_entry_box_arm(&b,ticket));saved=b;
 assert(!c3_sched_entry_box_arm(&b,ticket)&&!memcmp(&b,&saved,sizeof b));
 c3_sched_dispatch_ticket_t stale=ticket;stale.hs_epoch++;
 assert(!c3_sched_entry_box_take(&b,stale,&bits)&&bits==0x55&&!memcmp(&b,&saved,sizeof b));
 assert(!c3_sched_entry_box_take(&b,ticket,(uint32_t *)&b)&&!memcmp(&b,&saved,sizeof b));
 assert(!c3_sched_entry_box_post(&b,0)&&!c3_sched_entry_box_post(&b,8)&&!memcmp(&b,&saved,sizeof b));
 assert(c3_sched_entry_box_post(&b,C3_DISPATCH_HS|C3_DISPATCH_SW));
 assert(!c3_sched_entry_box_disarm(&b,ticket));
 assert(c3_sched_entry_box_take(&b,ticket,&bits)&&bits==5&&!b.pending);
 assert(c3_sched_entry_box_take(&b,ticket,&bits)&&!bits);
 assert(c3_sched_entry_box_disarm(&b,ticket)&&!b.armed);
 stale.generation++;
 assert(c3_sched_entry_box_arm(&b,stale));
 assert(!c3_sched_entry_box_disarm(&b,ticket)&&b.armed);
 assert(c3_sched_entry_box_disarm(&b,stale));
 /* A call after disarm is not silently lost or accepted by a later epoch. */
 assert(!c3_sched_entry_box_post(&b,C3_DISPATCH_HUS));
 assert(b.pending==2&&b.unexpected==2&&b.fault);
 assert(!c3_sched_entry_box_arm(&b,ticket)&&!c3_sched_entry_box_take(&b,stale,&bits));
}
static void retention(void)
{
 for(unsigned before=0;before<=7;before++)for(unsigned during=0;during<=7;during++) {
  c3_sched_entry_box_t b={0};uint32_t captured;
  assert(c3_sched_entry_box_arm(&b,ticket));
  if(before)assert(c3_sched_entry_box_post(&b,before));
  assert(c3_sched_entry_box_take(&b,ticket,&captured)&&captured==before);
  if(during)assert(c3_sched_entry_box_post(&b,during));
  assert(b.pending==during);
  if(captured) {
   /* A failed task transfer restores old bits without overwriting new posts. */
   assert(c3_sched_entry_box_fail(&b,ticket,captured));
   assert(b.pending==(before|during)&&b.fault);
   assert(!c3_sched_entry_box_take(&b,ticket,&captured));
   assert(!c3_sched_entry_box_disarm(&b,ticket));
   assert(!c3_sched_entry_box_arm(&b,ticket));
  }
 }
 c3_sched_entry_box_t b={0};uint32_t captured;
 assert(c3_sched_entry_box_arm(&b,ticket));
 assert(c3_sched_entry_box_post(&b,1));assert(c3_sched_entry_box_take(&b,ticket,&captured));
 c3_sched_dispatch_ticket_t stale=ticket;stale.generation++;
 assert(c3_sched_entry_box_fail(&b,stale,captured)&&b.pending==1&&b.unexpected==1&&b.fault);
 assert(!c3_sched_entry_box_post(&b,2)&&b.pending==3&&b.unexpected==3);
}
static void disabled(void)
{
 c3_sched_entry_targets_t targets,saved;memset(&targets,0x5a,sizeof targets);saved=targets;
 assert(!c3_sched_entry_native_targets(&targets)&&!memcmp(&targets,&saved,sizeof targets));
 c3_sched_entry_box_t box,prior;memset(&box,0x5a,sizeof box);prior=box;
 assert(!c3_sched_entry_native_peek(&box)&&!memcmp(&box,&prior,sizeof box));
 assert(!c3_sched_entry_native_arm(ticket)&&!c3_sched_entry_native_disarm(ticket));
 assert(!c3_sched_entry_native_transfer(NULL,NULL,ticket));
 assert(!c3_sched_entry_native_transfer_irq(NULL,NULL,ticket,NULL));
}
int main(void)
{lifecycle();retention();disabled();puts("scheduler entry mailbox: PASS (epoch checks, 64 capture/repost cases, retained failed transfer, unexpected-entry fault, native OFF)");}
