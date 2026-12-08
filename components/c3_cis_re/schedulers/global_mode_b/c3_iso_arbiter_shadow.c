#include "c3_sched_rt.h"
#include "c3_iso_arbiter_shadow.h"
#include <stddef.h>
#define COARSE_MASK 0x0fffffffu
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x<=y?y-x<an:x-y<bn;
}
static C3_SCHED_RT bool  valid(const c3_iso_sched_request_t *r)
{
    return r && r->start_hus<C3_ISO_SCHED_WRAP &&
        r->duration_hus>=625u && r->duration_hus<=400000u;
}
static C3_SCHED_RT void  split_hus(uint64_t hus,uint32_t *coarse,uint32_t *fine)
{
    uint32_t hi=(uint32_t)(hus>>16);
    uint32_t q_hi=hi/625u,r_hi=hi%625u;
    uint32_t rem=(r_hi<<16)|(uint32_t)(hus&0xffffu);
    uint32_t q_lo=rem/625u;
    *coarse=(q_hi<<16)+q_lo;
    *fine=rem-q_lo*625u;
}
static C3_SCHED_RT bool  deadline_ok(const c3_iso_sched_request_t *r,uint8_t mode,uint32_t latest)
{
    if(mode<2u)return true;
    uint32_t coarse,fine;split_hus(r->start_hus,&coarse,&fine);(void)fine;
    uint32_t raw=(latest-coarse)&COARSE_MASK;
    int32_t distance=raw>0x08000000u?-(int32_t)((coarse-latest)&COARSE_MASK):(int32_t)raw;
    return distance>=(int32_t)(r->duration_hus/625u);
}
static C3_SCHED_RT void  shift_after(c3_iso_sched_request_t *r,const c3_iso_sched_request_t *b)
{
    uint32_t rc,rf,bc,bf;
    split_hus(r->start_hus,&rc,&rf);(void)rc;
    split_hus(b->start_hus,&bc,&bf);
    uint32_t end_fine=bf+b->duration_hus;
    uint32_t coarse=bc+end_fine/625u;
    if(rf<end_fine%625u)++coarse;
    r->start_hus=(uint64_t)(coarse&COARSE_MASK)*625u+rf;
}
static C3_SCHED_RT const c3_iso_sched_request_t *pending_at(
 const c3_iso_sched_request_t *plain,const c3_iso_shadow_node_t *nodes,unsigned i)
{return plain?&plain[i]:&nodes[i].request;}
static C3_SCHED_RT bool insert_scan(const c3_iso_sched_request_t *candidate,
    uint8_t mode,uint32_t latest,const c3_iso_sched_request_t *active,
    const c3_iso_sched_request_t *pending,const c3_iso_shadow_node_t *nodes,unsigned count,
    uint32_t now_c,uint32_t now_f,uint8_t delay,c3_iso_shadow_result_t *out)
{
    uint64_t earliest;
    if(!out || !valid(candidate) || mode>3u || count>C3_ISO_SCHED_CAPACITY ||
       (count && !pending && !nodes) || (active && (!valid(active) || active==candidate)) ||
       (mode>=2u && latest>COARSE_MASK) ||
       !c3_iso_scheduler_native_earliest(now_c,now_f,delay,&earliest))return false;
    if(overlap(out,sizeof *out,candidate,sizeof *candidate) ||
       (active && overlap(out,sizeof *out,active,sizeof *active)) ||
       (count && pending && overlap(out,sizeof *out,pending,count*sizeof *pending)) ||
       (count && nodes && overlap(out,sizeof *out,nodes,count*sizeof *nodes)))return false;
    for(unsigned i=0;i<count;++i) {
        const c3_iso_sched_request_t *item=pending_at(pending,nodes,i);
        if(!valid(item) || candidate==item || active==item)return false;
        if(i) {
            uint64_t distance=item->start_hus>=pending_at(pending,nodes,0)->start_hus?
                item->start_hus-pending_at(pending,nodes,0)->start_hus:
                C3_ISO_SCHED_WRAP-(pending_at(pending,nodes,0)->start_hus-item->start_hus);
            if(distance+item->duration_hus>=C3_ISO_SCHED_WRAP/2u)return false;
            c3_iso_native_relation_t relation;
            if(!c3_iso_scheduler_native_conflict(pending_at(pending,nodes,i-1u),item,&relation) ||
               relation!=C3_ISO_REL_BEFORE)return false;
        }
    }
    c3_iso_shadow_result_t result={.adjusted=*candidate,.decision=C3_ISO_SHADOW_ALLOW};
    uint32_t ec,ef,cc,cf;
    split_hus(earliest,&ec,&ef);split_hus(candidate->start_hus,&cc,&cf);
    if(((cc-ec)&COARSE_MASK)>=0x07ffffffu || (cc==ec && cf<ef)) {
        if(!mode){result.decision=C3_ISO_SHADOW_LATE;goto done;}
        cc=(ec+(cf<ef))&COARSE_MASK;
        result.adjusted.start_hus=(uint64_t)cc*625u+cf;
    }
    if(!deadline_ok(&result.adjusted,mode,latest)) {
        result.decision=C3_ISO_SHADOW_DEADLINE;goto done;
    }
    for(unsigned step=0;step<count+(active?1u:0u);++step) {
        bool is_active=active && !step;
        unsigned i=is_active?0u:step-(active?1u:0u);
        const c3_iso_sched_request_t *b=is_active?active:pending_at(pending,nodes,i);
        c3_iso_native_relation_t relation;c3_iso_native_pair_action_t action;
        if(!c3_iso_scheduler_native_conflict(&result.adjusted,b,&relation) ||
           !c3_iso_scheduler_native_pair_action(relation,result.adjusted.priority,b->priority,
               is_active,mode,&action))return false;
        ++result.comparisons;
        switch(action) {
        case C3_ISO_PAIR_STOP_BEFORE:case C3_ISO_PAIR_ACTIVE_STOP:goto done;
        case C3_ISO_PAIR_DISPLACE_STOP:
            result.displaced_mask|=(uint8_t)(1u<<i);goto done;
        case C3_ISO_PAIR_DISPLACE_WALK:
            result.displaced_mask|=(uint8_t)(1u<<i);break;
        case C3_ISO_PAIR_SHIFT:
            shift_after(&result.adjusted,b);
            /* Native code discards the entire tentative victim run on shift. */
            result.displaced_mask=0u;break;
        case C3_ISO_PAIR_REFUSE:result.decision=C3_ISO_SHADOW_CONFLICT;goto done;
        case C3_ISO_PAIR_WALK_AFTER:case C3_ISO_PAIR_ACTIVE_WALK:break;
        }
        if(!deadline_ok(&result.adjusted,mode,latest)) {
            result.decision=C3_ISO_SHADOW_DEADLINE;goto done;
        }
        if(!is_active && !result.displaced_mask)result.predecessor_plus_one=(uint8_t)(i+1u);
    }
done:
    if(result.decision!=C3_ISO_SHADOW_ALLOW) {
        result.displaced_mask=0u;result.predecessor_plus_one=0u;
    }
    *out=result;return true;
}

