#include "c3_sched_rt.h"
#include "c3_sched_plan_native.h"
#include <string.h>
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT uint32_t  get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT uint16_t  get16(const uint8_t *p){return (uint16_t)p[0]|((uint16_t)p[1]<<8);}
static C3_SCHED_RT void  put(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static C3_SCHED_RT bool  hook_default(const c3_sched_plan_native_hook_t *h)
{
 return h&&h->installed_target&&h->installed_target<=UINT32_MAX&&
   h->body_target==h->installed_target&&!(h->installed_target&1u)&&
   h->body[0]==0x01&&h->body[1]==0x45&&h->body[2]==0x82&&h->body[3]==0x80;
}
static C3_SCHED_RT bool  source(uint32_t p,size_t n,unsigned align)
{return p&&!(p&(align-1))&&p<=UINT32_MAX-(n-1);}
static C3_SCHED_RT uint32_t  allowed(const c3_sched_plan_native_proposal_t *p)
{
 switch(p->format) {
 case C3_PLAN_QUERY_INTERVAL:return 0x00f00000u;
 case C3_PLAN_QUERY_REQUEST:return 0x00f00000u|(p->status==0?0xff000000u:0);
 case C3_PLAN_QUERY_SEARCH:return p->status==0?0xff000000u:0;
 case C3_PLAN_QUERY_CHECK:return 0;
 case C3_PLAN_QUERY_POSITION:return p->range_wrote?0xfu:0;
 default:return UINT32_MAX;
 }
}
static C3_SCHED_RT unsigned  length(c3_sched_plan_native_format_t f)
{
 switch(f) {case C3_PLAN_QUERY_INTERVAL:return 24;case C3_PLAN_QUERY_REQUEST:
 case C3_PLAN_QUERY_SEARCH:return 32;case C3_PLAN_QUERY_CHECK:return 14;
 case C3_PLAN_QUERY_POSITION:return 4;default:return 0;}
}
C3_SCHED_RT bool  c3_sched_plan_native_stage(c3_sched_plan_t *s,c3_sched_plan_native_operation_t op,
 const uintptr_t regs[6],const uint32_t origin[2],const void *snapshot,size_t n,
 const c3_sched_plan_native_hook_t *hook,uint32_t now,uint32_t budget,
 c3_sched_plan_native_proposal_t *out,c3_sched_plan_t *stage,c3_sched_plan_t *w)
{
 if(!c3_sched_plan_valid(s)||!regs||!origin||!snapshot||!out||!stage||!w||now>0x0fffffffu)return false;
 for(unsigned i=0;i<6;i++)if(regs[i]>UINT32_MAX)return false;
 c3_sched_plan_native_proposal_t r={.source_generation=s->generation,.source_revision=s->revision,
   .origin={origin[0],origin[1]}};
 if(op==C3_PLAN_NATIVE_INTERVAL||op==C3_PLAN_NATIVE_REQUEST) {
  if(regs[0]!=origin[0]||origin[1])return false;
  r.format=op==C3_PLAN_NATIVE_INTERVAL?C3_PLAN_QUERY_INTERVAL:C3_PLAN_QUERY_REQUEST;
 } else if(op==C3_PLAN_NATIVE_OFFSET) {
  if(origin[1])return false;
  if(regs[0]==0&&regs[2]==origin[0]&&regs[3]==0)r.format=C3_PLAN_QUERY_SEARCH;
  else if(regs[0]==1&&regs[3]==origin[0]&&regs[2]==0)r.format=C3_PLAN_QUERY_CHECK;
  else return false;
 } else if(op==C3_PLAN_NATIVE_POSITION) {
  if(regs[0]>UINT16_MAX||regs[2]>UINT16_MAX||regs[3]>UINT16_MAX||
     regs[4]!=origin[0]||regs[5]!=origin[1]||!source(origin[0],2,2)||!source(origin[1],2,2)||
     overlap((const void *)(uintptr_t)origin[0],2,(const void *)(uintptr_t)origin[1],2))return false;
  r.format=C3_PLAN_QUERY_POSITION;
 } else return false;
 r.length=(uint8_t)length(r.format);
 if(n<r.length||(r.format!=C3_PLAN_QUERY_POSITION&&!source(origin[0],r.length,4)))return false;
 if((r.format==C3_PLAN_QUERY_SEARCH||r.format==C3_PLAN_QUERY_CHECK||r.format==C3_PLAN_QUERY_REQUEST)&&!hook_default(hook))return false;
 const void *readers[]={regs,origin,snapshot,hook};
 const size_t sizes[]={6*sizeof *regs,2*sizeof *origin,r.length,hook?sizeof *hook:0};
 const void *writers[]={s,out,stage,w};
 const size_t wsizes[]={sizeof *s,sizeof *out,sizeof *stage,sizeof *w};
 for(unsigned i=0;i<4;i++) {
  for(unsigned j=0;j<i;j++)if(overlap(writers[i],wsizes[i],writers[j],wsizes[j]))return false;
  for(unsigned j=0;j<4;j++)if(sizes[j]&&overlap(writers[i],wsizes[i],readers[j],sizes[j]))return false;
 }
 memcpy(r.expected,snapshot,r.length);memcpy(r.proposed,snapshot,r.length);
 const uint8_t *p=r.expected;
 if(r.format==C3_PLAN_QUERY_INTERVAL) {
  c3_sched_plan_interval_t q={get(p),get(p+4),get16(p+16),p[18]};
  if(!c3_sched_plan_interval_select(s,&q,budget,&r.selected_interval))return false;
  put(r.proposed+20,r.selected_interval);
 } else if(r.format==C3_PLAN_QUERY_REQUEST) {
  c3_sched_plan_request_t q={.interval={get(p),get(p+4),get16(p+16),p[18]},
   .minimum_width=get(p+8),.maximum_width=get(p+12),.parity_raw=p[19]};
  c3_sched_plan_request_result_t result;
  if(!c3_sched_plan_request(s,&q,now,budget,&result,stage,w))return false;
  r.selected_interval=result.interval;r.used_shorter_width=result.used_shorter_width;
  r.conflict_id=result.offset.conflict_id;r.conflict_cookie=result.offset.conflict_cookie;
  r.status=result.offset.status;r.offset=result.offset.offset;r.offset_max=result.offset.offset_max;r.steps=result.offset.steps;
  put(r.proposed+20,r.selected_interval);
  if(!r.status){put(r.proposed+24,r.offset);put(r.proposed+28,r.offset_max);}
 } else if(r.format==C3_PLAN_QUERY_SEARCH||r.format==C3_PLAN_QUERY_CHECK) {
  bool check=r.format==C3_PLAN_QUERY_CHECK;
  c3_sched_plan_offset_t q=check?(c3_sched_plan_offset_t){.period=get(p),.width=get(p+4),.offset=get(p+8),.exclude_tag=get16(p+12),.check_only=true}:
    (c3_sched_plan_offset_t){.period=get(p+20),.width=get(p+(regs[1]?12:8)),.exclude_tag=get16(p+16),.parity_raw=p[19],.use_alternate_width=regs[1]!=0};
  c3_sched_plan_offset_result_t result;
  if(!c3_sched_plan_offset_request(s,&q,now,budget,&result,w))return false;
  r.conflict_id=result.conflict_id;r.conflict_cookie=result.conflict_cookie;
  r.status=result.status;r.offset=result.offset;r.offset_max=result.offset_max;r.steps=result.steps;
  if(!check&&!r.status){put(r.proposed+24,r.offset);put(r.proposed+28,r.offset_max);}
 } else {
  c3_sched_plan_range_t q={(uint32_t)regs[2],(uint32_t)regs[3],(uint32_t)regs[1],(uint16_t)regs[0],get16(p),get16(p+2)};
  c3_sched_plan_range_result_t result;
  if(!c3_sched_plan_position_range(s,&q,budget,&result))return false;
  r.status=result.status;r.steps=result.steps;r.low=result.low;r.high=result.high;r.range_wrote=result.wrote;
  if(result.wrote){r.proposed[0]=(uint8_t)r.low;r.proposed[1]=(uint8_t)(r.low>>8);r.proposed[2]=(uint8_t)r.high;r.proposed[3]=(uint8_t)(r.high>>8);}
 }
 r.write_mask=allowed(&r);r.result_generation=s->generation;r.result_revision=s->revision;
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_plan_native_apply_copy(const c3_sched_plan_t *s,const c3_sched_plan_native_proposal_t *p,void *copy,size_t n)
{
 if(!c3_sched_plan_valid(s)||!p||!copy||!length(p->format)||p->length!=length(p->format)||n<p->length||
    s->generation!=p->result_generation||s->revision!=p->result_revision||
    !p->source_revision||p->source_generation!=p->result_generation||p->source_revision>p->result_revision||
    (p->status!=0&&p->status!=1&&p->status!=3)||p->write_mask!=allowed(p)||
    overlap(s,sizeof *s,copy,p->length)||overlap(p,sizeof *p,copy,p->length))return false;
 unsigned first=p->format==C3_PLAN_QUERY_POSITION?2:p->length;
 if(!source(p->origin[0],first,p->format==C3_PLAN_QUERY_POSITION?2:4)||
    overlap((const void *)(uintptr_t)p->origin[0],first,copy,p->length))return false;
 if(p->format==C3_PLAN_QUERY_POSITION&&(!source(p->origin[1],2,2)||
    overlap((const void *)(uintptr_t)p->origin[1],2,copy,p->length)))return false;
 if(memcmp(copy,p->expected,p->length))return false;
 for(unsigned i=0;i<p->length;i++)if(!(p->write_mask&(1u<<i))&&p->expected[i]!=p->proposed[i])return false;
 for(unsigned i=0;i<p->length;i++)if(p->write_mask&(1u<<i))((uint8_t *)copy)[i]=p->proposed[i];
 return true;
}
