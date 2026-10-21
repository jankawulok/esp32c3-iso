#include "c3_split_radio.h"
#if C3_CIS_RE_SPLIT_RESERVATIONS
#include "c3_split_reservation.h"
#include "c3_radio_callback_probe.h"
#include "c3_rx_param_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <inttypes.h>
#include <string.h>
#include "c3_iso_sched_metrics.h"
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
#include "c3_acl_epoch.h"
#endif
#if C3_CIS_RE_ISO_SCHED_DISPATCH
#include "c3_iso_scheduler.h"
extern const uint8_t rwip_prog_delay;
static DRAM_ATTR c3_iso_scheduler_t s_policy,s_policy_workspace;
static DRAM_ATTR c3_iso_sched_request_t s_requests[7];
static DRAM_ATTR uint8_t s_first,s_omitted;
static DRAM_ATTR uint32_t s_policy_batches,s_policy_omitted,s_policy_bad;
static DRAM_ATTR uint32_t s_policy_attempts,s_policy_empty,s_policy_retries,s_native_calls,s_policy_injected;
static DRAM_ATTR uintptr_t s_retry_parent;
#endif
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
#include "c3_native_reject.h"
#include <stdatomic.h>
extern uintptr_t *r_ip_funcs_p,*r_modules_funcs_p;
extern uint8_t sch_prog_env[];
static DRAM_ATTR c3_native_reject_evidence_t s_audit,s_first_proof;
static DRAM_ATTR bool s_audit_ready,s_reject_absent;
static DRAM_ATTR atomic_bool s_proof_ready;
static DRAM_ATTR uint32_t s_native_proven,s_native_injected,s_native_unsupported;
static bool s_proof_logged;
static DRAM_ATTR atomic_bool s_rom_verified,s_rom_checked,s_rom_verifying;
static uint64_t s_rom_signature;
static uint8_t rom_byte(uintptr_t address)
{
    /* Aligned instruction-ROM data access; extraction avoids unaligned reads. */
    uint32_t word=*(const volatile uint32_t *)(address&~(uintptr_t)3u);
    return (uint8_t)(word>>((address&3u)*8u));
}
static void audit_verify_rom(void)
{
    if(atomic_load_explicit(&s_rom_checked,memory_order_acquire))return;
    bool expected=false;
    if(!atomic_compare_exchange_strong_explicit(&s_rom_verifying,&expected,true,
        memory_order_acq_rel,memory_order_acquire))return;
    uint64_t hash=UINT64_C(14695981039346656037);
    for(uintptr_t p=0x40001500u;p<0x40001504u;++p)hash=(hash^rom_byte(p))*UINT64_C(1099511628211);
    for(uintptr_t p=0x4002fc42u;p<0x4002ff2eu;++p)hash=(hash^rom_byte(p))*UINT64_C(1099511628211);
    s_rom_signature=hash;
    atomic_store_explicit(&s_rom_verified,hash==C3_NATIVE_ROM_INSERT_SIG,memory_order_release);
    atomic_store_explicit(&s_rom_checked,true,memory_order_release);
}
static uintptr_t IRAM_ATTR expected_entry(void)
{
    uintptr_t address;__asm__ volatile("la %0, __real_r_sch_arb_insert":"=r"(address));return address;
}
#endif
#if C3_CIS_RE_SPLIT_INSERT_TRACE
#include <stdatomic.h>
#include "c3_iso_scheduler.h"
extern const uint8_t rwip_prog_delay;
extern uint8_t sch_prog_env[];
/* One frozen failure record; normal task logs it once. Not a native layout. */
typedef struct {
    uint32_t before_c,before_f,after_c,after_f,start_c,start_f,returned_c,returned_f;
    uint32_t duration,flags,delay,slot,status,pending,active,secondary,queue;
} split_insert_failure_t;
static DRAM_ATTR split_insert_failure_t s_insert_failure;
static DRAM_ATTR atomic_uint s_insert_failure_ready;
static bool s_insert_failure_logged;
#endif
extern uint8_t sch_arb_env[];
extern uint8_t *lld_test_env;
extern uintptr_t c3_rx_param_start(uintptr_t parent);
static DRAM_ATTR _Alignas(4) uint32_t s_nodes[7][33];
static DRAM_ATTR c3_radio_job_spec_t s_specs[7];
static DRAM_ATTR uint32_t s_tokens[7];
static DRAM_ATTR uintptr_t s_parent;
static DRAM_ATTR uint8_t s_started,s_retired,s_accepted,s_canceled;
static DRAM_ATTR bool s_live,s_committed,s_fault;
static DRAM_ATTR uint32_t s_groups,s_starts,s_releases,s_rejects,s_insert_rc,s_insert_slot,s_cancel_count,s_cancel_bis[2];
static portMUX_TYPE s_mux=portMUX_INITIALIZER_UNLOCKED;
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
static void IRAM_ATTR audit_capture(c3_native_insert_observation_t *r,unsigned slot)
{
    r->table=(uint32_t)(uintptr_t)r_ip_funcs_p;
    r->modules=(uint32_t)(uintptr_t)r_modules_funcs_p;
    r->time_get=r_modules_funcs_p?(uint32_t)r_modules_funcs_p[0x2c4u/4u]:0u;
    r->entry=(uint32_t)expected_entry();
    r->signature=atomic_load_explicit(&s_rom_verified,memory_order_acquire)?C3_NATIVE_ROM_INSERT_SIG:0;
    for(unsigned j=0;j<5u;++j)r->env[j]=*(volatile uint32_t *)(sch_arb_env+j*4u);
    r->queue=*(volatile uint8_t *)(sch_prog_env+256u)|
        ((uint32_t)*(volatile uint8_t *)(sch_prog_env+257u)<<8)|
        ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<16);
    for(unsigned j=0;j<33u;++j)r->node[j]=s_nodes[slot][j];
    c3_rx_param_probe_time(&r->coarse,&r->fine);
}
#endif
#if C3_CIS_RE_ISO_SCHED_DISPATCH
/* Caller holds s_mux. No native node is removed here. Require zero calls or
 * an independently proven pinned-ROM refusal before releasing local state. */
