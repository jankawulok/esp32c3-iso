#include "c3_sched_aux_publication.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool equal(const void *a,const void *b,size_t n)
{
 if(!(((uintptr_t)a|(uintptr_t)b|(uintptr_t)n)&3u)) {
  const uint32_t *x=a,*y=b;
  for(size_t i=0;i<n/4u;i++)if(x[i]!=y[i])return false;
  return true;
 }
 const uint8_t *x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return false;return true;
}
static C3_SCHED_RT bool aux_image_matches(const c3_sched_aux_image_t *actual,const c3_sched_aux_image_t *expected)
{
 /* r_lld_scan_try_sched_eco temporarily overrides sch_slice_params[4..5] to 0x09c4
  * (2500 hus) while invoking r_lld_scan_try_sched_hack -> slice_bg_remove(0). */
 const bool params45_ok=(actual->params[4]==expected->params[4]&&actual->params[5]==expected->params[5])||
  (actual->params[4]==0xc4u&&actual->params[5]==0x09u);
 return equal(actual->alarm,expected->alarm,8)&&equal(actual->plan,expected->plan,8)&&
  equal(actual->slice,expected->slice,96)&&equal(actual->params,expected->params,4)&&
  params45_ok&&actual->params[6]==expected->params[6]&&actual->params[7]==expected->params[7]&&
  actual->msb==expected->msb&&actual->conflict==expected->conflict;
}
static C3_SCHED_RT void put(uint8_t *p,uint32_t v)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static C3_SCHED_RT void half(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static C3_SCHED_RT uint32_t get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT unsigned size(c3_sched_aux_kind_t kind){return kind==C3_AUX_ALARM?12:28;}
static C3_SCHED_RT bool current_light(const c3_sched_engine_t *e,const c3_sched_aux_plan_t *p)
{
 return e&&p&&p->count<=C3_SCHED_AUX_NODES&&!e->fault&&p->generation==e->bridge.events.generation&&
  p->alarm_revision==e->alarms.revision&&p->plan_revision==e->plans.revision&&p->slice_revision==e->slices.revision&&
  c3_sched_timer_owner_matches(&e->hs_owner,p->hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&e->hus_owner,p->hus_epoch,C3_TIMER_COMPONENT);
}
static C3_SCHED_RT bool current(const c3_sched_engine_t *e,const c3_sched_aux_plan_t *p)
{return current_light(e,p)&&c3_sched_engine_valid(e);}
static C3_SCHED_RT int find(const c3_sched_aux_plan_t *p,c3_sched_aux_kind_t kind,uint32_t id)
{for(unsigned i=0;i<p->count;i++)if(p->nodes[i].source.kind==kind&&p->nodes[i].source.id==id)return (int)i;return -1;}
static C3_SCHED_RT bool conflict(const c3_sched_engine_t *e,uintptr_t cookie)
{if(!cookie)return true;for(unsigned i=0;i<e->plans.count;i++)if(e->plans.nodes[i].cookie==cookie)return true;return false;}
static C3_SCHED_RT bool same_slice(const c3_sched_slice_t *a,const c3_sched_slice_t *b)
{return equal(a->rows,b->rows,sizeof a->rows)&&a->foreground_raw==b->foreground_raw&&a->periodic_mask==b->periodic_mask&&
 a->background_mask==b->background_mask&&a->max_hus==b->max_hus&&a->opaque94==b->opaque94&&equal(a->opaque1,b->opaque1,3);}
static C3_SCHED_RT bool fields(const c3_sched_engine_t *e,c3_sched_aux_kind_t kind,uint32_t id,uintptr_t cookie,const uint8_t *p)
{
 if(kind==C3_AUX_ALARM) {
  for(unsigned i=0;i<e->alarms.count;i++)if(e->alarms.pending[i].id==id) {
   const c3_sched_alarm_node_t *a=&e->alarms.pending[i];return a->cookie==cookie&&get(p+4)==a->coarse&&get(p+8)==a->callback_raw;
  }
 } else if(kind==C3_AUX_PLAN) {
  for(unsigned i=0;i<e->plans.count;i++)if(e->plans.nodes[i].id==id) {
   const c3_sched_plan_node_t *n=&e->plans.nodes[i];c3_sched_plan_prefix_t value;
   return n->cookie==cookie&&c3_sched_plan_decode(p,28,&value)&&value.period==n->value.period&&value.offset==n->value.offset&&
    value.opaque12==n->value.opaque12&&value.opaque16==n->value.opaque16&&value.tag_raw==n->value.tag_raw&&
    value.priority_raw==n->value.priority_raw&&value.opaque23==n->value.opaque23&&value.callback_raw==n->value.callback_raw;
  }
 }
 return false;
}
C3_SCHED_RT bool c3_sched_aux_build(const c3_sched_engine_t *e,const c3_sched_aux_image_t *before,
 const c3_sched_aux_source_t *sources,unsigned count,uintptr_t desired,c3_sched_aux_plan_t *p)
{
 if(!e||!before||!p||(count&&!sources)||count>C3_SCHED_AUX_NODES||desired>UINT32_MAX||
    overlap(p,sizeof *p,e,sizeof *e)||overlap(p,sizeof *p,before,sizeof *before)||
    (count&&overlap(p,sizeof *p,sources,count*sizeof *sources))||!c3_sched_engine_valid(e)||e->fault||
    count!=(unsigned)e->alarms.count+e->plans.count||(!conflict(e,desired)&&desired!=before->conflict))return false;
 *p=(c3_sched_aux_plan_t){.before=*before,.after=*before,.generation=e->bridge.events.generation,
  .alarm_revision=e->alarms.revision,.plan_revision=e->plans.revision,.slice_revision=e->slices.revision,
  .hs_epoch=e->hs_owner.epoch,.hus_epoch=e->hus_owner.epoch,.count=(uint8_t)count};
 if(!current(e,p))return false;
 for(unsigned i=0;i<8;i++)p->after.alarm[i]=p->after.plan[i]=0;
 for(unsigned i=0;i<count;i++) {
  const c3_sched_aux_source_t *s=&sources[i];c3_sched_aux_node_t *n=&p->nodes[i];
  if(!s->cookie||s->cookie>UINT32_MAX||(s->cookie&3u)||(s->kind!=C3_AUX_ALARM&&s->kind!=C3_AUX_PLAN))return false;
  for(unsigned j=0;j<i;j++)if(s->cookie==sources[j].cookie||
   (s->kind==sources[j].kind&&s->id==sources[j].id)||overlap((void *)s->cookie,size(s->kind),(void *)sources[j].cookie,size(sources[j].kind)))return false;
  n->source=*s;for(unsigned b=0;b<28;b++)n->after[b]=s->raw[b];
  bool found=false;
  if(s->kind==C3_AUX_ALARM)for(unsigned a=0;a<e->alarms.count;a++)if(e->alarms.pending[a].id==s->id&&e->alarms.pending[a].cookie==s->cookie) {
   if(get(s->raw+8)!=e->alarms.pending[a].callback_raw)return false;
   put(n->after+4,e->alarms.pending[a].coarse);found=true;
  }
  if(s->kind==C3_AUX_PLAN)for(unsigned a=0;a<e->plans.count;a++)if(e->plans.nodes[a].id==s->id&&e->plans.nodes[a].cookie==s->cookie) {
   const c3_sched_plan_prefix_t *v=&e->plans.nodes[a].value;
   if(get(s->raw+4)!=v->period||get(s->raw+12)!=v->opaque12||get(s->raw+16)!=v->opaque16||
      get(s->raw+24)!=v->callback_raw||s->raw[20]!=(uint8_t)v->tag_raw||s->raw[21]!=(uint8_t)(v->tag_raw>>8)||
      s->raw[22]!=v->priority_raw||s->raw[23]!=v->opaque23)return false;
   put(n->after+8,v->offset);found=true;
  }
  if(!found)return false;
 }
 for(unsigned list=0;list<2;list++) {
  unsigned n=list?e->plans.count:e->alarms.count;c3_sched_aux_kind_t kind=list?C3_AUX_PLAN:C3_AUX_ALARM;
  uint8_t *root=list?p->after.plan:p->after.alarm;
  for(unsigned i=0;i<n;i++) {
   uint32_t id=list?e->plans.nodes[i].id:e->alarms.pending[i].id;int at=find(p,kind,id);if(at<0)return false;
   uint32_t next=0;
   if(i+1<n){int ix=find(p,kind,list?e->plans.nodes[i+1].id:e->alarms.pending[i+1].id);if(ix<0)return false;next=(uint32_t)p->nodes[ix].source.cookie;}
   put(p->nodes[at].after,next);if(!i)put(root,(uint32_t)p->nodes[at].source.cookie);
   if(i+1==n)put(root+4,(uint32_t)p->nodes[at].source.cookie);
  }
 }
 const c3_sched_slice_t *s=&e->slices;uint8_t *raw=p->after.slice;
 for(unsigned i=0;i<3;i++)if(before->slice[i+1]!=s->opaque1[i])return false;
 for(unsigned i=0;i<C3_SCHED_SLICE_ROWS;i++)if(before->slice[18+8*i]!=(uint8_t)s->rows[i].opaque16||before->slice[19+8*i]!=(uint8_t)(s->rows[i].opaque16>>8))return false;
 if(before->slice[94]!=(uint8_t)s->opaque94||before->slice[95]!=(uint8_t)(s->opaque94>>8))return false;
 raw[0]=s->background_mask;for(unsigned i=0;i<3;i++)raw[i+1]=s->opaque1[i];
 put(raw+4,s->foreground_raw);put(raw+8,s->periodic_mask);
 for(unsigned i=0;i<C3_SCHED_SLICE_ROWS;i++){put(raw+12+8*i,s->rows[i].period_raw);half(raw+16+8*i,s->rows[i].duration_hus);half(raw+18+8*i,s->rows[i].opaque16);}
 half(raw+92,s->max_hus);half(raw+94,s->opaque94);
 c3_sched_slice_result_t result;if(!c3_sched_slice_compute(s,&result))return false;
 put(p->after.params,result.deadline_raw);half(p->after.params+4,result.max_hus);
 p->after.msb=e->plans.time_msb?1:0;p->after.conflict=(uint32_t)desired;return c3_sched_aux_valid(e,p);
}
C3_SCHED_RT bool c3_sched_aux_valid(const c3_sched_engine_t *e,const c3_sched_aux_plan_t *p)
{
 if(!current(e,p)||p->count!=(unsigned)e->alarms.count+e->plans.count||(!conflict(e,p->after.conflict)&&p->after.conflict!=p->before.conflict)||p->after.msb!=(e->plans.time_msb?1:0))return false;
 for(unsigned i=0;i<p->count;i++) {
  const c3_sched_aux_node_t *n=&p->nodes[i];
  if(!n->source.cookie||n->source.cookie>UINT32_MAX||(n->source.cookie&3u)||!fields(e,n->source.kind,n->source.id,n->source.cookie,n->after))return false;
  for(unsigned j=0;j<i;j++)if(n->source.cookie==p->nodes[j].source.cookie||(n->source.kind==p->nodes[j].source.kind&&n->source.id==p->nodes[j].source.id)||
   overlap((void *)n->source.cookie,size(n->source.kind),(void *)p->nodes[j].source.cookie,size(p->nodes[j].source.kind)))return false;
  for(unsigned b=0;b<size(n->source.kind);b++)if(!(b<4||(n->source.kind==C3_AUX_ALARM?(b>=4&&b<8):(b>=8&&b<12)))&&n->source.raw[b]!=n->after[b])return false;
 }
 for(unsigned list=0;list<2;list++) {
  unsigned n=list?e->plans.count:e->alarms.count;c3_sched_aux_kind_t kind=list?C3_AUX_PLAN:C3_AUX_ALARM;
  const uint8_t *root=list?p->after.plan:p->after.alarm;
  if(!n){if(get(root)||get(root+4))return false;continue;}
  for(unsigned i=0;i<n;i++) {
   int at=find(p,kind,list?e->plans.nodes[i].id:e->alarms.pending[i].id);if(at<0)return false;
   int next=i+1<n?find(p,kind,list?e->plans.nodes[i+1].id:e->alarms.pending[i+1].id):-1;
   if(i+1<n&&next<0)return false;
   if(get(p->nodes[at].after)!=(next<0?0:(uint32_t)p->nodes[next].source.cookie)||
      (!i&&get(root)!=p->nodes[at].source.cookie)||(i+1==n&&get(root+4)!=p->nodes[at].source.cookie))return false;
  }
 }
 c3_sched_slice_t decoded;
 if(!c3_sched_slice_import(p->after.slice,96,e->slices.generation,e->slices.configured_rows,&decoded)||
    !equal(decoded.rows,e->slices.rows,sizeof decoded.rows)||decoded.foreground_raw!=e->slices.foreground_raw||
    decoded.periodic_mask!=e->slices.periodic_mask||decoded.background_mask!=e->slices.background_mask||decoded.max_hus!=e->slices.max_hus||
    decoded.opaque94!=e->slices.opaque94||!equal(decoded.opaque1,e->slices.opaque1,3))return false;
 c3_sched_slice_result_t result;
 return c3_sched_slice_compute(&e->slices,&result)&&get(p->after.params)==result.deadline_raw&&
  p->after.params[4]==(uint8_t)result.max_hus&&p->after.params[5]==(uint8_t)(result.max_hus>>8)&&
  p->after.params[6]==p->before.params[6]&&p->after.params[7]==p->before.params[7];
}
C3_SCHED_RT bool c3_sched_aux_import_empty(c3_sched_engine_t *e,const c3_sched_aux_image_t *image)
{
 if(!e||!image||overlap(e,sizeof *e,image,sizeof *image)||!c3_sched_engine_valid(e)||e->fault||e->dispatch_busy||e->frame.live||
    e->bridge.events.last_id||e->alarms.last_id||e->plans.last_id||!c3_sched_programmer_empty(&e->programmer)||image->msb>1||image->conflict)return false;
 for(unsigned i=0;i<8;i++)if(image->alarm[i]||image->plan[i])return false;
 c3_sched_slice_t slice;
 if(!c3_sched_slice_import(image->slice,96,e->bridge.events.generation,e->slices.configured_rows,&slice))return false;
 e->slices=slice;e->plans.time_msb=image->msb!=0;return true;
}
C3_SCHED_RT bool c3_sched_aux_init(c3_sched_aux_publication_t *s,const c3_sched_engine_t *e,const c3_sched_aux_image_t *image)
{
 if(!s||!e||!image||s->initialized||s->busy||s->uncertain||overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,image,sizeof *image)||
    !c3_sched_engine_valid(e)||e->fault||e->alarms.count||e->alarms.callback_live||e->plans.count)return false;
 for(unsigned i=0;i<8;i++)if(image->alarm[i]||image->plan[i])return false;
 c3_sched_slice_t slice;
 if(image->msb!=(e->plans.time_msb?1:0)||image->conflict||!c3_sched_slice_import(image->slice,96,e->slices.generation,e->slices.configured_rows,&slice)||!same_slice(&slice,&e->slices))return false;
 s->generation=e->bridge.events.generation;s->expected=*image;s->initialized=true;return true;
}
static C3_SCHED_RT bool fault(c3_sched_aux_publication_t *s,c3_sched_engine_t *e)
{s->uncertain=true;s->busy=false;e->fault=true;e->hs_owner.uncertain=true;e->hus_owner.uncertain=true;return false;}
C3_SCHED_RT bool c3_sched_aux_sync(c3_sched_aux_publication_t *s,c3_sched_engine_t *e,const c3_sched_aux_driver_t *d)
{
 if(!s||!e||!d||!d->read||!d->write||!s->initialized||s->busy||s->uncertain||s->commits==UINT32_MAX||
    s->generation!=e->bridge.events.generation||overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||overlap(e,sizeof *e,d,sizeof *d))return false;
 c3_sched_aux_driver_t driver=*d;s->busy=true;unsigned count=0;
 if(s->commits&&s->plan.generation==e->bridge.events.generation&&s->plan.alarm_revision==e->alarms.revision&&
    s->plan.plan_revision==e->plans.revision&&s->plan.slice_revision==e->slices.revision&&
    s->plan.hs_epoch==e->hs_owner.epoch&&s->plan.hus_epoch==e->hus_owner.epoch&&
    s->plan.after.msb==(e->plans.time_msb?1:0)&&s->plan.after.conflict==s->conflict) {
  if(!current_light(e,&s->plan)||!driver.read(driver.context,&s->image,s->sources,C3_SCHED_AUX_NODES,&count)||
     !aux_image_matches(&s->image,&s->expected)||count!=s->plan.count)return fault(s,e);
  for(unsigned i=0;i<count;i++) {
   int at=find(&s->plan,s->sources[i].kind,s->sources[i].id);
   if(at<0||s->sources[i].cookie!=s->plan.nodes[at].source.cookie||!equal(s->sources[i].raw,s->plan.nodes[at].after,size(s->sources[i].kind)))return fault(s,e);
   for(unsigned j=0;j<i;j++)if(s->sources[i].kind==s->sources[j].kind&&s->sources[i].id==s->sources[j].id)return fault(s,e);
  }
  s->commits++;s->busy=false;return true;
 }
 if(!driver.read(driver.context,&s->image,s->sources,C3_SCHED_AUX_NODES,&count)||
    !aux_image_matches(&s->image,&s->expected)||
    !c3_sched_aux_build(e,&s->image,s->sources,count,s->conflict,&s->plan)||!driver.write(driver.context,&s->plan)||
    !driver.read(driver.context,&s->image,s->sources,C3_SCHED_AUX_NODES,&count)||count!=s->plan.count||!c3_sched_aux_valid(e,&s->plan)||
    !equal(s->image.alarm,s->plan.after.alarm,8)||!equal(s->image.plan,s->plan.after.plan,8)||
    !equal(s->image.slice,s->plan.after.slice,96)||!equal(s->image.params,s->plan.after.params,8)||s->image.msb!=s->plan.after.msb||s->image.conflict!=s->plan.after.conflict)return fault(s,e);
 for(unsigned i=0;i<count;i++) {
  int at=find(&s->plan,s->sources[i].kind,s->sources[i].id);
  if(at<0||s->sources[i].cookie!=s->plan.nodes[at].source.cookie||!equal(s->sources[i].raw,s->plan.nodes[at].after,size(s->sources[i].kind)))return fault(s,e);
  for(unsigned j=0;j<i;j++)if(s->sources[i].kind==s->sources[j].kind&&s->sources[i].id==s->sources[j].id)return fault(s,e);
 }
 s->expected=s->image;
 s->commits++;s->busy=false;return true;
}
