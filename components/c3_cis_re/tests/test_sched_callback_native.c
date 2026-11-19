#include "c3_sched_callback_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned verified;
static bool verifier(void *context,const c3_sched_callback_request_t *r)
{(void)context;(void)r;verified++;return true;}
int main(void)
{
 c3_sched_callback_request_t r={.domain=C3_NATIVE_CALLBACK_START,.key={1,2},
 .target_raw=0x40001234,.argument_raw=0x3fc80000};
 assert(c3_sched_callback_request_valid(&r));
 /* Deliberately unaligned snapshot; serialized original node identity separate. */
 uint8_t bytes[40]={0},*prefix=bytes+1;
 for(unsigned domain=C3_NATIVE_CALLBACK_START;domain<=C3_NATIVE_CALLBACK_PLAN_TAG;domain++) {
  r.domain=(c3_sched_callback_domain_t)domain;
  unsigned off=domain==C3_NATIVE_CALLBACK_CANCEL?32:domain==C3_NATIVE_CALLBACK_ALARM?8:24;
  memset(prefix,0,36);prefix[off]=0x34;prefix[off+1]=0x12;prefix[off+3]=0x40;
  prefix[20]=0xcd;prefix[21]=0xab;
  r.argument_raw=domain==C3_NATIVE_CALLBACK_PLAN_TAG?0xabcd:0x3fc80000;
  for(size_t n=0;n<off+4;n++)assert(!c3_sched_callback_request_matches_snapshot(&r,0x3fc80000,prefix,n));
  assert(c3_sched_callback_request_matches_snapshot(&r,0x3fc80000,prefix,36));
  prefix[off]^=2;assert(!c3_sched_callback_request_matches_snapshot(&r,0x3fc80000,prefix,36));prefix[off]^=2;
  r.argument_raw^=4;assert(!c3_sched_callback_request_matches_snapshot(&r,0x3fc80000,prefix,36));r.argument_raw^=4;
  assert(!c3_sched_callback_request_matches_snapshot(&r,0,prefix,36));
  assert(!c3_sched_callback_request_matches_snapshot(&r,0x3fc80001,prefix,36));
  assert(!c3_sched_callback_request_matches_snapshot(&r,0x3fc80000,NULL,36));
 }
 r.domain=C3_NATIVE_CALLBACK_START;r.argument_raw=0x3fc80000;

#if UINTPTR_MAX > UINT32_MAX
 r.argument_raw=(uintptr_t)UINT32_MAX+1u;assert(!c3_sched_callback_request_valid(&r));r.argument_raw=0x3fc80000;
#endif
 r.domain=C3_NATIVE_CALLBACK_CANCEL;assert(c3_sched_callback_request_valid(&r));
 r.domain=C3_NATIVE_CALLBACK_ALARM;assert(c3_sched_callback_request_valid(&r));
 r.target_raw=0;assert(!c3_sched_callback_request_valid(&r));
 r.domain=C3_NATIVE_CALLBACK_START;assert(c3_sched_callback_request_valid(&r));
 r.argument_raw++;assert(!c3_sched_callback_request_valid(&r));r.argument_raw--;
 r.target_raw=0x40001235;assert(!c3_sched_callback_request_valid(&r));r.target_raw--;
 r.domain=C3_NATIVE_CALLBACK_PLAN_TAG;r.argument_raw=UINT16_MAX;
 assert(c3_sched_callback_request_valid(&r));
 r.argument_raw++;assert(!c3_sched_callback_request_valid(&r));r.argument_raw=0;
 assert(c3_sched_callback_request_valid(&r));
 r.key.id=0;assert(!c3_sched_callback_request_valid(&r));r.key.id=2;
 r.key.generation=0;assert(!c3_sched_callback_request_valid(&r));r.key.generation=1;
 r.domain=(c3_sched_callback_domain_t)0;assert(!c3_sched_callback_request_valid(&r));
 r.domain=C3_NATIVE_CALLBACK_PLAN_TAG;
 c3_sched_timer_owner_t owner={.owner=C3_TIMER_COMPONENT,.epoch=1};
 c3_sched_callback_native_gate_t gate={.owner=&owner,.epoch=1,.verify_context=verifier};
 c3_sched_callback_native_state_t s={0},saved=s;
 assert(c3_sched_callback_native_invoke(&s,&gate,&r)==C3_NATIVE_CALLBACK_REFUSED);
 assert(!memcmp(&s,&saved,sizeof s)&&!verified);
 assert(c3_sched_callback_native_invoke_irq(&s,&gate,NULL,&r)==C3_NATIVE_CALLBACK_REFUSED);
 assert(!memcmp(&s,&saved,sizeof s)&&!verified);
 assert(c3_sched_callback_native_invoke(NULL,&gate,&r)==C3_NATIVE_CALLBACK_REFUSED);
 assert(c3_sched_callback_native_invoke(&s,NULL,&r)==C3_NATIVE_CALLBACK_REFUSED);
 assert(c3_sched_callback_native_invoke(&s,&gate,NULL)==C3_NATIVE_CALLBACK_REFUSED);
 puts("native callback OFF/shape: PASS (distinct node/tag ABI, no invocation/verifier/state changes)");
}
