#include "c3_sched_rt.h"
#include "c3_sched_arb_native.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  profile_supported(const c3_sched_arb_hook_t *h)
{
 if(!h->verified)return false;
 if(h->profile==C3_ARB_PROFILE_ROM_REV3)return true;
 return h->profile==C3_ARB_PROFILE_ARCHIVE_DEFAULT_HOOK&&h->observed_hook&&
        !(h->observed_hook&1u)&&h->observed_hook==h->verified_default_hook;
}
static C3_SCHED_RT void split_hus(uint64_t hus,uint32_t *coarse,uint32_t *fine)
{
 uint32_t hi=(uint32_t)(hus>>16);
 uint32_t q_hi=hi/625u,r_hi=hi%625u;
 uint32_t rem=(r_hi<<16)|(uint32_t)(hus&0xffffu);
 uint32_t q_lo=rem/625u;
 *coarse=(q_hi<<16)+q_lo;
 *fine=rem-q_lo*625u;
}
C3_SCHED_RT c3_sched_arb_translate_t  c3_sched_arb_native_insert(const void *raw,size_t n,
 const c3_iso_sched_request_t *active,const c3_iso_sched_request_t *pending,unsigned count,
 uint32_t nc,uint32_t nf,uint8_t delay,const c3_sched_arb_hook_t *hook,c3_sched_arb_native_insert_t *out)
{
 if(!raw||!hook||!out||n<C3_SCHED_NATIVE_PREFIX_BYTES||count>C3_ISO_SCHED_CAPACITY||
    (count&&!pending)||overlap(raw,n,out,sizeof *out)||overlap(hook,sizeof *hook,out,sizeof *out)||
    (active&&overlap(active,sizeof *active,out,sizeof *out))||
    (count&&overlap(pending,count*sizeof *pending,out,sizeof *out)))return C3_ARB_TRANSLATE_INVALID;
 if(!profile_supported(hook))return C3_ARB_TRANSLATE_HOOK_UNSUPPORTED;
 c3_sched_native_event_t candidate;
 if(!c3_sched_native_event_decode(raw,n,&candidate))return C3_ARB_TRANSLATE_INVALID;
 c3_sched_arb_native_insert_t r={0};
 if(!c3_iso_arbiter_shadow_insert(&candidate.timing,(uint8_t)(candidate.options_raw>>14),
    candidate.latest_coarse_raw,active,pending,count,nc,nf,delay,&r.policy))return C3_ARB_TRANSLATE_INVALID;
 uint32_t cand_c,cand_f,coarse,adj_f;
 split_hus(candidate.timing.start_hus,&cand_c,&cand_f);(void)cand_c;
 split_hus(r.policy.adjusted.start_hus,&coarse,&adj_f);
 if(cand_f!=adj_f)return C3_ARB_TRANSLATE_INVALID;
 const uint8_t *p=raw;
 for(unsigned i=0;i<C3_SCHED_NATIVE_PREFIX_BYTES;i++)r.staged_prefix[i]=p[i];
 for(unsigned i=0;i<4;i++)r.staged_prefix[4+i]=(uint8_t)(coarse>>(8*i));
 r.raw_status=r.policy.decision==C3_ISO_SHADOW_ALLOW?0u:1u;
 r.coarse_changed=candidate.timing.start_hus!=r.policy.adjusted.start_hus;
 r.default_hook_elided=hook->profile==C3_ARB_PROFILE_ARCHIVE_DEFAULT_HOOK;
 if(r.raw_status==0) {
  r.blockers|=C3_ARB_NATIVE_NEEDS_LIST_PUBLICATION;
  if(r.policy.displaced_mask)r.blockers|=C3_ARB_NATIVE_NEEDS_RETRY_ADAPTER;
 }
 if(r.coarse_changed)r.blockers|=C3_ARB_NATIVE_NEEDS_COARSE_WRITEBACK;
 *out=r;return C3_ARB_TRANSLATE_OK;
}
C3_SCHED_RT bool  c3_sched_arb_native_remove(c3_sched_bridge_t *b,uint32_t gen,uintptr_t cookie,
 uint32_t mode,uint32_t *raw,c3_sched_remove_result_t *out,c3_sched_bridge_t *w)
{
 if(!b||!raw||!out||!w||overlap(raw,sizeof *raw,b,sizeof *b)||
    overlap(raw,sizeof *raw,w,sizeof *w)||overlap(out,sizeof *out,b,sizeof *b)||
    overlap(out,sizeof *out,w,sizeof *w)||overlap(raw,sizeof *raw,out,sizeof *out))return false;
 c3_sched_remove_result_t r;
 if(!c3_sched_bridge_remove(b,gen,cookie,mode,&r,w))return false;
 *out=r;*raw=r.raw_status;return true;
}
C3_SCHED_RT bool c3_sched_arb_native_conflict(const void *a,size_t an,const void *b,size_t bn,uint32_t *out)
{
 if(!a||!b||!out||an<36||bn<36||overlap(a,an,out,sizeof *out)||overlap(b,bn,out,sizeof *out))return false;
 c3_sched_native_event_t x,y;c3_iso_native_relation_t relation;
 if(!c3_sched_native_event_decode(a,an,&x)||!c3_sched_native_event_decode(b,bn,&y)||
    !c3_iso_scheduler_native_conflict(&x.timing,&y.timing,&relation))return false;
 *out=(uint32_t)relation;return true;
}
