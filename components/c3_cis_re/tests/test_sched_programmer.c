#include "c3_sched_programmer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 for(unsigned slot=0;slot<16;slot++) {
  c3_sched_programmer_t p={0},saved;c3_sched_events_t r;c3_sched_key_t k[2];
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
  assert(c3_sched_events_init(&r,1));
  for(unsigned i=0;i<2;i++) {assert(c3_sched_events_add(&r,C3_SCHED_ACL,i+1,&q,&k[i]));assert(c3_sched_events_acquire(&r,k[i],C3_SCHED_OWNER_PROGRAMMER));}
  c3_sched_program_lease_t a={.key=k[0],.callback=123,.backing=100,.token=0};
  c3_queue_retirement_t before={slot,slot,0,0},after={slot,(slot+1)&15,1,1};
  assert(c3_sched_programmer_publish(&p,&r,a,before,after));saved=p;
  assert(!c3_sched_programmer_publish(&p,&r,a,before,after));assert(!memcmp(&p,&saved,sizeof p));
  c3_sched_program_lease_t b={.key=k[1],.callback=123,.backing=100,.token=2};
  before=(c3_queue_retirement_t){slot,(slot+1)&15,1,0};after=(c3_queue_retirement_t){slot,(slot+2)&15,2,1};
  assert(!c3_sched_programmer_publish(&p,&r,b,before,after));b.backing=200;
  assert(c3_sched_programmer_publish(&p,&r,b,before,after));
  before=(c3_queue_retirement_t){slot,(slot+2)&15,2,1};after=(c3_queue_retirement_t){(slot+1)&15,(slot+2)&15,1,0};
  assert(!c3_sched_programmer_pop(&p,b,before,after));
  assert(c3_sched_programmer_pop(&p,a,before,after));assert(!c3_sched_programmer_empty(&p));
  assert(!c3_sched_programmer_pop(&p,a,before,after));
  before=(c3_queue_retirement_t){(slot+1)&15,(slot+2)&15,1,1};after=(c3_queue_retirement_t){(slot+2)&15,(slot+2)&15,0,0};
  assert(c3_sched_programmer_pop(&p,b,before,after));assert(c3_sched_programmer_empty(&p));
  /* Queue pop never silently releases the separate event owner. */
  assert(!c3_sched_events_retire(&r,k[0]));
 }
 puts("programmer leases: PASS (all ring slots, simultaneous distinct backing, FIFO exact receipts)");
}