C3_SCHED_RT bool c3_iso_arbiter_shadow_insert(const c3_iso_sched_request_t *candidate,
 uint8_t mode,uint32_t latest,const c3_iso_sched_request_t *active,
 const c3_iso_sched_request_t *pending,unsigned count,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_iso_shadow_result_t *out)
{return insert_scan(candidate,mode,latest,active,pending,NULL,count,nc,nf,delay,out);}

static C3_SCHED_RT bool  calendar_valid(const c3_iso_shadow_calendar_t *c)
{
    if(!c || !c->generation || !c->revision || c->count>C3_ISO_SCHED_CAPACITY ||
       c->cancel_count>C3_ISO_SCHED_CAPACITY ||
       c->dispatch_remaining>C3_ISO_SCHED_CAPACITY ||
       (!c->dispatch_open && (c->callback_pending || c->dispatch_remaining)))return false;
    if(c->callback_pending && (!c->callback.id || !valid(&c->callback.request)))return false;
    if(c->event_live) {
        if(!c->active.id || !valid(&c->active.request) ||
           (c->callback_pending && c->callback.id==c->active.id))return false;
    } else if(c->arbiter_owned || c->start_callback_pending || c->programmer_owned || c->uncertain)return false;
    for(unsigned i=0;i<c->count+c->cancel_count;i++) {
        const c3_iso_shadow_node_t *n=i<c->count?&c->pending[i]:&c->canceled[i-c->count];
        if(!n->id || !valid(&n->request) ||
           (c->callback_pending && n->id==c->callback.id) ||
           (c->event_live && n->id==c->active.id))return false;
        for(unsigned j=0;j<i;j++) {
            const c3_iso_shadow_node_t *p=j<c->count?&c->pending[j]:&c->canceled[j-c->count];
            if(n->id==p->id)return false;
        }
    }
    return true;
}
C3_SCHED_RT bool  c3_iso_shadow_calendar_init(c3_iso_shadow_calendar_t *c,uint32_t gen)
{
    if(!c || !gen)return false;
    *c=(c3_iso_shadow_calendar_t){.generation=gen,.revision=1};return true;
}
static C3_SCHED_RT bool candidate_unused(const c3_iso_shadow_calendar_t *c,const c3_iso_shadow_node_t *n)
{
    if(!n||n->id<=c->last_id)return false;
    for(unsigned i=0;i<c->count;i++)if(c->pending[i].id==n->id)return false;
    for(unsigned i=0;i<c->cancel_count;i++)if(c->canceled[i].id==n->id)return false;
    return true;
}
C3_SCHED_RT bool  c3_iso_shadow_calendar_propose(const c3_iso_shadow_calendar_t *c,
    const c3_iso_shadow_node_t *n,uint8_t mode,uint32_t latest,uint32_t now_c,
    uint32_t now_f,uint8_t delay,c3_iso_shadow_proposal_t *out)
{
    if(!calendar_valid(c) || c->uncertain || !candidate_unused(c,n) || !out ||
       overlap(c,sizeof *c,out,sizeof *out) || overlap(n,sizeof *n,out,sizeof *out))return false;
    c3_iso_shadow_proposal_t p={.candidate=*n,.generation=c->generation,
        .revision=c->revision,.mode=mode,.latest_coarse=latest,
        .now_coarse=now_c,.now_fine=now_f,.prog_delay=delay};
    const c3_iso_sched_request_t *active=c->event_live&&c->arbiter_owned?&c->active.request:NULL;
    if(!insert_scan(&n->request,mode,latest,active,NULL,c->pending,c->count,
        now_c,now_f,delay,&p.result))return false;
    *out=p;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_calendar_commit(c3_iso_shadow_calendar_t *c,const c3_iso_shadow_proposal_t *p)
{
    if(!calendar_valid(c) || !p || c->revision==UINT32_MAX ||
       overlap(c,sizeof *c,p,sizeof *p) || p->generation!=c->generation ||
       p->revision!=c->revision)return false;
    c3_iso_shadow_result_t checked;
    const c3_iso_sched_request_t *active=c->event_live&&c->arbiter_owned?&c->active.request:NULL;
    if(c->uncertain||!candidate_unused(c,&p->candidate)||
       !insert_scan(&p->candidate.request,p->mode,p->latest_coarse,active,NULL,c->pending,c->count,
         p->now_coarse,p->now_fine,p->prog_delay,&checked)||checked.decision!=C3_ISO_SHADOW_ALLOW)return false;
    /* Same fresh scan as proposal; never trust caller-editable result fields. */
    const c3_iso_shadow_result_t *r=&checked;
    /* Validate every capacity/index condition BEFORE the first store. Compact
     * kept nodes forward, append victims, then insert backward into that compact
     * prefix. No full calendar copy or fallible operation follows publication. */
    unsigned victims=0;
    for(unsigned i=0;i<c->count;i++)if(r->displaced_mask&(1u<<i))victims++;
    if(r->predecessor_plus_one>c->count||c->count-victims+1u>C3_ISO_SCHED_CAPACITY||
       c->cancel_count+victims>C3_ISO_SCHED_CAPACITY)return false;
    unsigned kept=0,at=0;
    for(unsigned i=0;i<=c->count;i++) {
        if(i==r->predecessor_plus_one)at=kept;
        if(i==c->count)break;
        if(r->displaced_mask&(1u<<i))c->canceled[c->cancel_count++]=c->pending[i];
        else c->pending[kept++]=c->pending[i];
    }
    for(unsigned i=kept;i>at;i--)c->pending[i]=c->pending[i-1];
    c->pending[at]=(c3_iso_shadow_node_t){p->candidate.id,r->adjusted};
    c->count=(uint8_t)(kept+1u);c->last_id=p->candidate.id;++c->revision;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_calendar_cancel_peek(const c3_iso_shadow_calendar_t *c,c3_iso_shadow_node_t *out)
{
    if(!calendar_valid(c) || !out || !c->cancel_count || overlap(c,sizeof *c,out,sizeof *out))return false;
    *out=c->canceled[0];return true;
}
C3_SCHED_RT bool  c3_iso_shadow_calendar_cancel_ack(c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id)
{
    if(!calendar_valid(c) || c->dispatch_open || c->revision==UINT32_MAX || gen!=c->generation ||
       !c->cancel_count || c->canceled[0].id!=id)return false;
    for(unsigned i=1;i<c->cancel_count;i++)c->canceled[i-1]=c->canceled[i];
    --c->cancel_count;++c->revision;return true;
}

C3_SCHED_RT bool  c3_iso_shadow_calendar_cancel(c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id)
{
    if(!calendar_valid(c) || gen!=c->generation || c->revision==UINT32_MAX ||
       c->cancel_count==C3_ISO_SCHED_CAPACITY)return false;
    unsigned i=0;while(i<c->count && c->pending[i].id!=id)++i;
    if(i==c->count)return false;
    c->canceled[c->cancel_count++]=c->pending[i];
    for(unsigned j=i+1;j<c->count;j++)c->pending[j-1]=c->pending[j];
    --c->count;++c->revision;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_calendar_next_generation(c3_iso_shadow_calendar_t *c,uint32_t gen)
{
    if(!calendar_valid(c) || c->count || c->cancel_count || c->dispatch_open ||
       c->callback_pending || c->event_live || gen<=c->generation)return false;
    return c3_iso_shadow_calendar_init(c,gen);
}

C3_SCHED_RT bool  c3_iso_shadow_compare(const c3_iso_shadow_observation_t *o,c3_iso_shadow_comparison_result_t *out)
{
    if(!o || !out || overlap(o,sizeof *o,out,sizeof *out))return false;
    c3_iso_shadow_comparison_result_t r={.classification=C3_ISO_COMPARE_INCOMPLETE};
    if(!o->complete || !o->victim_transfer_observed){*out=r;return true;}
    r.classification=C3_ISO_COMPARE_UNSUPPORTED;
    if(o->count>C3_ISO_SCHED_CAPACITY || o->observed_start_hus>=C3_ISO_SCHED_WRAP ||
       (o->observed_displaced_mask & ~((1u<<o->count)-1u)) ||
       (!o->observed_allowed && o->observed_displaced_mask) ||
       !c3_iso_arbiter_shadow_insert(&o->candidate,o->mode,o->latest_coarse,
          o->has_active?&o->active:NULL,o->pending,o->count,
          o->now_coarse,o->now_fine,o->prog_delay,&r.predicted)) {
        *out=r;return true;
    }
    if((r.predicted.decision==C3_ISO_SHADOW_ALLOW)!=o->observed_allowed)
        r.differences|=C3_ISO_COMPARE_DECISION;
    if(r.predicted.adjusted.start_hus!=o->observed_start_hus)
        r.differences|=C3_ISO_COMPARE_TIME;
    if(r.predicted.displaced_mask!=o->observed_displaced_mask)
        r.differences|=C3_ISO_COMPARE_VICTIMS;
    r.classification=r.differences?C3_ISO_COMPARE_MISMATCH:C3_ISO_COMPARE_MATCH;
    *out=r;return true;
}

C3_SCHED_RT bool  c3_iso_shadow_retry_fields(uint16_t options,uint8_t priority,c3_iso_shadow_retry_fields_t *out)
{
    unsigned remaining=(options>>4)&63u;
    if(!out || !(options>>14) || !remaining)return false;
    *out=(c3_iso_shadow_retry_fields_t){
        .options=(uint16_t)((options & (uint16_t)~0x03f0u)|((remaining-1u)<<4)),
        .priority=(uint8_t)(priority+(options&15u))};
    return true;
}

C3_SCHED_RT bool  c3_iso_shadow_retry_scan(const c3_iso_sched_request_t *candidate,uint16_t options,
    uint32_t latest,const c3_iso_sched_request_t *blockers,unsigned count,
    c3_iso_shadow_retry_result_t *out)
{
    if(!valid(candidate) || !out || count>C3_ISO_SCHED_CAPACITY ||
       (count && !blockers) || ((options>>14)>=2 && latest>COARSE_MASK) ||
       overlap(candidate,sizeof *candidate,out,sizeof *out) ||
       (count && overlap(blockers,count*sizeof *blockers,out,sizeof *out)))return false;
    for(unsigned i=0;i<count;i++) {
        if(!valid(&blockers[i]) || candidate==&blockers[i])return false;
        if(i) {
            uint64_t a=blockers[i].start_hus,b0=blockers[0].start_hus;
            uint64_t distance=a>=b0?a-b0:C3_ISO_SCHED_WRAP-(b0-a);
            c3_iso_native_relation_t relation;
            if(distance+blockers[i].duration_hus>=C3_ISO_SCHED_WRAP/2u ||
               !c3_iso_scheduler_native_conflict(&blockers[i-1],&blockers[i],&relation) ||
               relation!=C3_ISO_REL_BEFORE)return false;
        }
    }
    c3_iso_shadow_retry_result_t r={.adjusted=*candidate,
        .fields={options,candidate->priority},.decision=C3_ISO_RETRY_INELIGIBLE};
    if(!c3_iso_shadow_retry_fields(options,candidate->priority,&r.fields)) {
        *out=r;return true;
    }
    r.adjusted.priority=r.fields.priority;r.decision=C3_ISO_RETRY_REINSERT;
    for(unsigned i=0;i<count;i++) {
        c3_iso_native_relation_t relation;
        if(!c3_iso_scheduler_native_conflict(&r.adjusted,&blockers[i],&relation))return false;
        ++r.comparisons;
        if(relation==C3_ISO_REL_BEFORE)break;
        if(relation!=C3_ISO_REL_AFTER) {
            shift_after(&r.adjusted,&blockers[i]);
            if(!deadline_ok(&r.adjusted,(uint8_t)(options>>14),latest)) {
                r.decision=C3_ISO_RETRY_DEFERRED;break;
            }
        }
        r.predecessor_plus_one=(uint8_t)(i+1u);
    }
    *out=r;return true;
}

static C3_SCHED_RT bool  retry_pending_valid(const c3_iso_shadow_retry_node_t *nodes,unsigned count)
{
    for(unsigned i=0;i<count;i++) {
        if(!nodes[i].node.id || !valid(&nodes[i].node.request))return false;
        if(i) {
            uint64_t a=nodes[i].node.request.start_hus,b0=nodes[0].node.request.start_hus;
            uint64_t distance=a>=b0?a-b0:C3_ISO_SCHED_WRAP-(b0-a);
            c3_iso_native_relation_t relation;
            if(distance+nodes[i].node.request.duration_hus>=C3_ISO_SCHED_WRAP/2u ||
               !c3_iso_scheduler_native_conflict(&nodes[i-1].node.request,
                   &nodes[i].node.request,&relation) || relation!=C3_ISO_REL_BEFORE)return false;
        }
    }
    return true;
}
C3_SCHED_RT bool  c3_iso_shadow_retry_build(const c3_iso_shadow_retry_node_t *pending,unsigned pc,
    const c3_iso_shadow_retry_node_t *deferred,unsigned dc,c3_iso_shadow_retry_pass_t *out,
    c3_iso_sched_request_t *blockers)
{
    if(!out || !blockers || !pending || !pc || pc>C3_ISO_SCHED_CAPACITY ||
       dc>C3_ISO_SCHED_CAPACITY-pc || (dc && !deferred) ||
       overlap(pending,pc*sizeof *pending,out,sizeof *out) ||
       (dc && overlap(deferred,dc*sizeof *deferred,out,sizeof *out)) ||
       overlap(out,sizeof *out,blockers,C3_ISO_SCHED_CAPACITY*sizeof *blockers) ||
       overlap(pending,pc*sizeof *pending,blockers,C3_ISO_SCHED_CAPACITY*sizeof *blockers) ||
       (dc && overlap(deferred,dc*sizeof *deferred,blockers,C3_ISO_SCHED_CAPACITY*sizeof *blockers)) ||
       !retry_pending_valid(pending,pc))return false;
    for(unsigned i=0;i<pc+dc;i++) {
        const c3_iso_shadow_retry_node_t *n=i<pc?&pending[i]:&deferred[i-pc];
        if(!n->node.id || !valid(&n->node.request))return false;
        for(unsigned j=0;j<i;j++) {
            const c3_iso_shadow_retry_node_t *b=j<pc?&pending[j]:&deferred[j-pc];
            if(n->node.id==b->node.id)return false;
        }
    }
    c3_iso_shadow_retry_pass_t *r=out;
    *r=(c3_iso_shadow_retry_pass_t){.pending_count=(uint8_t)pc};
    for(unsigned i=0;i<pc;i++)r->pending[i]=pending[i];
    uint32_t inserted_id=pending[0].node.id;
    for(unsigned i=0;i<dc;i++) {
        unsigned base=0;
        while(base<r->pending_count && r->pending[base].node.id!=inserted_id)++base;
        if(base==r->pending_count)return false;
        unsigned count=r->pending_count-base;
        for(unsigned j=0;j<count;j++)blockers[j]=r->pending[base+j].node.request;
        c3_iso_shadow_retry_result_t one;
        if(!c3_iso_shadow_retry_scan(&deferred[i].node.request,deferred[i].options,
            deferred[i].latest_coarse,blockers,count,&one))return false;
        c3_iso_shadow_retry_node_t node=deferred[i];
        node.node.request=one.adjusted;node.options=one.fields.options;
        ++r->processed;
        if(one.decision!=C3_ISO_RETRY_REINSERT) {
            r->deferred[r->deferred_count++]=node;continue;
        }
        unsigned at=base+one.predecessor_plus_one;
        for(unsigned j=r->pending_count;j>at;j--)r->pending[j]=r->pending[j-1];
        r->pending[at]=node;++r->pending_count;++r->reinserted;
        if(!retry_pending_valid(r->pending,r->pending_count))return false;
    }
    r->software_interrupt_needed=r->deferred_count!=0;
    return true;
}

C3_SCHED_RT bool c3_iso_shadow_retry_pass(const c3_iso_shadow_retry_node_t *pending,unsigned pc,
    const c3_iso_shadow_retry_node_t *deferred,unsigned dc,c3_iso_shadow_retry_pass_t *out)
{
    if(!out||(pc&&pending&&overlap(pending,pc*sizeof *pending,out,sizeof *out))||
       (dc&&deferred&&overlap(deferred,dc*sizeof *deferred,out,sizeof *out)))return false;
    c3_iso_shadow_retry_pass_t scratch;c3_iso_sched_request_t blockers[C3_ISO_SCHED_CAPACITY];
    if(!c3_iso_shadow_retry_build(pending,pc,deferred,dc,&scratch,blockers))return false;
    *out=scratch;return true;
}

C3_SCHED_RT bool  c3_iso_shadow_dispatch_begin(c3_iso_shadow_calendar_t *c)
{
    if(!calendar_valid(c) || c->dispatch_open || c->revision==UINT32_MAX)return false;
    c->dispatch_open=true;c->dispatch_remaining=c->cancel_count;++c->revision;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_dispatch_take(c3_iso_shadow_calendar_t *c,c3_iso_shadow_node_t *out)
{
    if(!calendar_valid(c) || !out || overlap(c,sizeof *c,out,sizeof *out) ||
       !c->dispatch_open || c->callback_pending || !c->dispatch_remaining ||
       !c->cancel_count || c->revision==UINT32_MAX)return false;
    c->callback=c->canceled[0];c->callback_pending=true;
    for(unsigned i=1;i<c->cancel_count;i++)c->canceled[i-1]=c->canceled[i];
    --c->cancel_count;--c->dispatch_remaining;++c->revision;
    *out=c->callback;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_dispatch_complete(c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id)
{
    if(!calendar_valid(c) || !c->dispatch_open || !c->callback_pending ||
       c->revision==UINT32_MAX || gen!=c->generation || id!=c->callback.id)return false;
    c->callback_pending=false;c->callback=(c3_iso_shadow_node_t){0};++c->revision;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_dispatch_end(c3_iso_shadow_calendar_t *c)
{
    if(!calendar_valid(c) || !c->dispatch_open || c->callback_pending ||
       c->dispatch_remaining || c->revision==UINT32_MAX)return false;
    c->dispatch_open=false;++c->revision;return true;
}

C3_SCHED_RT bool c3_iso_shadow_prepare_raw(uint32_t anchor,uint32_t fine,
    uint32_t now_c,uint32_t now_f,uint8_t delay,c3_iso_shadow_prepare_t *out)
{
    if(!out || anchor>COARSE_MASK || fine>=625u || now_c>COARSE_MASK || now_f>=625u)return false;
    uint32_t target_c=(anchor-delay)&COARSE_MASK;
    uint32_t late_c=(target_c+1u)&COARSE_MASK;
    c3_iso_shadow_prepare_t result;
    /* Preserve strict ROM comparisons at 0x40030040..5e and e0..f8. */
    if(((late_c-now_c)&COARSE_MASK)>0x07fffffeu ||
       (late_c==now_c && fine<now_f))result=C3_ISO_PREPARE_LATE;
    else {
        uint32_t early_c=(target_c-1u)&COARSE_MASK;
        if(((early_c-now_c)&COARSE_MASK)>0x07fffffeu ||
           (early_c==now_c && now_f>=fine))result=C3_ISO_PREPARE_DUE;
        else result=C3_ISO_PREPARE_WAIT;
    }
    *out=result;return true;
}
C3_SCHED_RT bool c3_iso_shadow_prepare_classify(const c3_iso_sched_request_t *node,
    uint32_t now_c,uint32_t now_f,uint8_t delay,c3_iso_shadow_prepare_t *out)
{
    if(!valid(node) || !out || overlap(node,sizeof *node,out,sizeof *out))return false;
    uint32_t anchor,fine;split_hus(node->start_hus,&anchor,&fine);
    return c3_iso_shadow_prepare_raw(anchor,fine,now_c,now_f,delay,out);
}


static C3_SCHED_RT bool  timer_for_head(uint32_t generation,uint32_t revision,
    const c3_iso_shadow_node_t *head,uint32_t now_c,uint32_t now_f,uint8_t delay,
    c3_iso_shadow_timer_plan_t *out)
{
    c3_iso_shadow_timer_plan_t r={.generation=generation,.revision=revision,
        .has_head=head!=NULL};
    uint32_t sc=0,sf=0;
    if(head)split_hus(head->request.start_hus,&sc,&sf);
    if(!c3_iso_scheduler_native_timer_target(now_c,now_f,r.has_head,
        sc,sf,delay,&r.target))return false;
    if(head) {
        r.head_id=head->id;
        if(!c3_iso_shadow_prepare_classify(&head->request,now_c,now_f,
            delay,&r.head_timing))return false;
    }
    *out=r;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_timer_plan(const c3_iso_shadow_calendar_t *c,uint32_t now_c,
    uint32_t now_f,uint8_t delay,c3_iso_shadow_timer_plan_t *out)
{
    if(!calendar_valid(c) || !out || overlap(c,sizeof *c,out,sizeof *out))return false;
    return timer_for_head(c->generation,c->revision,c->count?&c->pending[0]:NULL,
        now_c,now_f,delay,out);
}

C3_SCHED_RT bool  c3_iso_shadow_timer_validate(const c3_iso_shadow_calendar_t *c,
    const c3_iso_shadow_timer_plan_t *plan,uint32_t now_c,uint32_t now_f,uint8_t delay)
{
    if(!calendar_valid(c) || !plan || c->uncertain ||
       overlap(c,sizeof *c,plan,sizeof *plan))return false;
    c3_iso_shadow_timer_plan_t fresh;
    if(!c3_iso_shadow_timer_plan(c,now_c,now_f,delay,&fresh))return false;
    if(fresh.has_head && fresh.head_timing!=C3_ISO_PREPARE_WAIT)return false;
    return plan->generation==fresh.generation && plan->revision==fresh.revision &&
        plan->head_id==fresh.head_id && plan->has_head==fresh.has_head &&
        plan->head_timing==fresh.head_timing &&
        plan->target.coarse==fresh.target.coarse && plan->target.fine==fresh.target.fine;
}

static C3_SCHED_RT bool  active_receipt(const c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id)
{
    return calendar_valid(c) && c->revision!=UINT32_MAX && c->event_live &&
        gen==c->generation && id==c->active.id && !c->uncertain;
}
static C3_SCHED_RT void  release_event_if_done(c3_iso_shadow_calendar_t *c)
{
    if(!c->arbiter_owned && !c->start_callback_pending && !c->programmer_owned && !c->uncertain) {
        c->event_live=false;c->active=(c3_iso_shadow_node_t){0};
    }
}
C3_SCHED_RT bool  c3_iso_shadow_prepare_take(c3_iso_shadow_calendar_t *c,uint32_t now_c,
    uint32_t now_f,uint8_t delay,c3_iso_shadow_node_t *out)
{
    if(!calendar_valid(c) || !out || overlap(c,sizeof *c,out,sizeof *out) ||
       !c->count || c->event_live || c->revision==UINT32_MAX)return false;
    c3_iso_shadow_prepare_t timing;
    if(!c3_iso_shadow_prepare_classify(&c->pending[0].request,now_c,now_f,delay,&timing) ||
       timing!=C3_ISO_PREPARE_DUE)return false;
    c->active=c->pending[0];c->event_live=true;c->arbiter_owned=true;
    c->start_callback_pending=true;
    for(unsigned i=1;i<c->count;i++)c->pending[i-1]=c->pending[i];
    --c->count;++c->revision;*out=c->active;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_start_complete(c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id,
    c3_iso_shadow_publication_t publication)
{
    if(!active_receipt(c,gen,id) || !c->start_callback_pending ||
       publication<C3_ISO_PUBLICATION_NONE || publication>C3_ISO_PUBLICATION_UNKNOWN)return false;
    c->start_callback_pending=false;
    c->programmer_owned=publication==C3_ISO_PUBLICATION_CONFIRMED;
    c->uncertain=publication==C3_ISO_PUBLICATION_UNKNOWN;
    release_event_if_done(c);
    ++c->revision;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_active_removed(c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id)
{
    if(!active_receipt(c,gen,id) || !c->arbiter_owned)return false;
    c->arbiter_owned=false;release_event_if_done(c);++c->revision;return true;
}
C3_SCHED_RT bool  c3_iso_shadow_program_retired(c3_iso_shadow_calendar_t *c,uint32_t gen,uint32_t id)
{
    if(!active_receipt(c,gen,id) || c->start_callback_pending || !c->programmer_owned)return false;
    c->programmer_owned=false;release_event_if_done(c);++c->revision;return true;
}

C3_SCHED_RT bool  c3_iso_shadow_step(c3_iso_shadow_calendar_t *c,uint32_t now_c,
    uint32_t now_f,uint8_t delay,c3_iso_shadow_step_result_t *out)
{
    if(!calendar_valid(c) || !out || overlap(c,sizeof *c,out,sizeof *out))return false;
    c3_iso_shadow_step_result_t r={0};
    if(!c3_iso_shadow_timer_plan(c,now_c,now_f,delay,&r.timer))return false;
    r.cancellation_needed=c->cancel_count!=0;
    if(c->event_live || c->dispatch_open) {
        r.action=C3_ISO_STEP_BUSY;*out=r;return true;
    }
    unsigned consumed=0;
    if(r.timer.has_head && r.timer.head_timing==C3_ISO_PREPARE_LATE) {
        if(c->cancel_count==C3_ISO_SCHED_CAPACITY || c->revision==UINT32_MAX)return false;
        if(c->count>1u) {
            c3_iso_shadow_prepare_t second;
            if(!c3_iso_shadow_prepare_classify(&c->pending[1].request,now_c,now_f,delay,&second))return false;
            if(second==C3_ISO_PREPARE_LATE) {
                r.action=C3_ISO_STEP_DOUBLE_LATE;*out=r;return true;
            }
        }
        r.deferred_id=c->pending[0].id;r.cancellation_needed=true;consumed=1;
    }
    bool start=false;
    if(consumed==c->count)r.action=C3_ISO_STEP_IDLE;
    else {
        c3_iso_shadow_prepare_t timing;
        if(!c3_iso_shadow_prepare_classify(&c->pending[consumed].request,
            now_c,now_f,delay,&timing))return false;
        start=timing==C3_ISO_PREPARE_DUE;
        if(!start && timing!=C3_ISO_PREPARE_WAIT)return false;
        r.action=start?C3_ISO_STEP_START:C3_ISO_STEP_WAIT;
        if(start)r.start=c->pending[consumed++];
    }
    /* Prevalidate every fallible operation before mutation. This avoids copying
     * the complete calendar onto a compact logger stack while retaining the
     * same transactional contract. Single serialized caller; no callbacks here. */
    if(c->revision>UINT32_MAX-consumed ||
       !timer_for_head(c->generation,c->revision+consumed,
           consumed<c->count?&c->pending[consumed]:NULL,now_c,now_f,delay,&r.timer))return false;
    if(r.deferred_id)c->canceled[c->cancel_count++]=c->pending[0];
    if(start) {
        c->active=r.start;c->event_live=true;c->arbiter_owned=true;
        c->start_callback_pending=true;
    }
    for(unsigned i=consumed;i<c->count;++i)c->pending[i-consumed]=c->pending[i];
    c->count-=(uint8_t)consumed;c->revision+=consumed;
    *out=r;return true;
}

C3_SCHED_RT c3_iso_shadow_comparison_t  c3_iso_shadow_noop_replay(const c3_iso_shadow_noop_receipt_t *o,
    c3_iso_shadow_calendar_t *scratch)
{
    if(!o || !scratch || overlap(o,sizeof *o,scratch,sizeof *scratch))return C3_ISO_COMPARE_UNSUPPORTED;
    if(o->kind!=1u || !o->retired)return C3_ISO_COMPARE_INCOMPLETE;
    if(!o->object || o->requested_coarse>COARSE_MASK || o->requested_fine>=625 ||
       o->callback_coarse>COARSE_MASK || o->callback_fine>=625 ||
       o->duration_hus<625 || o->duration_hus>400000 ||
       o->queue_before>0xffffffu || o->queue_after>0xffffffu)return C3_ISO_COMPARE_UNSUPPORTED;
    uint32_t q=o->queue_before;
    if(o->insert_rc || o->remove_rc || o->active_before!=o->object || o->active_after ||
       (q>>16) || (q&255u)>=16 || ((q>>8)&255u)!=(q&255u) || q!=o->queue_after)
        return C3_ISO_COMPARE_MISMATCH;
    /* Seed from observed start identity, not an invented native insert snapshot.
     * IDs/generation are replay-local and not native generation evidence. */
    c3_iso_shadow_calendar_init(scratch,1);
    scratch->pending[0]=(c3_iso_shadow_node_t){.id=1,.request={
        .start_hus=(uint64_t)o->requested_coarse*625u+o->requested_fine,
        .duration_hus=o->duration_hus}};
    scratch->count=1;scratch->last_id=1;
    /* Callback samples time after native ISR selection. Outside DUE may be
     * observation delay, so it cannot establish a native timing mismatch. */
    c3_iso_shadow_prepare_t timing;
    if(!c3_iso_shadow_prepare_classify(&scratch->pending[0].request,
        o->callback_coarse,o->callback_fine,o->prog_delay,&timing) ||
       timing!=C3_ISO_PREPARE_DUE)return C3_ISO_COMPARE_INCOMPLETE;
    c3_iso_shadow_step_result_t step;
    if(!c3_iso_shadow_step(scratch,o->callback_coarse,o->callback_fine,o->prog_delay,&step) ||
       step.action!=C3_ISO_STEP_START || step.start.id!=1u || step.deferred_id ||
       !c3_iso_shadow_start_complete(scratch,1,1,C3_ISO_PUBLICATION_NONE) ||
       !c3_iso_shadow_active_removed(scratch,1,1) || scratch->event_live)
        return C3_ISO_COMPARE_MISMATCH;
    return C3_ISO_COMPARE_MATCH;
}

C3_SCHED_RT c3_iso_shadow_comparison_t  c3_iso_shadow_rx_replay(const c3_iso_shadow_rx_receipt_t *o,
    c3_iso_shadow_calendar_t *scratch)
{
    if(!o || !scratch || overlap(o,sizeof *o,scratch,sizeof *scratch))return C3_ISO_COMPARE_UNSUPPORTED;
    if(!o->complete || !o->eof_seen || !o->retired)return C3_ISO_COMPARE_INCOMPLETE;
    if(!valid(&o->request) || !o->object || !o->expected_callback || !o->expected_token ||
       o->callback_coarse>COARSE_MASK || o->callback_fine>=625 ||
       o->publication_slot>=16 || o->pop_slot>=16)return C3_ISO_COMPARE_UNSUPPORTED;
    /* Only the current single-job diagnostic subset is comparable here. */
    if(o->publish_before.count || o->publish_after.count!=1 || o->pop_before.count!=1 ||
       (o->remove_after && o->remove_after!=o->object))return C3_ISO_COMPARE_UNSUPPORTED;
    const c3_queue_retirement_t *b=&o->publish_before,*a=&o->publish_after;
    if(b->consumer>=16 || b->producer>=16 || b->consumer!=b->producer || b->valid ||
       o->publication_slot!=b->producer || a->consumer!=b->consumer ||
       a->producer!=((b->producer+1u)&15u) || a->valid!=1 ||
       o->published_callback!=o->expected_callback || o->pop_callback!=o->expected_callback ||
       o->published_token!=o->expected_token || o->pop_token!=o->expected_token ||
       o->remove_rc || o->remove_before!=o->object || o->remove_after ||
       o->pop_slot!=o->publication_slot || o->pop_before.consumer!=a->consumer ||
       o->pop_before.producer!=a->producer ||
       !c3_queue_retirement_matches(o->pop_before,o->pop_after))return C3_ISO_COMPARE_MISMATCH;
    c3_iso_shadow_calendar_init(scratch,1);
    scratch->pending[0]=(c3_iso_shadow_node_t){1,o->request};
    scratch->count=1;scratch->last_id=1;
    c3_iso_shadow_prepare_t timing;
    if(!c3_iso_shadow_prepare_classify(&o->request,o->callback_coarse,o->callback_fine,
        o->prog_delay,&timing) || timing!=C3_ISO_PREPARE_DUE)return C3_ISO_COMPARE_INCOMPLETE;
    c3_iso_shadow_step_result_t step;
    if(!c3_iso_shadow_step(scratch,o->callback_coarse,o->callback_fine,o->prog_delay,&step) ||
       step.action!=C3_ISO_STEP_START || step.start.id!=1u || step.deferred_id ||
       !c3_iso_shadow_start_complete(scratch,1,1,C3_ISO_PUBLICATION_CONFIRMED) ||
       !c3_iso_shadow_active_removed(scratch,1,1) || !scratch->event_live ||
       !c3_iso_shadow_program_retired(scratch,1,1) || scratch->event_live)
        return C3_ISO_COMPARE_MISMATCH;
    return C3_ISO_COMPARE_MATCH;
}
