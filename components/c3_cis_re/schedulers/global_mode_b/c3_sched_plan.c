#include "c3_sched_rt.h"
#include "c3_sched_plan.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  valid(const c3_sched_plan_t *s)
{
 if(!s||!s->generation||!s->revision||s->count>C3_SCHED_PLAN_CAPACITY)return false;
 for(unsigned i=0;i<s->count;i++) {
  const c3_sched_plan_node_t *n=&s->nodes[i];
  if(!n->cookie||!n->id||n->id>s->last_id||!n->value.period)return false;
  for(unsigned j=0;j<i;j++)if(n->id==s->nodes[j].id||n->cookie==s->nodes[j].cookie)return false;
 }
 return true;
}
C3_SCHED_RT bool  c3_sched_plan_valid(const c3_sched_plan_t *s){return valid(s);}
static C3_SCHED_RT uint32_t  get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
C3_SCHED_RT bool  c3_sched_plan_decode(const void *raw,size_t n,c3_sched_plan_prefix_t *out)
{
 if(!raw||!out||n<28||overlap(raw,n,out,sizeof *out))return false;
 const uint8_t *p=raw;c3_sched_plan_prefix_t r={.next_raw=get(p),.period=get(p+4),
 .offset=get(p+8),.opaque12=get(p+12),.opaque16=get(p+16),.callback_raw=get(p+24),
 .tag_raw=(uint16_t)p[20]|((uint16_t)p[21]<<8),.priority_raw=p[22],.opaque23=p[23]};
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_plan_init(c3_sched_plan_t *s,uint32_t g)
{if(!s||!g)return false;*s=(c3_sched_plan_t){.generation=g,.revision=1};return true;}
C3_SCHED_RT bool  c3_sched_plan_append(c3_sched_plan_t *s,uintptr_t cookie,const c3_sched_plan_prefix_t *v,uint32_t *id)
{
 if(!valid(s)||!cookie||!v||!v->period||!id||s->count==C3_SCHED_PLAN_CAPACITY||
    s->revision==UINT32_MAX||s->last_id==UINT32_MAX||
    overlap(s,sizeof *s,v,sizeof *v)||overlap(s,sizeof *s,id,sizeof *id)||overlap(v,sizeof *v,id,sizeof *id))return false;
 for(unsigned i=0;i<s->count;i++)if(s->nodes[i].cookie==cookie)return false;
 uint32_t next=s->last_id+1;s->nodes[s->count++]=(c3_sched_plan_node_t){next,cookie,*v};
 s->last_id=next;s->revision++;*id=next;return true;
}
C3_SCHED_RT bool  c3_sched_plan_remove(c3_sched_plan_t *s,uint32_t gen,uintptr_t cookie,bool *removed)
{
 if(!valid(s)||gen!=s->generation||!cookie||!removed||overlap(s,sizeof *s,removed,sizeof *removed))return false;
 unsigned i=0;while(i<s->count&&s->nodes[i].cookie!=cookie)i++;
 if(i==s->count){*removed=false;return true;}
 if(s->revision==UINT32_MAX)return false;
 for(unsigned j=i+1;j<s->count;j++)s->nodes[j-1]=s->nodes[j];
 s->nodes[--s->count]=(c3_sched_plan_node_t){0};s->revision++;*removed=true;return true;
}
C3_SCHED_RT bool  c3_sched_plan_wrap(c3_sched_plan_t *s)
{
 if(!valid(s)||s->revision==UINT32_MAX)return false;
 if(!s->count)return true;
 uint32_t adjusted[C3_SCHED_PLAN_CAPACITY];
 for(unsigned i=0;i<s->count;i++) {
  uint32_t period=s->nodes[i].value.period;
  uint32_t sum=s->nodes[i].value.offset+period;
  sum-=0x10000000u%period;adjusted[i]=sum%period;
 }
 for(unsigned i=0;i<s->count;i++)s->nodes[i].value.offset=adjusted[i];
 s->revision++;return true;
}
C3_SCHED_RT bool  c3_sched_plan_conflict_select(const c3_sched_plan_prefix_t *a,const c3_sched_plan_prefix_t *b,
 uint32_t status,c3_sched_plan_notify_t *out)
{
 if(!a||!out||overlap(a,sizeof *a,out,sizeof *out)||
    (b&&overlap(b,sizeof *b,out,sizeof *out)))return false;
 c3_sched_plan_notify_t r={0};
 if(status==3&&b) {
  const c3_sched_plan_prefix_t *chosen=NULL;
  if(a->callback_raw&&(!b->callback_raw||a->priority_raw>=b->priority_raw)) {
   chosen=a;r.source=C3_PLAN_NOTIFY_CANDIDATE;
  } else if(b->callback_raw) {chosen=b;r.source=C3_PLAN_NOTIFY_OTHER;}
  if(chosen){r.target_raw=chosen->callback_raw;r.argument_raw=chosen->tag_raw;}
 }
 *out=r;return true;
}

C3_SCHED_RT bool  c3_sched_plan_interval_select(const c3_sched_plan_t *s,const c3_sched_plan_interval_t *q,
 uint32_t budget,uint32_t *out)
{
 if(!valid(s)||!q||!out||!q->minimum||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(q,sizeof *q,out,sizeof *out))return false;
 uint32_t selected=q->maximum,candidate=UINT32_MAX,peer=UINT32_MAX;unsigned count=0;
 if(q->minimum<q->maximum) {
  for(unsigned i=0;i<s->count;i++)if(s->nodes[i].value.tag_raw!=q->exclude_tag) {
   count++;if(s->nodes[i].value.period<peer)peer=s->nodes[i].value.period;
  }
  if(count) {
   if(q->maximum>=peer)candidate=(q->maximum/peer)*peer;
   else {
    uint32_t d=q->maximum;
    while(d>=q->minimum) {
     if(!budget--)return false;
     if(peer%d==0){candidate=d;break;}
     if(d<2)break;
     d-=2;
    }
   }
  } else if(q->quantum)candidate=(q->maximum/q->quantum)*q->quantum;
  if(candidate>=q->minimum&&candidate<=q->maximum)selected=candidate;
 }
 *out=selected;return true;
}
C3_SCHED_RT bool  c3_sched_plan_offset_max(const c3_sched_plan_t *s,uint32_t period,uint32_t width,
 uint32_t offset,uint16_t tag,uint32_t *out)
{
 if(!valid(s)||!out||!period||!width||offset>=period||
    overlap(s,sizeof *s,out,sizeof *out)||UINT32_MAX-offset<width)return false;
 uint32_t maximum=period-1+offset;
 for(unsigned i=0;i<s->count;i++) {
  const c3_sched_plan_prefix_t *n=&s->nodes[i].value;
  if(n->tag_raw==tag)continue;
  uint32_t base=period<n->period?period:n->period;
  if(period%base||n->period%base)continue;
  uint32_t phase=n->offset%base;
  if(phase<=offset) {
   uint64_t next=(uint64_t)phase+((uint64_t)(offset-phase)/base+1)*base;
   if(next>UINT32_MAX)return false;
   phase=(uint32_t)next;
  }
  if(phase<offset+width)return false; /* native assertion, not an inferred bound */
  uint32_t bound=phase-width;if(bound<maximum)maximum=bound;
 }
 *out=maximum%period;return true;
}
static C3_SCHED_RT bool  plan_clock(c3_sched_plan_t *s,uint32_t now)
{
 bool msb=(now&0x08000000u)!=0;
 if(s->time_msb&&!msb&&!c3_sched_plan_wrap(s))return false;
 if(s->time_msb!=msb) {
  if(s->revision==UINT32_MAX)return false;
  s->time_msb=msb;s->revision++;
 }
 return true;
}
/* Literal RV32 unsigned branch geometry at400303f2..30450. The caller has
 * already checked nonzero compatible periods and that widths fit in base. */
static C3_SCHED_RT bool  offset_overlap(uint32_t pos,uint32_t phase,uint32_t end,uint32_t other_end,uint32_t base)
{
 if(pos<phase) {
  if(end>=phase)return true;
  if(end>=other_end)return true;
 } else {
  if(other_end>=pos)return true;
  if(end<phase) {
   if(phase==pos&&end>=other_end)return true;
  } else if(other_end>=end)return true;
  else if(phase>=pos&&end>=other_end)return true;
 }
 if(other_end>=base&&other_end%base>=pos)return true;
 if(end<base)return false;
 return end%base>=phase;
}
C3_SCHED_RT bool  c3_sched_plan_offset_request(c3_sched_plan_t *s,const c3_sched_plan_offset_t *q,
 uint32_t now,uint32_t budget,c3_sched_plan_offset_result_t *out,c3_sched_plan_t *w)
{
 if(!valid(s)||!q||!out||!w||now>0x0fffffffu||
    overlap(s,sizeof *s,w,sizeof *w)||overlap(s,sizeof *s,q,sizeof *q)||
    overlap(w,sizeof *w,q,sizeof *q)||overlap(out,sizeof *out,s,sizeof *s)||
    overlap(out,sizeof *out,w,sizeof *w)||overlap(out,sizeof *out,q,sizeof *q))return false;
 *w=*s;if(!plan_clock(w,now))return false;
 c3_sched_plan_offset_result_t result={0};
 uint32_t candidate=q->check_only?q->offset:q->parity_raw;
 if(!q->period||!q->width){result.status=1;goto done;}
 for(unsigned i=0;;) {
  if(candidate>=q->period){result.status=3;goto done;}
  if(i==w->count)break;
  if(result.steps==budget)return false;
  result.steps++;
  const c3_sched_plan_node_t *node=&w->nodes[i++];
  const c3_sched_plan_prefix_t *n=&node->value;
  uint32_t width=(!q->check_only&&q->use_alternate_width)?n->opaque16:n->opaque12;
  if(!width||n->tag_raw==q->exclude_tag)continue;
  uint32_t base=q->period<n->period?q->period:n->period;
  if(UINT32_MAX-width<q->width)return false;
  if(base<width+q->width){result.status=3;goto done;}
  if(q->period%base||n->period%base)continue;
  uint32_t pos=candidate%base,phase=n->offset%base;
  uint32_t end=(q->width-1)+pos,other_end=(width+phase)-1;
  if(!offset_overlap(pos,phase,end,other_end,base))continue;
  if(q->check_only) {
   result.conflict_id=node->id;result.conflict_cookie=node->cookie;
   result.status=3;goto done;
  }
  uint32_t next=(width+phase)%base;
  if(next<=candidate) {
   uint64_t advanced=(uint64_t)next+((uint64_t)(candidate-next)/base+1)*base;
   if(advanced>UINT32_MAX)return false;
   next=(uint32_t)advanced;
  }
  if((next&1u)!=(q->parity_raw!=0)) {
   if(next==UINT32_MAX)return false;
   next++;
  }
  candidate=next;i=0;
 }
 result.offset=candidate;
 if(!q->check_only&&!c3_sched_plan_offset_max(w,q->period,q->width,candidate,q->exclude_tag,&result.offset_max))return false;
 done:
 *s=*w;*out=result;return true;
}
C3_SCHED_RT bool  c3_sched_plan_position_range(const c3_sched_plan_t *s,const c3_sched_plan_range_t *q,
 uint32_t budget,c3_sched_plan_range_result_t *out)
{
 if(!valid(s)||!q||!out||q->period>UINT16_MAX||q->width>UINT16_MAX||
    q->width>q->period||overlap(s,sizeof *s,out,sizeof *out)||overlap(q,sizeof *q,out,sizeof *out))return false;
 c3_sched_plan_range_result_t r={.status=1,.low=q->low,.high=q->high};
 if(!q->period||!q->width||q->high<q->low){*out=r;return true;}
 uint16_t low=q->low,high=q->high,gap=(uint16_t)(q->period-q->width);
 unsigned cursor=0;r.status=0;
 while(cursor<s->count) {
  if(high<low){r.status=3;goto finish;}
  if(q->scan_mode!=255)break;
  if(r.steps==budget)return false;
  r.steps++;
  const c3_sched_plan_prefix_t *n=&s->nodes[cursor++].value;
  if(!n->opaque12||((n->tag_raw&127u)==q->exclude_tag))continue;
  uint32_t base=q->period<n->period?q->period:n->period;
  uint32_t total=q->width+n->opaque12;
  if(base<total){r.status=3;goto finish;}
  if(q->period%base||n->period%base)continue;
  uint32_t phase=low%base;
  uint32_t relative=n->offset+base;relative-=phase;relative%=base;
  uint32_t end=(n->opaque12-1)+relative;end%=base;
  uint16_t start16=(uint16_t)relative,end16=(uint16_t)end;
  if((uint16_t)(q->width-1)>=start16||end16<start16) {
   low=(uint16_t)(low+end16+1u);cursor=0;gap=(uint16_t)(q->period-q->width);continue;
  }
  if(relative>=(uint32_t)gap+q->width)continue;
  gap=(uint16_t)(start16-q->width);
 }
 finish:
 if(low>=high){r.status=3;*out=r;return true;}
 uint16_t span=(uint16_t)(high-low);if(gap<span)span=gap;
 r.low=(uint16_t)(low%q->period);r.high=(uint16_t)(r.low+span);r.wrote=true;
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_plan_request(c3_sched_plan_t *s,const c3_sched_plan_request_t *q,
 uint32_t now,uint32_t budget,c3_sched_plan_request_result_t *out,c3_sched_plan_t *stage,c3_sched_plan_t *w)
{
 if(!valid(s)||!q||!out||!stage||!w||!q->minimum_width||q->minimum_width>q->maximum_width)return false;
 const void *p[]={s,q,out,stage,w};
 const size_t n[]={sizeof *s,sizeof *q,sizeof *out,sizeof *stage,sizeof *w};
 for(unsigned i=0;i<5;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 c3_sched_plan_request_result_t r={0};
 if(!c3_sched_plan_interval_select(s,&q->interval,budget,&r.interval))return false;
 *stage=*s;
 c3_sched_plan_offset_t offset={.period=r.interval,.width=q->maximum_width,
 .exclude_tag=q->interval.exclude_tag,.parity_raw=q->parity_raw,.use_alternate_width=true};
 if(!c3_sched_plan_offset_request(stage,&offset,now,budget,&r.offset,w))return false;
 if(r.offset.status&&q->minimum_width<q->maximum_width) {
  offset.width=q->minimum_width;offset.use_alternate_width=false;r.used_shorter_width=true;
  if(!c3_sched_plan_offset_request(stage,&offset,now,budget,&r.offset,w))return false;
 }
 *s=*stage;*out=r;return true;
}
