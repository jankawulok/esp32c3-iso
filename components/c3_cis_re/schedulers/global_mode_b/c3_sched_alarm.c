#include "c3_sched_rt.h"
#include "c3_sched_alarm.h"
#define MASK 0x0fffffffu
#define LIMIT 0x07fffffeu
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  valid(const c3_sched_alarm_t *s)
{
 if(!s||!s->generation||!s->revision||s->count+(unsigned)s->callback_live>C3_SCHED_ALARM_CAPACITY)return false;
 if(s->callback_live&&(!s->callback.id||s->callback.id>s->last_id||!s->callback.cookie||!s->callback.callback_raw||s->callback.coarse>MASK))return false;
 for(unsigned i=0;i<s->count;i++) {
  const c3_sched_alarm_node_t *n=&s->pending[i];
  if(!n->id||n->id>s->last_id||!n->cookie||!n->callback_raw||n->coarse>MASK||
     (s->callback_live&&s->callback.id==n->id))return false;
  for(unsigned j=0;j<i;j++)if(n->id==s->pending[j].id||n->cookie==s->pending[j].cookie)return false;
 }
 return true;
}
static C3_SCHED_RT uint32_t  get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
C3_SCHED_RT bool  c3_sched_alarm_decode(const void *raw,size_t n,c3_sched_alarm_prefix_t *out)
{
 if(!raw||!out||n<12||overlap(raw,n,out,sizeof *out))return false;
 const uint8_t *p=raw;c3_sched_alarm_prefix_t r={get(p),get(p+4),get(p+8)};
 if(r.coarse>MASK)return false;
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_alarm_init(c3_sched_alarm_t *s,uint32_t g)
{if(!s||!g)return false;*s=(c3_sched_alarm_t){.generation=g,.revision=1};return true;}
C3_SCHED_RT bool  c3_sched_alarm_clamp(uint32_t r,uint32_t nc,uint32_t nf,bool prog,uint32_t *out)
{
 if(!out||r>MASK||nc>MASK||nf>=625)return false;
 uint32_t earliest=(nc+((624u-nf)>(prog?400u:500u)?1u:2u))&MASK;
 *out=((r-earliest)&MASK)>LIMIT?earliest:r;return true;
}
C3_SCHED_RT bool  c3_sched_alarm_set(c3_sched_alarm_t *s,uintptr_t cookie,uint32_t coarse,uint32_t cb,
 uint32_t nc,uint32_t nf,uint32_t *id,bool *rearm)
{
 if(!valid(s)||!cookie||!cb||!id||!rearm||s->last_id==UINT32_MAX||s->revision==UINT32_MAX||
    s->count+(unsigned)s->callback_live==C3_SCHED_ALARM_CAPACITY||
    overlap(s,sizeof *s,id,sizeof *id)||overlap(s,sizeof *s,rearm,sizeof *rearm)||
    overlap(id,sizeof *id,rearm,sizeof *rearm))return false;
 uint32_t adjusted;if(!c3_sched_alarm_clamp(coarse,nc,nf,false,&adjusted))return false;
 for(unsigned i=0;i<s->count;i++)if(s->pending[i].cookie==cookie)return false;
 unsigned at=0;while(at<s->count&&((s->pending[at].coarse-adjusted)&MASK)>LIMIT)at++;
 for(unsigned i=s->count;i>at;i--)s->pending[i]=s->pending[i-1];
 uint32_t next=s->last_id+1;
 s->pending[at]=(c3_sched_alarm_node_t){next,adjusted,cb,cookie};
 s->last_id=next;s->count++;s->revision++;*id=next;*rearm=at==0;return true;
}
C3_SCHED_RT bool  c3_sched_alarm_clear(c3_sched_alarm_t *s,uintptr_t cookie,uint8_t *status,bool *rearm)
{
 if(!valid(s)||!cookie||!status||!rearm||overlap(s,sizeof *s,status,sizeof *status)||
    overlap(s,sizeof *s,rearm,sizeof *rearm)||overlap(status,sizeof *status,rearm,sizeof *rearm))return false;
 unsigned at=0;while(at<s->count&&s->pending[at].cookie!=cookie)at++;
 if(at==s->count){*status=2;*rearm=false;return true;}
 if(s->revision==UINT32_MAX)return false;
 for(unsigned i=at+1;i<s->count;i++)s->pending[i-1]=s->pending[i];
 s->pending[--s->count]=(c3_sched_alarm_node_t){0};s->revision++;
 *status=0;*rearm=at==0&&s->count!=0;return true;
}
C3_SCHED_RT bool  c3_sched_alarm_take(c3_sched_alarm_t *s,uint32_t now,c3_sched_alarm_node_t *out)
{
 if(!valid(s)||!out||now>MASK||!s->count||s->callback_live||s->revision==UINT32_MAX||
    overlap(s,sizeof *s,out,sizeof *out)||((now-s->pending[0].coarse)&MASK)>LIMIT)return false;
 s->callback=s->pending[0];s->callback_live=true;
 for(unsigned i=1;i<s->count;i++)s->pending[i-1]=s->pending[i];
 s->pending[--s->count]=(c3_sched_alarm_node_t){0};s->revision++;*out=s->callback;return true;
}
C3_SCHED_RT bool  c3_sched_alarm_complete(c3_sched_alarm_t *s,uint32_t gen,uint32_t id)
{
 if(!valid(s)||!s->callback_live||gen!=s->generation||id!=s->callback.id||s->revision==UINT32_MAX)return false;
 s->callback_live=false;s->callback=(c3_sched_alarm_node_t){0};s->revision++;return true;
}
C3_SCHED_RT bool  c3_sched_alarm_program(c3_sched_alarm_t *s,uint32_t nc,uint32_t nf,uint32_t *out)
{
 if(!valid(s)||!out||nc>MASK||nf>=625||overlap(s,sizeof *s,out,sizeof *out))return false;
 if(!s->count){*out=UINT32_MAX;return true;}
 uint32_t adjusted;if(!c3_sched_alarm_clamp(s->pending[0].coarse,nc,nf,true,&adjusted))return false;
 if(adjusted!=s->pending[0].coarse) {
  if(s->revision==UINT32_MAX)return false;
  s->pending[0].coarse=adjusted;s->revision++;
 }
 *out=adjusted;return true;
}

C3_SCHED_RT bool  c3_sched_alarm_valid(const c3_sched_alarm_t *s){return valid(s);}
