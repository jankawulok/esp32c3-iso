#include "c3_iso_scheduler.h"
#include <stddef.h>
#include <string.h>
#include "c3_iso_sched_metrics.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define SCHED_IRAM IRAM_ATTR
#else
#define SCHED_IRAM
#endif

static int64_t SCHED_IRAM delta(uint64_t a,uint64_t b)
{
    uint64_t d=a>=b?a-b:C3_ISO_SCHED_WRAP-(b-a);
    return d>=C3_ISO_SCHED_WRAP/2u?(int64_t)d-(int64_t)C3_ISO_SCHED_WRAP:(int64_t)d;
}
static bool SCHED_IRAM interval(uint64_t start,uint32_t duration,uint64_t now)
{
    if(start>=C3_ISO_SCHED_WRAP || duration<625u || duration>400000u)return false;
    int64_t d=delta(start,now);
    return d>-(int64_t)(C3_ISO_SCHED_WRAP/2u) &&
        d+(int64_t)duration<(int64_t)(C3_ISO_SCHED_WRAP/2u);
}
static bool SCHED_IRAM overlaps(uint64_t a,uint32_t al,uint64_t b,uint32_t bl,uint64_t now)
{
    int64_t x=delta(a,now),y=delta(b,now);
    return x<y+(int64_t)bl && y<x+(int64_t)al;
}
static c3_iso_sched_entry_t * SCHED_IRAM find(c3_iso_scheduler_t *s,uint32_t g,uint32_t token)
{
    if(!s || s->generation!=g || !g || !token || s->count>C3_ISO_SCHED_CAPACITY)return NULL;
    for(unsigned i=0;i<s->count;++i)if(s->entries[i].request.token==token)return &s->entries[i];
    return NULL;
}
bool SCHED_IRAM c3_iso_scheduler_native_earliest(uint32_t c,uint32_t f,uint8_t delay,uint64_t *out)
{
    if(!out || c>0x0fffffffu || f>624u)return false;
    uint64_t value=(uint64_t)c*625u+f+(uint32_t)delay*625u+1000u;
    *out=value>=C3_ISO_SCHED_WRAP?value-C3_ISO_SCHED_WRAP:value;
    return true;
}
bool SCHED_IRAM c3_iso_scheduler_native_timer_target(uint32_t c,uint32_t f,
    bool pending,uint32_t pc,uint32_t pf,uint8_t delay,c3_iso_timer_target_t *out)
{
    if(!out || c>0x0fffffffu || f>624u ||
       (pending && (pc>0x0fffffffu || pf>624u)))return false;
    c3_iso_timer_target_t result={UINT32_MAX,0u};
    if(pending) {
        uint32_t minimum_c=c,minimum_f=f+400u;
        if(minimum_f>624u){minimum_f-=625u;minimum_c=(minimum_c+1u)&0x0fffffffu;}
        uint32_t wanted_c=(pc-delay)&0x0fffffffu;
        uint32_t distance=(wanted_c-minimum_c)&0x0fffffffu;
        /* Preserve the native strict0x07ffffff coarse comparison. No inferred
         * half-wrap convention is substituted at this boundary. */
        if(distance>=0x07ffffffu)result=(c3_iso_timer_target_t){minimum_c,minimum_f};
        else result=(c3_iso_timer_target_t){wanted_c,
            wanted_c==minimum_c && pf<minimum_f?minimum_f:pf};
    }
    *out=result;return true;
}
static void SCHED_IRAM split_hus(uint64_t hus,uint32_t *coarse,uint32_t *fine)
{
    uint32_t hi=(uint32_t)(hus>>16);
    uint32_t q_hi=hi/625u,r_hi=hi%625u;
    uint32_t rem=(r_hi<<16)|(uint32_t)(hus&0xffffu);
    uint32_t q_lo=rem/625u;
    *coarse=(q_hi<<16)+q_lo;
    *fine=rem-q_lo*625u;
}
bool SCHED_IRAM c3_iso_scheduler_native_conflict(const c3_iso_sched_request_t *a,
    const c3_iso_sched_request_t *b,c3_iso_native_relation_t *out)
{
    if(!a || !b || !out || a->start_hus>=C3_ISO_SCHED_WRAP || b->start_hus>=C3_ISO_SCHED_WRAP ||
       a->duration_hus<625u || a->duration_hus>400000u ||
       b->duration_hus<625u || b->duration_hus>400000u)return false;
    uint32_t ac,af,bc,bf;split_hus(a->start_hus,&ac,&af);split_hus(b->start_hus,&bc,&bf);(void)af;(void)bf;
    uint32_t coarse_distance=(bc-ac)&0x0fffffffu;
    if(coarse_distance==0x08000000u)return false;
    int64_t start=delta(b->start_hus,a->start_hus);
    int64_t end=start+b->duration_hus;
    c3_iso_native_relation_t result;
    if(start>0) {
        if(a->duration_hus<=start)result=C3_ISO_REL_BEFORE;
        else result=a->duration_hus>end?C3_ISO_REL_CONTAINS:C3_ISO_REL_OVERLAP_RIGHT;
    } else {
        if(end<=0)result=C3_ISO_REL_AFTER;
        else result=a->duration_hus<=end?C3_ISO_REL_CONTAINED:C3_ISO_REL_OVERLAP_LEFT;
    }
    *out=result;return true;
}
bool SCHED_IRAM c3_iso_scheduler_native_pair_action(c3_iso_native_relation_t relation,
    uint8_t candidate_priority,uint8_t existing_priority,bool active,
    uint8_t mode,c3_iso_native_pair_action_t *out)
{
    if(!out || relation<C3_ISO_REL_BEFORE || relation>C3_ISO_REL_AFTER || mode>3u)return false;
    c3_iso_native_pair_action_t result;
    if(relation==C3_ISO_REL_BEFORE)result=C3_ISO_PAIR_STOP_BEFORE;
    else if(relation==C3_ISO_REL_AFTER)result=C3_ISO_PAIR_WALK_AFTER;
    else if(candidate_priority>existing_priority && !active)
        result=relation==C3_ISO_REL_OVERLAP_RIGHT || relation==C3_ISO_REL_CONTAINED?
            C3_ISO_PAIR_DISPLACE_STOP:C3_ISO_PAIR_DISPLACE_WALK;
    else if(mode)result=C3_ISO_PAIR_SHIFT;
    else if(candidate_priority>existing_priority && active && relation==C3_ISO_REL_CONTAINED)
        result=C3_ISO_PAIR_ACTIVE_STOP;
    else if(candidate_priority>existing_priority && active && relation==C3_ISO_REL_OVERLAP_LEFT)
        result=C3_ISO_PAIR_ACTIVE_WALK;
    else result=C3_ISO_PAIR_REFUSE;
    *out=result;return true;
}
static bool SCHED_IRAM regions_overlap(const void *a,size_t an,const void *b,size_t bn)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x<=y?y-x<an:x-y<bn;
}
bool SCHED_IRAM c3_iso_scheduler_load_workspace(c3_iso_scheduler_t *s,uint32_t g,
    const c3_iso_sched_request_t *r,unsigned count,
    const c3_iso_sched_block_t *b,unsigned blocks,uint64_t now,uint32_t lead,c3_iso_scheduler_t *workspace)
{
#if C3_CIS_RE_ISO_SCHED_METRICS
    uint32_t metric_begin=c3_iso_metric_begin();
#define LOAD_RETURN(value) do {bool result=(value);c3_iso_metric_end(C3_METRIC_LOAD,metric_begin);return result;}while(0)
#else
#define LOAD_RETURN(value) return (value)
#endif
    if(!s || !g || (s->generation && (uint32_t)(g-s->generation)>=0x80000000u) ||
       g==s->generation || !r || !count || count>C3_ISO_SCHED_CAPACITY ||
       blocks>C3_ISO_SCHED_BLOCKS || (blocks && !b) || now>=C3_ISO_SCHED_WRAP ||
       s->count>C3_ISO_SCHED_CAPACITY)LOAD_RETURN(false);
    if(!workspace || regions_overlap(workspace,sizeof(*workspace),s,sizeof(*s)) ||
       regions_overlap(workspace,sizeof(*workspace),r,count*sizeof(*r)) ||
       (blocks && regions_overlap(workspace,sizeof(*workspace),b,blocks*sizeof(*b))))LOAD_RETURN(false);
    /* One live radio: do not prepare another batch over any unresolved owner. */
    for(unsigned i=0;i<s->count;++i)
        if(s->entries[i].state<C3_ISO_JOB_PENDING || s->entries[i].state>C3_ISO_JOB_UNCERTAIN ||
           s->entries[i].state==C3_ISO_JOB_PUBLISHED || s->entries[i].state==C3_ISO_JOB_ACTIVE || s->entries[i].state==C3_ISO_JOB_DISPATCHED ||
           s->entries[i].state==C3_ISO_JOB_UNCERTAIN)LOAD_RETURN(false);
    for(unsigned j=0;j<blocks;++j)if(!interval(b[j].start_hus,b[j].duration_hus,now))LOAD_RETURN(false);
    c3_iso_scheduler_t *next=workspace;
    memset(next,0,sizeof(*next));next->generation=g;next->count=(uint8_t)count;
    for(unsigned i=0;i<count;++i) {
        if(!r[i].token || r[i].bis>2u || r[i].copy>2u || (!r[i].bis && r[i].copy) ||
           r[i].payload_count>=(UINT64_C(1)<<39) ||
           !interval(r[i].start_hus,r[i].duration_hus,now))LOAD_RETURN(false);
        for(unsigned j=0;j<i;++j)
            if(r[i].token==r[j].token ||
               (r[i].bis==r[j].bis && r[i].copy==r[j].copy && r[i].payload_count==r[j].payload_count) ||
               overlaps(r[i].start_hus,r[i].duration_hus,r[j].start_hus,r[j].duration_hus,now))LOAD_RETURN(false);
        next->entries[i].request=r[i];next->entries[i].state=C3_ISO_JOB_PENDING;
        if(delta(r[i].start_hus,now)<(int64_t)lead)next->entries[i].state=C3_ISO_JOB_EXPIRED;
        else for(unsigned j=0;j<blocks;++j)
            if(overlaps(r[i].start_hus,r[i].duration_hus,b[j].start_hus,b[j].duration_hus,now)) {
                next->entries[i].state=C3_ISO_JOB_BLOCKED;break;
            }
    }
    *s=*next;LOAD_RETURN(true);
}
#undef LOAD_RETURN
bool SCHED_IRAM c3_iso_scheduler_load(c3_iso_scheduler_t *s,uint32_t g,
    const c3_iso_sched_request_t *r,unsigned count,
    const c3_iso_sched_block_t *b,unsigned blocks,uint64_t now,uint32_t lead)
{
    c3_iso_scheduler_t workspace;
    return c3_iso_scheduler_load_workspace(s,g,r,count,b,blocks,now,lead,&workspace);
}
bool SCHED_IRAM c3_iso_scheduler_peek(c3_iso_scheduler_t *s,uint64_t now,uint32_t lead,c3_iso_sched_request_t *out)
{
    if(!s || !out || !s->generation || s->count>C3_ISO_SCHED_CAPACITY || now>=C3_ISO_SCHED_WRAP)return false;
    for(unsigned i=0;i<s->count;++i)if(s->entries[i].state==C3_ISO_JOB_UNCERTAIN)return false;
    c3_iso_sched_entry_t *best=NULL;int64_t best_delta=0;
    for(unsigned i=0;i<s->count;++i) {
        c3_iso_sched_entry_t *e=&s->entries[i];
        if(e->state!=C3_ISO_JOB_PENDING)continue;
        int64_t d=delta(e->request.start_hus,now);
        if(d<(int64_t)lead){e->state=C3_ISO_JOB_EXPIRED;continue;}
        if(!best || d<best_delta || (d==best_delta &&
           (e->request.priority>best->request.priority ||
            (e->request.priority==best->request.priority && e->request.token<best->request.token)))) {
            best=e;best_delta=d;
        }
    }
    if(!best)return false;
    *out=best->request;return true;
}
bool SCHED_IRAM c3_iso_scheduler_publish(c3_iso_scheduler_t *s,uint32_t g,uint32_t t)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || e->state!=C3_ISO_JOB_PENDING)return false;
    for(unsigned i=0;i<s->count;++i)if(s->entries[i].state==C3_ISO_JOB_UNCERTAIN)return false;
    e->state=C3_ISO_JOB_PUBLISHED;return true;
}
bool SCHED_IRAM c3_iso_scheduler_publish_at(c3_iso_scheduler_t *s,uint32_t g,uint32_t t,
    uint64_t now,uint32_t lead)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || e->state!=C3_ISO_JOB_PENDING || now>=C3_ISO_SCHED_WRAP)return false;
    for(unsigned i=0;i<s->count;++i)if(s->entries[i].state==C3_ISO_JOB_UNCERTAIN)return false;
    if(delta(e->request.start_hus,now)<(int64_t)lead) {
        e->state=C3_ISO_JOB_EXPIRED;return false;
    }
    return c3_iso_scheduler_publish(s,g,t);
}
bool SCHED_IRAM c3_iso_scheduler_activate(c3_iso_scheduler_t *s,uint32_t g,uint32_t t)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || e->state!=C3_ISO_JOB_PUBLISHED)return false;
    for(unsigned i=0;i<s->count;++i)
        if(s->entries[i].state==C3_ISO_JOB_ACTIVE || s->entries[i].state==C3_ISO_JOB_DISPATCHED || s->entries[i].state==C3_ISO_JOB_UNCERTAIN)return false;
    e->state=C3_ISO_JOB_ACTIVE;return true;
}
bool SCHED_IRAM c3_iso_scheduler_dispatch(c3_iso_scheduler_t *s,uint32_t g,uint32_t t)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || e->state!=C3_ISO_JOB_PUBLISHED)return false;
    for(unsigned i=0;i<s->count;++i)
        if(s->entries[i].state==C3_ISO_JOB_ACTIVE || s->entries[i].state==C3_ISO_JOB_UNCERTAIN)return false;
    e->state=C3_ISO_JOB_DISPATCHED;return true;
}
bool SCHED_IRAM c3_iso_scheduler_uncertain(c3_iso_scheduler_t *s,uint32_t g,uint32_t t)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || (e->state!=C3_ISO_JOB_PENDING && e->state!=C3_ISO_JOB_PUBLISHED && e->state!=C3_ISO_JOB_ACTIVE &&
                   e->state!=C3_ISO_JOB_DISPATCHED))return false;
    e->state=C3_ISO_JOB_UNCERTAIN;return true;
}
bool SCHED_IRAM c3_iso_scheduler_retire(c3_iso_scheduler_t *s,uint32_t g,uint32_t t,bool receipt)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || !receipt || (e->state!=C3_ISO_JOB_PUBLISHED && e->state!=C3_ISO_JOB_ACTIVE &&
                         e->state!=C3_ISO_JOB_DISPATCHED && e->state!=C3_ISO_JOB_UNCERTAIN))return false;
    e->state=C3_ISO_JOB_RETIRED;return true;
}
bool SCHED_IRAM c3_iso_scheduler_cancel(c3_iso_scheduler_t *s,uint32_t g,uint32_t t)
{
    c3_iso_sched_entry_t *e=find(s,g,t);
    if(!e || e->state!=C3_ISO_JOB_PENDING)return false;
    e->state=C3_ISO_JOB_CANCELED;return true;
}
bool SCHED_IRAM c3_iso_scheduler_abandon(c3_iso_scheduler_t *s,uint32_t g)
{
    if(!s || !g || s->generation!=g || !s->count || s->count>C3_ISO_SCHED_CAPACITY)return false;
    for(unsigned i=0;i<s->count;++i) {
        c3_iso_job_state_t state=s->entries[i].state;
        if(state<C3_ISO_JOB_PENDING || state>C3_ISO_JOB_UNCERTAIN ||
           state==C3_ISO_JOB_PUBLISHED || state==C3_ISO_JOB_ACTIVE || state==C3_ISO_JOB_DISPATCHED || state==C3_ISO_JOB_UNCERTAIN)
            return false;
    }
    for(unsigned i=0;i<s->count;++i)
        if(s->entries[i].state==C3_ISO_JOB_PENDING)s->entries[i].state=C3_ISO_JOB_CANCELED;
    return true;
}
unsigned SCHED_IRAM c3_iso_scheduler_cancel_copies(c3_iso_scheduler_t *s,uint32_t g,uint8_t bis,uint64_t payload)
{
    if(!s || s->generation!=g || !g || bis<1u || bis>2u || s->count>C3_ISO_SCHED_CAPACITY)return 0;
    unsigned count=0;
    for(unsigned i=0;i<s->count;++i) {
        c3_iso_sched_entry_t *e=&s->entries[i];
        if(e->state==C3_ISO_JOB_PENDING && e->request.bis==bis && e->request.payload_count==payload) {
            e->state=C3_ISO_JOB_CANCELED;++count;
        }
    }
    return count;
}

