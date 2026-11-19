#include "c3_sched_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t x)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(i*8));}
static void prefix(uint8_t *p,unsigned mode)
{
 memset(p,0,36);put(p,0x12345678);put(p+4,16);put(p+8,0);
 put(p+12,1000);put(p+16,1000);p[20]=0x23;p[21]=(uint8_t)(1|(mode<<6));
 p[22]=7;p[23]=0xa5;put(p+24,0x40001234);put(p+28,0xdeadbeef);put(p+32,0x40005678);
}
static void families(void)
{
 for(unsigned f=C3_SCHED_ADV;f<=C3_SCHED_PRIVACY;f++)for(unsigned mode=0;mode<4;mode++) {
  c3_sched_bridge_t b,w;c3_sched_native_admission_t r;
  uint8_t raw[36],before[36];prefix(raw,mode);memcpy(before,raw,36);
  assert(c3_sched_bridge_init(&b,3));
  assert(c3_sched_bridge_admit_native(&b,(c3_sched_family_t)f,0x1234,raw,36,
          (c3_sched_key_t){0},0,0,2,&r,&w));
  assert(!memcmp(raw,before,36));
  assert(r.key.generation==3&&r.key.id==1&&r.producer_cookie==0x1234&&r.family==(c3_sched_family_t)f);
  assert(r.submitted.options_raw==(0x123u|(mode<<14)));
  assert(r.submitted.next_raw==0x12345678&&r.submitted.opaque23_raw==0xa5);
  assert(r.submitted.opaque28_raw==0xdeadbeef&&r.submitted.latest_coarse_raw==1000);
  assert(r.submitted.start_callback_raw==0x40001234&&r.submitted.cancel_callback_raw==0x40005678);
  assert(r.submitted.timing.start_hus==10000&&r.effective.start_hus==10000);
  assert(r.effective.priority==7&&r.effective.duration_hus==1000);
  assert(!r.effective.token&&!r.effective.bis&&!r.effective.copy&&!r.effective.payload_count);
  c3_sched_event_t e;assert(c3_sched_bridge_lookup(&b,r.key,&e));
  assert(e.family==(c3_sched_family_t)f&&e.producer_cookie==0x1234);
 }
}
static void refusal_and_shift(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_native_admission_t r={0},saved=r;
 uint8_t raw[36];prefix(raw,0);assert(c3_sched_bridge_init(&b,1));before=b;
 for(unsigned n=0;n<36;n++) {
  assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,n,(c3_sched_key_t){0},0,0,2,&r,&w));
  assert(!memcmp(&b,&before,sizeof b)&&!memcmp(&r,&saved,sizeof r));
 }
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,36,(c3_sched_key_t){1,0},0,0,2,&r,&w));
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,36,(c3_sched_key_t){0},0,0,2,(c3_sched_native_admission_t *)&b,&w));
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,&b,36,(c3_sched_key_t){0},0,0,2,&r,&w));
 put(raw+8,625);
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,36,(c3_sched_key_t){0},0,0,2,&r,&w));
 prefix(raw,2);put(raw+12,0xffffffff);
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,36,(c3_sched_key_t){0},0,0,2,&r,&w));
 prefix(raw,0);put(raw+4,0); /* strict mode0 refuses late geometry */
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,36,(c3_sched_key_t){0},0,0,2,&r,&w));
 assert(!memcmp(&b,&before,sizeof b)&&!memcmp(&r,&saved,sizeof r));
 prefix(raw,1);put(raw+4,0);
 assert(c3_sched_bridge_admit_native(&b,C3_SCHED_ACL,1,raw,36,(c3_sched_key_t){0},0,0,2,&r,&w));
 assert(r.submitted.timing.start_hus==0&&r.effective.start_hus>0);
 assert(raw[4]==0); /* returned adjusted geometry is not native writeback */
}
static void successor(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_native_admission_t old,next,saved;
 c3_sched_key_t taken,zero={0};uint8_t raw[36];prefix(raw,0);
 assert(c3_sched_bridge_init(&b,7));
 assert(c3_sched_bridge_admit_native(&b,C3_SCHED_PRIVACY,1,raw,36,zero,0,0,2,&old,&w));
 saved=old;
 c3_sched_callback_selection_t selection={0},unchanged=selection;
 assert(!c3_sched_bridge_callback_select(&b,&old,C3_SCHED_CALLBACK_START,&selection));
 assert(!memcmp(&selection,&unchanged,sizeof selection));
 assert(c3_sched_bridge_cancel(&b,old.key,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_BEGIN,zero,NULL,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,zero,&taken,&w));
 assert(c3_sched_bridge_callback_select(&b,&old,C3_SCHED_CALLBACK_CANCEL,&selection));
 assert(selection.target_raw==0x40005678&&selection.producer_cookie==1&&selection.key.id==old.key.id);
 assert(!c3_sched_bridge_callback_select(&b,&old,C3_SCHED_CALLBACK_START,&selection));
 put(raw+4,32);put(raw+24,0x40009998);raw[22]=8;before=b;
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_SCAN,1,raw,36,old.key,0,0,2,&next,&w));
 assert(!c3_sched_bridge_admit_native(&b,C3_SCHED_PRIVACY,2,raw,36,old.key,0,0,2,&next,&w));
 assert(!memcmp(&b,&before,sizeof b));
 assert(c3_sched_bridge_admit_native(&b,C3_SCHED_PRIVACY,1,raw,36,old.key,0,0,2,&next,&w));
 assert(!memcmp(&old,&saved,sizeof old)&&next.key.id!=old.key.id);
 assert(next.submitted.start_callback_raw==0x40009998&&next.effective.start_hus==20000);
 assert(c3_sched_bridge_callback_select(&b,&old,C3_SCHED_CALLBACK_CANCEL,&selection));
 assert(!c3_sched_bridge_callback_select(&b,&next,C3_SCHED_CALLBACK_CANCEL,&selection));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_COMPLETE,old.key,NULL,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_END,zero,NULL,&w));
 c3_sched_event_t e;assert(c3_sched_bridge_lookup(&b,next.key,&e));
 assert(!c3_sched_bridge_callback_select(&b,&old,C3_SCHED_CALLBACK_CANCEL,&selection));
 assert(c3_sched_bridge_prepare(&b,30,0,2,&taken,&w));
 assert(c3_sched_bridge_callback_select(&b,&next,C3_SCHED_CALLBACK_START,&selection));
 assert(selection.target_raw==0x40009998&&selection.key.id==next.key.id);
 c3_sched_native_admission_t bad=next;bad.producer_cookie++;
 assert(!c3_sched_bridge_callback_select(&b,&bad,C3_SCHED_CALLBACK_START,&selection));
 bad=next;bad.family=C3_SCHED_ADV;
 assert(!c3_sched_bridge_callback_select(&b,&bad,C3_SCHED_CALLBACK_START,&selection));
 bad=next;bad.effective.priority++;
 assert(!c3_sched_bridge_callback_select(&b,&bad,C3_SCHED_CALLBACK_START,&selection));
 assert(!c3_sched_bridge_callback_select(&b,&next,(c3_sched_callback_kind_t)0,&selection));
 assert(!c3_sched_bridge_callback_select(&b,&next,C3_SCHED_CALLBACK_START,(c3_sched_callback_selection_t *)&b));
 c3_sched_remove_result_t removed;
 assert(c3_sched_bridge_remove(&b,7,1,1,&removed,&w));
 assert(c3_sched_bridge_callback_select(&b,&next,C3_SCHED_CALLBACK_START,&selection));
 assert(c3_sched_bridge_receipt(&b,next.key,C3_SCHED_START_NONE,&w));
 assert(!c3_sched_bridge_callback_select(&b,&next,C3_SCHED_CALLBACK_START,&selection));
}

static void null_callback(void)
{
 uint8_t raw[36];prefix(raw,0);put(raw+24,0);
 c3_sched_bridge_t b,w;c3_sched_native_admission_t a;c3_sched_key_t k;
 c3_sched_callback_selection_t chosen;
 assert(c3_sched_bridge_init(&b,1));
 assert(c3_sched_bridge_admit_native(&b,C3_SCHED_TEST,1,raw,36,(c3_sched_key_t){0},0,0,2,&a,&w));
 assert(c3_sched_bridge_prepare(&b,14,0,2,&k,&w));
 assert(c3_sched_bridge_callback_select(&b,&a,C3_SCHED_CALLBACK_START,&chosen));
 assert(chosen.target_raw==0); /* skip call, but still finish callback lifetime */
 assert(c3_sched_bridge_receipt(&b,k,C3_SCHED_START_NONE,&w));
 assert(c3_sched_bridge_receipt(&b,k,C3_SCHED_ARBITER_REMOVED,&w));
}
int main(void)
{
 families();refusal_and_shift();successor();null_callback();
 puts("native admission adapter: PASS (all families/modes, raw metadata, atomic refusal, shift, exact callback/successor identity)");
 return 0;
}
