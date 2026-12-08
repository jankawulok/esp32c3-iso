#include "c3_sched_slice_entry.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool c3_sched_slice_entry_apply(c3_sched_slice_t *s,c3_sched_slice_entry_operation_t op,
 const uintptr_t r[4],c3_sched_slice_entry_receipt_t *out)
{
 if(!s||!r||!out||overlap(s,sizeof *s,r,4*sizeof *r)||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(r,4*sizeof *r,out,sizeof *out))return false;
 for(unsigned i=0;i<4;i++)if(r[i]>UINT32_MAX)return false;
 c3_sched_slice_entry_receipt_t v={.generation=s->generation,.before_revision=s->revision};
 bool ok=false;
 switch(op) {
 case C3_SLICE_ENTRY_COMPUTE:
  v.route_offset=0x71c;ok=c3_sched_slice_compute(s,&v.result);break;
 case C3_SLICE_ENTRY_BG_ADD:case C3_SLICE_ENTRY_BG_REMOVE:
  if(r[0]>=8)return false;
  v.route_offset=op==C3_SLICE_ENTRY_BG_ADD?0x714:0x718;
  ok=c3_sched_slice_background(s,(uint8_t)r[0],op==C3_SLICE_ENTRY_BG_ADD,&v.result);break;
 case C3_SLICE_ENTRY_FG_ADD:
  if(r[0]!=2)return false;
  v.route_offset=0x720;ok=c3_sched_slice_foreground_add(s,2,(uint32_t)r[1],&v.result);break;
 case C3_SLICE_ENTRY_FG_REMOVE:
  if(r[0]!=2)return false;
  v.route_offset=0x724;ok=c3_sched_slice_foreground_remove(s,2,&v.result);break;
 case C3_SLICE_ENTRY_PER_ADD:case C3_SLICE_ENTRY_PER_REMOVE:
  if((r[0]!=3&&r[0]!=4)||r[1]>=C3_SCHED_SLICE_ROWS)return false;
  if(op==C3_SLICE_ENTRY_PER_ADD) {
   v.route_offset=0x72c;ok=c3_sched_slice_periodic_add(s,(uint8_t)r[0],(uint8_t)r[1],(uint32_t)r[2],(uint32_t)r[3],&v.result);
  } else {
   v.route_offset=0x730;ok=c3_sched_slice_periodic_remove(s,(uint8_t)r[0],(uint8_t)r[1],&v.result);
  }
  break;
 default:return false;
 }
 if(!ok)return false;
 v.after_revision=s->revision;v.mutated=op!=C3_SLICE_ENTRY_COMPUTE;*out=v;return true;
}