bool SCHED_IRAM c3_iso_scheduler_protect(c3_iso_scheduler_t *s,uint32_t generation,
    const c3_iso_sched_block_t *blocks,unsigned count,uint64_t now)
{
    if(!s || !generation || s->generation!=generation || !s->count ||
       s->count>C3_ISO_SCHED_CAPACITY || count>C3_ISO_SCHED_BLOCKS ||
       (count && !blocks) || now>=C3_ISO_SCHED_WRAP)return false;
    for(unsigned j=0;j<count;++j)
        if(!interval(blocks[j].start_hus,blocks[j].duration_hus,now))return false;
    /* Build only an eight-bit decision mask; do not copy the model on ISR stack. */
    uint8_t blocked=0;
    for(unsigned i=0;i<s->count;++i) {
        const c3_iso_sched_entry_t *e=&s->entries[i];
        if(e->state<C3_ISO_JOB_PENDING || e->state>C3_ISO_JOB_UNCERTAIN)return false;
        for(unsigned j=0;j<count;++j) {
            if(!overlaps(e->request.start_hus,e->request.duration_hus,
                blocks[j].start_hus,blocks[j].duration_hus,now))continue;
            if(e->state==C3_ISO_JOB_PUBLISHED || e->state==C3_ISO_JOB_ACTIVE || e->state==C3_ISO_JOB_DISPATCHED ||
               e->state==C3_ISO_JOB_UNCERTAIN)return false;
            if(e->state==C3_ISO_JOB_PENDING)blocked|=(uint8_t)(1u<<i);
        }
    }
    for(unsigned i=0;i<s->count;++i)
        if(blocked&(1u<<i))s->entries[i].state=C3_ISO_JOB_BLOCKED;
    return true;
}

bool SCHED_IRAM c3_iso_scheduler_split_selection(const c3_iso_scheduler_t *s,uint32_t g,
    uint8_t *first,uint8_t *omitted)
{
    if(!s || !first || !omitted || first==omitted || !g || s->generation!=g || s->count!=7u)return false;
    uint8_t mask=0,selected=0;
    for(unsigned i=0;i<7u;++i) {
        const c3_iso_sched_entry_t *e=&s->entries[i];
        if(e->request.token!=i+1u || e->request.bis!=(i<6u?i/3u+1u:0u) ||
           e->request.copy!=(i<6u?i%3u:0u) ||
           e->request.payload_count!=s->entries[0].request.payload_count)return false;
        if(e->state==C3_ISO_JOB_PENDING)selected|=(uint8_t)(1u<<i);
        else if(e->state==C3_ISO_JOB_EXPIRED || e->state==C3_ISO_JOB_BLOCKED ||
                e->state==C3_ISO_JOB_CANCELED)mask|=(uint8_t)(1u<<i);
        else return false;
    }
    if(!(selected&7u) || !(selected&0x38u) || !(selected&0x40u))return false;
    uint8_t start=0;while(!(selected&(1u<<start)))++start;
    *first=start;*omitted=mask;return true;
}