static bool IRAM_ATTR abandon_empty(uintptr_t parent)
{
    bool no_owner=s_native_calls==0u;
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
    no_owner=no_owner || (s_native_calls==1u && s_reject_absent);
#endif
    if(!no_owner || s_accepted || s_started || s_retired || s_canceled ||
       !c3_iso_scheduler_abandon(&s_policy,s_policy.generation))return false;
    s_retry_parent=parent;s_parent=0;s_live=false;s_committed=false;
    ++s_policy_empty;return true;
}
bool IRAM_ATTR c3_split_radio_take_retry(uintptr_t parent)
{
    bool no_owner=s_native_calls==0u;
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
    no_owner=no_owner || (s_native_calls==1u && s_reject_absent);
#endif
    bool ok=parent && parent==s_retry_parent && !s_live && !s_fault && no_owner;
    s_retry_parent=0;
    if(ok)++s_policy_retries;
    return ok;
}
#endif
static uint32_t IRAM_ATTR insert_raw(uintptr_t object)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_begin();
#endif
    register uintptr_t a0 __asm__("a0")=object;
    __asm__ volatile("call __real_r_sch_arb_insert" : "+r"(a0) : :
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    uint32_t result=(uint32_t)a0;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_end();
#endif
    return result;
}
static uint32_t IRAM_ATTR remove_raw(uintptr_t object,uintptr_t mode)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_begin();
#endif
    register uintptr_t a0 __asm__("a0")=object;
    register uintptr_t a1 __asm__("a1")=mode;
    __asm__ volatile("call __real_r_sch_arb_remove" : "+r"(a0),"+r"(a1) : :
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    uint32_t result=(uint32_t)a0;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_end();
#endif
    return result;
}
static int IRAM_ATTR index_of(uintptr_t object)
{
    for(unsigned i=0;i<7u;i++)if(object==(uintptr_t)s_nodes[i])return (int)i;
    return -1;
}
static void IRAM_ATTR started_body(uintptr_t object)
{
    int i=index_of(object);
    if(i<0 || !s_live || !s_committed || s_fault || ((s_started|s_canceled)&(1u<<i)) ||
       !(s_accepted&(1u<<i)) || s_parent!=(uintptr_t)lld_test_env ||
       *(volatile uint32_t *)(sch_arb_env+8u)!=object) {s_fault=true;++s_rejects;return;}
    s_started|=(uint8_t)(1u<<i);++s_starts;
    /* First opportunity prepares all seven jobs. The default publishes all
     * upfront; optional deferred publication submits each tail exactly once
     * from its own native start callback. */
    if(i==
#if C3_CIS_RE_ISO_SCHED_DISPATCH
       s_first
#else
       0
#endif
       ) {
        if(*(volatile uint8_t *)(s_parent+42u)!=0u){s_fault=true;++s_rejects;return;}
        (void)c3_rx_param_start(s_parent);
    }
#if C3_CIS_RE_SPLIT_DEFERRED_PUBLISH
    else if(!c3_radio_callback_probe_publish_slot((unsigned)i)) {
        s_fault=true;++s_rejects;
    }
#endif
}
static void IRAM_ATTR started(uintptr_t object)
{
#if C3_CIS_RE_ISO_SCHED_METRICS
    uint32_t begin=c3_iso_metric_begin();
#endif
    started_body(object);
#if C3_CIS_RE_ISO_SCHED_METRICS
    c3_iso_metric_end(C3_METRIC_START,begin);
#endif
}
static void IRAM_ATTR canceled(uintptr_t object)
{ (void)object;s_fault=true;++s_rejects; }
bool IRAM_ATTR c3_split_radio_running(uintptr_t parent)
{ return s_live && parent==s_parent; }
bool IRAM_ATTR c3_split_radio_retired(uintptr_t parent)
{ return c3_split_radio_running(parent) && s_committed && !s_fault && (s_started|s_canceled)==127u && s_retired==127u; }
bool IRAM_ATTR c3_split_radio_active(uintptr_t parent,uintptr_t active)
{
    if(!c3_split_radio_running(parent) || !s_committed || s_fault)return false;
    if(!active)return c3_split_radio_retired(parent);
    int i=index_of(active);
    return i>=0 && (s_started&(1u<<i)) && !(s_retired&(1u<<i));
}
bool IRAM_ATTR c3_split_radio_reset(void)
{
    if(s_live && (!c3_split_radio_retired(s_parent) ||
       index_of(*(volatile uint32_t *)(sch_arb_env+8u))>=0))return false;
    s_live=false;s_committed=false;s_parent=0;return true;
}
static bool IRAM_ATTR insert_body(uintptr_t parent,const c3_radio_job_spec_t specs[7])
{
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    /* A receipt belongs only to the immediately preceding failed attempt. */
    s_retry_parent=0;
#endif
    if(!parent || parent!=(uintptr_t)lld_test_env ||
       (s_live && !c3_split_radio_retired(parent)))return false;
    c3_split_plan_t plan;
    if(!c3_split_plan_build(specs,0u,2300u,2700u,&plan))return false;
    portENTER_CRITICAL(&s_mux);
    s_parent=parent;s_started=s_retired=s_accepted=s_canceled=0u;s_committed=false;s_live=true;
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    s_native_calls=0;s_omitted=0;++s_policy_attempts;
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
    s_audit_ready=false;s_reject_absent=false;
#endif
    uint32_t pc,pf;
    c3_rx_param_probe_time(&pc,&pf);
    uint64_t now=(uint64_t)pc*625u+pf;
    /* Experimental publication margin, not a hardware timing constant. The
     * native clock read occurs after our admission check and call overhead. */
    uint32_t lead=(uint32_t)rwip_prog_delay*625u+1200u;
    for(unsigned i=0;i<7u;++i)s_requests[i]=(c3_iso_sched_request_t){
        .start_hus=(uint64_t)plan.window[i].coarse*625u+plan.window[i].fine,
        .duration_hus=plan.window[i].duration_hus,.payload_count=specs[i].payload_count,
        .token=i+1u,.bis=specs[i].bis_index,.copy=specs[i].copy_index};
    uint32_t generation=s_policy.generation+1u;
    if(!generation)generation=1u;
    bool prepared=c3_iso_scheduler_load_workspace(&s_policy,generation,s_requests,7,NULL,0,now,lead,&s_policy_workspace);
#if C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE
    if(prepared) {
        /* Test geometry only: protect the middle copy of each BIS. No ACL
         * snapshot or permission to enable ACL coexistence is implied. */
        c3_iso_sched_block_t blocked[2]={
            {s_requests[1].start_hus,s_requests[1].duration_hus},
            {s_requests[4].start_hus,s_requests[4].duration_hus}};
        prepared=c3_iso_scheduler_protect(&s_policy,generation,blocked,2u,now);
    }
#endif
#if C3_CIS_RE_ISO_SCHED_SKIP_PREFIX > 0
    if(prepared)for(unsigned i=0;i<C3_CIS_RE_ISO_SCHED_SKIP_PREFIX;++i)
        if(s_policy.entries[i].state==C3_ISO_JOB_PENDING)
            (void)c3_iso_scheduler_cancel(&s_policy,generation,i+1u);
#endif
#if C3_CIS_RE_ISO_SCHED_EMPTY_EVERY > 0
    if(prepared && s_policy_attempts%C3_CIS_RE_ISO_SCHED_EMPTY_EVERY==0u) {
        for(unsigned i=0;i<3u;++i)if(s_policy.entries[i].state==C3_ISO_JOB_PENDING)
            (void)c3_iso_scheduler_cancel(&s_policy,generation,i+1u);
        ++s_policy_injected;
    }
#endif
    if(!prepared) {
        s_fault=true;++s_policy_bad;portEXIT_CRITICAL(&s_mux);return false;
    }
    if(!c3_iso_scheduler_split_selection(&s_policy,generation,&s_first,&s_omitted)) {
        if(!abandon_empty(parent)){s_fault=true;++s_policy_bad;}
        portEXIT_CRITICAL(&s_mux);return false;
    }
    ++s_policy_batches;
    for(unsigned i=0;i<7u;++i)if(s_omitted&(1u<<i))++s_policy_omitted;
#endif
    for(unsigned i=0;i<7u;i++) {
        s_specs[i]=specs[i];s_tokens[i]=0u;
        for(unsigned j=0;j<33u;j++)s_nodes[i][j]=0;
        s_nodes[i][1]=plan.window[i].coarse;s_nodes[i][2]=plan.window[i].fine;
        s_nodes[i][4]=plan.window[i].duration_hus;
        s_nodes[i][5]=*(volatile uint32_t *)(parent+20u);
        s_nodes[i][5]&=0xffff3fffu;
        s_nodes[i][6]=(uint32_t)(uintptr_t)started;s_nodes[i][8]=(uint32_t)(uintptr_t)canceled;
    }
    for(unsigned i=
#if C3_CIS_RE_ISO_SCHED_DISPATCH
        s_first
#else
        0u
#endif
        ;i<7u;i++) {
#if C3_CIS_RE_ISO_SCHED_DISPATCH
        if(s_omitted&(1u<<i))continue;
        c3_rx_param_probe_time(&pc,&pf);
        if(!c3_iso_scheduler_publish_at(&s_policy,s_policy.generation,i+1u,
            (uint64_t)pc*625u+pf,lead)) {
            /* No native call has occurred for this prefix. Let a later copy
             * bootstrap; after any acceptance retain ownership on failure. */
            if(!s_accepted && i<2u && s_policy.entries[i].state==C3_ISO_JOB_EXPIRED) {
                s_omitted|=(uint8_t)(1u<<i);
                s_first=(uint8_t)(i+1u);
                while(s_first<3u && (s_omitted&(1u<<s_first)))++s_first;
                ++s_policy_omitted;
                if(s_first>=3u) {
                    if(!abandon_empty(parent)){s_fault=true;++s_policy_bad;}
                    break;
                }
                continue;
            }
            if(!s_native_calls && s_policy.entries[i].state==C3_ISO_JOB_EXPIRED &&
               abandon_empty(parent))break;
            s_fault=true;++s_policy_bad;break;
        }
#endif
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
#if C3_CIS_RE_NATIVE_REJECT_EVERY > 0
        bool forced_late=false;
#endif
        if(!s_native_calls && !s_accepted) {
#if C3_CIS_RE_NATIVE_REJECT_EVERY > 0
            if(s_policy_attempts%C3_CIS_RE_NATIVE_REJECT_EVERY==0u) {
                if(expected_entry()==C3_NATIVE_ROM_INSERT_ENTRY &&
                   r_modules_funcs_p && r_modules_funcs_p[0x2c4u/4u]==C3_NATIVE_ROM_CLOCK_ENTRY &&
                   atomic_load_explicit(&s_rom_verified,memory_order_acquire)) {
                    /* Test-owned unsubmitted node. Force ordinary fixed-time
                     * lateness, not a register bit or a forged return value. */
                    c3_rx_param_probe_time(&s_nodes[i][1],&s_nodes[i][2]);
                    forced_late=true;
                    ++s_native_injected;
                } else ++s_native_unsupported;
            }
#endif
            audit_capture(&s_audit.before,i);s_audit_ready=true;
        } else s_audit_ready=false;
#endif
#if C3_CIS_RE_SPLIT_INSERT_TRACE
        uint32_t before_c,before_f;
        uint32_t requested_c=s_nodes[i][1],requested_f=s_nodes[i][2];
        c3_rx_param_probe_time(&before_c,&before_f);
#endif
#if C3_CIS_RE_ISO_SCHED_DISPATCH
        ++s_native_calls;
#endif
#if C3_CIS_RE_ISO_SCHED_METRICS
        uint32_t native_begin=c3_iso_metric_begin();
#endif
        uint32_t rc=insert_raw((uintptr_t)s_nodes[i]);
#if C3_CIS_RE_ISO_SCHED_METRICS
        c3_iso_metric_end(C3_METRIC_NATIVE,native_begin);
#endif
#if C3_CIS_RE_SPLIT_INSERT_TRACE
        if(rc && !atomic_load_explicit(&s_insert_failure_ready,memory_order_relaxed)) {
            split_insert_failure_t *r=&s_insert_failure;
            c3_rx_param_probe_time(&r->after_c,&r->after_f);
            r->before_c=before_c;r->before_f=before_f;
            r->start_c=requested_c;r->start_f=requested_f;
            r->returned_c=s_nodes[i][1];r->returned_f=s_nodes[i][2];
            r->duration=s_nodes[i][4];r->flags=s_nodes[i][5];r->delay=rwip_prog_delay;
            r->slot=i;r->status=rc;
            r->pending=*(volatile uint32_t *)(sch_arb_env+0u);
            r->active=*(volatile uint32_t *)(sch_arb_env+8u);
            r->secondary=*(volatile uint32_t *)(sch_arb_env+12u);
            r->queue=*(volatile uint8_t *)(sch_prog_env+256u)|
                ((uint32_t)*(volatile uint8_t *)(sch_prog_env+257u)<<8)|
                ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<16);
            atomic_store_explicit(&s_insert_failure_ready,1u,memory_order_release);
        }
#endif
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
#if C3_CIS_RE_NATIVE_REJECT_EVERY > 0
        if(forced_late && !rc) {
            /* Unexpected acceptance is not a successful fixture. Retain the
             * exact accepted node and prevent its start from programming RF. */
            s_accepted|=(uint8_t)(1u<<i);s_fault=true;++s_rejects;
            (void)c3_iso_scheduler_uncertain(&s_policy,s_policy.generation,i+1u);
            break;
        }
#endif
        if(rc && s_audit_ready) {
            audit_capture(&s_audit.after,i);
            s_audit.status=rc;s_audit.calls=s_native_calls;s_audit.accepted=s_accepted;
            s_audit.expected_entry=(uint32_t)expected_entry();s_audit.delay=rwip_prog_delay;
            if(c3_native_late_reject_proven(&s_audit)) {
                ++s_native_proven;
                if(!atomic_load_explicit(&s_proof_ready,memory_order_relaxed)) {
                    s_first_proof=s_audit;
                    atomic_store_explicit(&s_proof_ready,true,memory_order_release);
                }
                if(c3_iso_scheduler_retire(&s_policy,s_policy.generation,i+1u,true)) {
                    s_reject_absent=true;
                    if(abandon_empty(parent))break;
                }
                s_fault=true;++s_policy_bad;break;
            }
        }
#endif
        if(rc){s_insert_rc=rc;s_insert_slot=i;s_fault=true;++s_rejects;
#if C3_CIS_RE_ISO_SCHED_DISPATCH
            (void)c3_iso_scheduler_uncertain(&s_policy,s_policy.generation,i+1u);
#endif
            break;}
        s_accepted|=(uint8_t)(1u<<i);
    }
    s_committed=s_accepted==
