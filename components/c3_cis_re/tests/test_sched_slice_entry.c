#include "c3_sched_slice_entry.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static void refused(c3_sched_slice_t *s,c3_sched_slice_entry_operation_t op,uintptr_t *r)
{
 c3_sched_slice_t before=*s;c3_sched_slice_entry_receipt_t out,old;
 memset(&out,0xa5,sizeof out);old=out;
 assert(!c3_sched_slice_entry_apply(s,op,r,&out));
 assert(!memcmp(s,&before,sizeof before));assert(!memcmp(&out,&old,sizeof out));
}
int main(void)
{
 c3_sched_slice_t s;assert(c3_sched_slice_init(&s,7,10,22500));
 c3_sched_slice_entry_receipt_t out;uintptr_t r[4]={0};
 assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_COMPUTE,r,&out));
 assert(out.route_offset==0x71c&&!out.mutated&&out.before_revision==out.after_revision);
 for(unsigned i=0;i<8;i++) {
  r[0]=i;assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_BG_ADD,r,&out));
  assert(s.background_mask&(1u<<i));assert(out.route_offset==0x714);
  assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_BG_REMOVE,r,&out));assert(!(s.background_mask&(1u<<i)));
 }
 for(unsigned i=0;i<10;i++) {
  r[0]=3+i%2;r[1]=i;r[2]=32;r[3]=0x123404e2;
  assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_PER_ADD,r,&out));
  assert(s.rows[i].duration_hus==1250&&out.route_offset==0x72c);
  assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_PER_REMOVE,r,&out));
  assert(s.rows[i].period_raw==0&&s.rows[i].duration_hus==1250);
 }
 r[0]=2;r[1]=123;
 assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_FG_ADD,r,&out));assert(out.result.deadline_raw==123);
 assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_FG_REMOVE,r,&out));assert(out.result.scan_restart&&out.route_offset==0x724);
 r[0]=258;refused(&s,C3_SLICE_ENTRY_FG_ADD,r);
 r[0]=259;r[1]=0;refused(&s,C3_SLICE_ENTRY_PER_ADD,r);
 r[0]=3;r[1]=256;refused(&s,C3_SLICE_ENTRY_PER_ADD,r);
 r[0]=256;refused(&s,C3_SLICE_ENTRY_BG_ADD,r);
 r[0]=3;r[1]=10;refused(&s,C3_SLICE_ENTRY_PER_REMOVE,r);
 s.configured_rows=2;r[1]=2;refused(&s,C3_SLICE_ENTRY_PER_ADD,r);
 r[0]=2;r[1]=0;s.revision=UINT32_MAX;refused(&s,C3_SLICE_ENTRY_FG_REMOVE,r);
 assert(c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_COMPUTE,r,&out));
 refused(&s,(c3_sched_slice_entry_operation_t)0,r);
#if UINTPTR_MAX>UINT32_MAX
 r[3]=(uintptr_t)UINT32_MAX+1;refused(&s,C3_SLICE_ENTRY_COMPUTE,r);r[3]=0;
#endif
 assert(!c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_COMPUTE,r,(void *)&s));
 assert(!c3_sched_slice_entry_apply(&s,C3_SLICE_ENTRY_COMPUTE,(void *)&s,&out));
 puts("slice entry adapters: PASS (seven routes, raw widths, restart intent, atomic refusal)");return 0;
}