#if C3_CIS_RE_ISO_SCHED_DISPATCH
        (uint8_t)(127u&~s_omitted)
#else
        127u
#endif
        && !s_fault;
    if(s_committed)++s_groups;
    bool ok=s_committed;portEXIT_CRITICAL(&s_mux);return ok;
}
bool IRAM_ATTR c3_split_radio_insert(uintptr_t parent,const c3_radio_job_spec_t specs[7])
{
#if C3_CIS_RE_ISO_SCHED_METRICS
    uint32_t begin=c3_iso_metric_begin();
#endif
    bool ok=insert_body(parent,specs);
#if C3_CIS_RE_ISO_SCHED_METRICS
    c3_iso_metric_end(C3_METRIC_ADMIT,begin);
#endif
    return ok;
}
bool IRAM_ATTR c3_split_radio_bind(uintptr_t parent,const c3_radio_jobs_t *pool)
{
    if(!c3_split_radio_running(parent) || !s_committed || s_fault || !pool || pool->active_count!=7u)return false;
    for(unsigned i=0;i<7u;i++) {
        const c3_radio_job_spec_t *a=&pool->jobs[i].spec,*b=&s_specs[i];
        if(a->coarse!=b->coarse || a->fine!=b->fine || a->activity!=b->activity ||
           a->channel!=b->channel || a->bis_counter!=b->bis_counter ||
           a->payload_count!=b->payload_count || !a->payload_count_valid ||
           a->bis_index!=b->bis_index || a->copy_index!=b->copy_index)return false;
    }
    for(unsigned i=0;i<7u;i++)s_tokens[i]=pool->jobs[i].token;
    return true;
}
bool IRAM_ATTR c3_split_radio_retire(uintptr_t parent,uint32_t token)
{
    if(!c3_split_radio_running(parent) || !s_committed || s_fault || !token)return false;
    unsigned i=token&C3_RADIO_TOKEN_MASK;
    if(i>=7u || s_tokens[i]!=token || !(s_started&(1u<<i)) || (s_retired&(1u<<i)))return false;
    uintptr_t before=*(volatile uint32_t *)(sch_arb_env+8u);
    if(before && before!=(uintptr_t)s_nodes[i] && !c3_split_radio_active(parent,before))return false;
    uint32_t rc=remove_raw((uintptr_t)s_nodes[i],1u);
    uintptr_t after=*(volatile uint32_t *)(sch_arb_env+8u);
    /* start callback proved native list pop; completed RX/queue receipts come
     * from the caller. A later owned dispatch may already occupy +8. */
    if(rc || (before==(uintptr_t)s_nodes[i] ? after!=0u : after!=before))return false;
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    if(!c3_iso_scheduler_retire(&s_policy,s_policy.generation,i+1u,true)) {
        s_fault=true;++s_policy_bad;return false;
    }
#endif
    s_retired|=(uint8_t)(1u<<i);++s_releases;return true;
}
#if C3_CIS_RE_ISO_SCHED_DISPATCH
unsigned IRAM_ATTR c3_split_radio_first(uintptr_t parent)
{ return c3_split_radio_running(parent) && s_committed && !s_fault?s_first:0u; }
bool IRAM_ATTR c3_split_radio_omit_unsubmitted(uintptr_t parent,c3_radio_jobs_t *pool,c3_radio_group_t *group)
{
    if(!c3_split_radio_running(parent) || !s_committed || s_fault || s_first>2u)return false;
    for(unsigned i=0;i<7u;++i) {
        uint8_t bit=(uint8_t)(1u<<i);
        if(!(s_omitted&bit))continue;
        if((s_accepted|s_started|s_retired|s_canceled)&bit || !s_tokens[i] ||
           (s_policy.entries[i].state!=C3_ISO_JOB_EXPIRED &&
            s_policy.entries[i].state!=C3_ISO_JOB_CANCELED &&
            s_policy.entries[i].state!=C3_ISO_JOB_BLOCKED) ||
           !c3_radio_group_cancel_unpublished(group,pool,s_tokens[i],true)) {
            s_fault=true;++s_policy_bad;return false;
        }
        s_canceled|=bit;s_retired|=bit;
    }
    return true;
}
#endif
#if C3_CIS_RE_SPLIT_CANCEL_COPIES
/* Caller excludes callbacks and publication across this complete operation. */
static bool pending_mask(uint8_t *out)
{
    uintptr_t node=*(volatile uint32_t *)(sch_arb_env+0u);uint8_t mask=0;
    for(unsigned n=0;node && n<7u;n++) {
        int i=index_of(node);
        if(i<0 || (mask&(1u<<i)))return false;
        mask|=(uint8_t)(1u<<i);node=*(volatile uint32_t *)node;
    }
    if(node)return false;
    *out=mask;return true;
}
bool c3_split_radio_cancel(uintptr_t parent,uint32_t token,
    c3_radio_jobs_t *pool,c3_radio_group_t *group)
{
    if(!c3_split_radio_running(parent) || !s_committed || s_fault || !token)return false;
    unsigned i=token&C3_RADIO_TOKEN_MASK;
    if(i>=6u || s_tokens[i]!=token || ((s_started|s_retired|s_canceled)&(1u<<i)) ||
       !pool || pool->active_count!=7u || pool->jobs[i].token!=token ||
       pool->jobs[i].state!=C3_RADIO_JOB_PREPARED || pool->jobs[i].native_pending ||
       !group || group->blocked || !group->prepared || !group->reservation_owned)return false;
    uint8_t before,after;
    if(!pending_mask(&before) || !(before&(1u<<i)))return false;
    uintptr_t active=*(volatile uint32_t *)(sch_arb_env+8u);
    if(active && !c3_split_radio_active(parent,active))return false;
    uint32_t rc=remove_raw((uintptr_t)s_nodes[i],0u);
    if(rc || !pending_mask(&after) || after!=(uint8_t)(before&~(1u<<i)) ||
       *(volatile uint32_t *)(sch_arb_env+8u)!=active ||
       !c3_radio_group_cancel_unpublished(group,pool,token,true)) {
        s_fault=true;++s_rejects;return false;
    }
    s_canceled|=(uint8_t)(1u<<i);s_retired|=(uint8_t)(1u<<i);++s_cancel_count;++s_cancel_bis[i/3u];
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    if(!c3_iso_scheduler_retire(&s_policy,s_policy.generation,i+1u,true)) {
        s_fault=true;++s_policy_bad;return false;
    }
#endif
    return true;
}
#endif
void c3_split_radio_log(void)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    uint32_t ticket=0;
    bool readable=c3_acl_epoch_current(&ticket);
    ESP_LOGI("c3_acl_epoch","readable=%u ticket=%" PRIu32,readable,ticket);
#endif
#if C3_CIS_RE_NATIVE_REJECT_AUDIT
    audit_verify_rom();
    ESP_LOGI("c3_native_reject","proven=%" PRIu32 " injected=%" PRIu32 " unsupported=%" PRIu32 " entry=%08" PRIxPTR " signature=%016" PRIx64 " verified=%u time_get=%08" PRIx32,
        s_native_proven,s_native_injected,s_native_unsupported,expected_entry(),
        atomic_load_explicit(&s_rom_checked,memory_order_acquire)?s_rom_signature:0,
        (unsigned)atomic_load_explicit(&s_rom_verified,memory_order_acquire),s_audit.before.time_get);
    if(atomic_load_explicit(&s_proof_ready,memory_order_acquire) && !s_proof_logged) {
        const c3_native_reject_evidence_t *e=&s_first_proof;
        ESP_LOGI("c3_native_reject","first proof status=%" PRIu32 " calls=%" PRIu32 " accepted=%" PRIu32 " target=%" PRIu32 ",%" PRIu32 " before=%" PRIu32 ",%" PRIu32 " after=%" PRIu32 ",%" PRIu32 " queue=%06" PRIx32 "->%06" PRIx32 " empty_env=1 unchanged_node=1",
            e->status,e->calls,e->accepted,e->before.node[1],e->before.node[2],
            e->before.coarse,e->before.fine,e->after.coarse,e->after.fine,e->before.queue,e->after.queue);
        s_proof_logged=true;
    }
#endif

#if C3_CIS_RE_ISO_SCHED_METRICS
    c3_iso_metric_log();
#endif
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    ESP_LOGI("c3_iso_dispatch","batches=%" PRIu32 " omitted=%" PRIu32 " bad=%" PRIu32 " first=%u native_timer=1",
        s_policy_batches,s_policy_omitted,s_policy_bad,s_first);
    ESP_LOGI("c3_iso_dispatch","attempts=%" PRIu32 " empty=%" PRIu32 " retries=%" PRIu32 " injected=%" PRIu32,
        s_policy_attempts,s_policy_empty,s_policy_retries,s_policy_injected);
#endif
#if C3_CIS_RE_SPLIT_INSERT_TRACE
    if(!s_insert_failure_logged && atomic_load_explicit(&s_insert_failure_ready,memory_order_acquire)) {
        const split_insert_failure_t *r=&s_insert_failure;
        ESP_LOGI("c3_split_insert","failure slot=%" PRIu32 " status=%" PRIu32 " target=%" PRIu32 ",%" PRIu32 " before=%" PRIu32 ",%" PRIu32 " after=%" PRIu32 ",%" PRIu32,
            r->slot,r->status,r->start_c,r->start_f,r->before_c,r->before_f,r->after_c,r->after_f);
        ESP_LOGI("c3_split_insert","duration=%" PRIu32 " flags=%08" PRIx32 " delay=%" PRIu32 " pending=%08" PRIx32 " active=%08" PRIx32 " secondary=%08" PRIx32 " queue=%06" PRIx32,
            r->duration,r->flags,r->delay,r->pending,r->active,r->secondary,r->queue);
        uint64_t earliest_before,earliest_after;
        if(c3_iso_scheduler_native_earliest(r->before_c,r->before_f,(uint8_t)r->delay,&earliest_before) &&
           c3_iso_scheduler_native_earliest(r->after_c,r->after_f,(uint8_t)r->delay,&earliest_after)) {
            uint64_t target=(uint64_t)r->start_c*625u+r->start_f;
            uint64_t b=(target+C3_ISO_SCHED_WRAP-earliest_before)%C3_ISO_SCHED_WRAP;
            uint64_t a=(target+C3_ISO_SCHED_WRAP-earliest_after)%C3_ISO_SCHED_WRAP;
            int64_t before=b>=C3_ISO_SCHED_WRAP/2u?(int64_t)b-(int64_t)C3_ISO_SCHED_WRAP:(int64_t)b;
            int64_t after=a>=C3_ISO_SCHED_WRAP/2u?(int64_t)a-(int64_t)C3_ISO_SCHED_WRAP:(int64_t)a;
            ESP_LOGI("c3_split_insert","native_reference_margin_hus before=%" PRId64 " after=%" PRId64 " returned=%" PRIu32 ",%" PRIu32,
                before,after,r->returned_c,r->returned_f);
        }
        s_insert_failure_logged=true;
    }
#endif
    ESP_LOGI("c3_split_radio","groups=%" PRIu32 " starts=%" PRIu32 " releases=%" PRIu32
        " rejected=%" PRIu32 " committed=%u masks=%02x/%02x/%02x fault=%u canceled=%" PRIu32 " cancel_mask=%02x by_bis=%" PRIu32 "/%" PRIu32 " insert=%" PRIu32 "/%" PRIu32,
        s_groups,s_starts,s_releases,s_rejects,s_committed,s_accepted,s_started,s_retired,s_fault,s_cancel_count,s_canceled,s_cancel_bis[0],s_cancel_bis[1],s_insert_slot,s_insert_rc);
}
#endif

#if C3_CIS_RE_SPLIT_RESERVATIONS
bool c3_split_radio_calendar_snapshot(c3_coex_calendar_snapshot_t *out)
{
    if(!out || xPortInIsrContext())return false;
    c3_coex_calendar_snapshot_t s={0};
    portENTER_CRITICAL(&s_mux);
    uint32_t generation=s_tokens[0]>>C3_RADIO_TOKEN_BITS;
    bool ok=s_live && s_committed && !s_fault && generation &&
        s_parent==(uintptr_t)lld_test_env && !(s_started&s_canceled) &&
        !(s_canceled&~s_retired) && !(s_canceled&~0x36u);
    for(unsigned i=0;ok && i<7u;i++)
        ok=s_tokens[i] && (s_tokens[i]>>C3_RADIO_TOKEN_BITS)==generation &&
            (s_tokens[i]&C3_RADIO_TOKEN_MASK)==i;
    if(ok)ok=c3_split_plan_build(s_specs,0u,2300u,2700u,&s.plan);
    if(ok) {
        s.generation=generation;s.payload_count=s_specs[0].payload_count;
        s.bis_counter=s_specs[0].bis_counter;s.canceled_mask=s_canceled;
        c3_rx_param_probe_time(&s.captured_coarse,&s.captured_fine);
    }
    portEXIT_CRITICAL(&s_mux);
    if(ok)*out=s;
    return ok;
}
#endif
