#include "c3_acl_controller_preflight.h"
#include "c3_acl_epoch.h"
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
#include "c3_acl_controller_rx.h"
#include "c3_activity_guard.h"
#endif
#include "c3_backing_observation.h"
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
#include "c3_acl_controller_noop.h"
#endif
#if C3_CIS_RE_STANDALONE_STREAM
#include "c3_bt_probe.h"
#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#endif
extern uint8_t sch_arb_env[],sch_prog_env[];
#endif
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <inttypes.h>
/* EMPTY->WRITING->READY->RUNNING->DONE->EMPTY. Software mailbox ownership
 * only; rejection never means a native arbiter object can be discarded. */
static DRAM_ATTR atomic_uint state,dropped;
static struct {
    c3_acl_timing_snapshot_t timing;
    c3_iso_scheduler_t model;
    uint32_t offered_tick;
    uint16_t handle;
} request;
static c3_acl_timing_snapshot_t current;
static c3_backing_observation_t backing;
typedef struct {
    uintptr_t task;
    uint32_t offered_tick,tick,before,after,cycles;
    uint16_t handle,event;
    bool readable,captured,fit,backing_valid;
    uint16_t backing_mask;
} preflight_result_t;
static preflight_result_t result;
#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED
#define RECEIPTS 16u
static preflight_result_t receipts[RECEIPTS];
static atomic_uint receipt_write,receipt_read;
void c3_acl_controller_preflight_collect(void)
{
    if(atomic_load_explicit(&state,memory_order_acquire)!=4u)return;
    unsigned w=atomic_load_explicit(&receipt_write,memory_order_relaxed);
    unsigned r=atomic_load_explicit(&receipt_read,memory_order_acquire);
    if(w-r==RECEIPTS)return; /* Backpressure, never overwrite unconsumed evidence. */
    receipts[w%RECEIPTS]=result;
    atomic_store_explicit(&receipt_write,w+1u,memory_order_release);
    atomic_store_explicit(&state,0u,memory_order_release);
}
#endif
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
bool c3_acl_controller_preflight_offer(uint16_t handle,
    const c3_acl_timing_snapshot_t *timing,const c3_iso_scheduler_t *model)
{
    if(!timing || !model || !timing->lifecycle_epoch || xPortInIsrContext())return false;
    unsigned expected=0;
    if(!atomic_compare_exchange_strong_explicit(&state,&expected,1u,
        memory_order_acquire,memory_order_relaxed)) {
        atomic_fetch_add_explicit(&dropped,1u,memory_order_relaxed);return false;
    }
    request.timing=*timing;request.model=*model;request.handle=handle;
    request.offered_tick=(uint32_t)xTaskGetTickCount();
    atomic_store_explicit(&state,2u,memory_order_release);return true;
}
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
static c3_acl_timing_snapshot_t stream_second;
static c3_iso_scheduler_t stream_model,stream_workspace;
static c3_iso_sched_request_t stream_request;
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
static c3_iso_sched_request_t stream_pair[2];
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
static c3_iso_sched_request_t stream_chain[2];
static atomic_uint isr_chain_primary_only;
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
static c3_iso_sched_request_t stream_rec_batch[6];
#endif
static atomic_uint stream_checks,stream_fits,stream_stage[5];
/* Selection/admission attempts, not unique SDUs or native publications.
 * Controller task updates; task logger drains only after stream completion. */
static atomic_uint request_by_bis_copy[2][3],fit_by_bis_copy[2][3];
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
static atomic_uint pair_primary_only;
#endif
static uint32_t stream_generation;
/* Immutable bounded prefix, controller task produces; logger reads only after
 * stream_done. No callback UART, allocation or overwritten evidence. */
#define REFUSALS 16u
static struct {
    uint64_t now,acl,receive,payload;
    uint16_t event;uint8_t bis,copy;
} refusals[REFUSALS];
static atomic_uint refusal_count,refusal_dropped;
static uint64_t refusal_last[2];
static bool refusal_seen[2],refusal_logged;
static void stream_refusal(uint64_t now)
{
    unsigned b=stream_request.bis-1u;
    if(b>1u || (refusal_seen[b] && refusal_last[b]==stream_request.payload_count))return;
    refusal_seen[b]=true;refusal_last[b]=stream_request.payload_count;
    unsigned n=atomic_load_explicit(&refusal_count,memory_order_relaxed);
    if(n==REFUSALS){atomic_fetch_add(&refusal_dropped,1u);return;}
    refusals[n].now=now;
    refusals[n].acl=(uint64_t)stream_second.scheduled_coarse*625u+stream_second.scheduled_fine;
    refusals[n].receive=stream_request.start_hus;refusals[n].payload=stream_request.payload_count;
    refusals[n].event=stream_second.identity.event_counter;
    refusals[n].bis=stream_request.bis;refusals[n].copy=stream_request.copy;
    atomic_store_explicit(&refusal_count,n+1u,memory_order_release);
}

/* task.o r_btdm_task_post_hack: a0 event,a1 pointer,a2 length,a3 wait selector.
 * Event0 is excluded by0x2f84; impl skips payload/queue and gives existing
 * native scheduler semaphore. intc.o uses the ISR counterpart with event0.
 * See docs/reverse_engineering/controller_stream_wake.md. */
extern intptr_t r_btdm_task_post_hack(uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static atomic_uint stream_wakes,stream_wake_errors;
void c3_acl_controller_stream_wake(void)
{
    uint16_t handle;
    bool owned=
#if C3_CIS_RE_STANDALONE_STREAM
        c3_activity_guard_standalone_owned();
#else
        c3_activity_guard_acl_constructor_owned();
#endif
    if(xPortInIsrContext() || !owned ||
       !c3_acl_controller_noop_ready(&handle) || atomic_load(&stream_wake_errors))return;
    (void)handle;
    intptr_t rc=r_btdm_task_post_hack(0u,0u,0u,0u);
    atomic_fetch_add(&stream_wakes,1u);
    if(rc)atomic_fetch_add(&stream_wake_errors,1u);
}
#if C3_CIS_RE_STANDALONE_STREAM
static atomic_uint diag_prog_busy,diag_arb_busy,diag_wait_close,diag_acl_prio;
static atomic_uint diag_acl_close,diag_acl_nondef,diag_acl_streak,diag_fit_fail,diag_acl_prio_max;
static uint64_t standalone_elapsed(uint64_t after,uint64_t before)
{
    return after>=before?after-before:C3_ISO_SCHED_WRAP-(before-after);
}
static bool standalone_check_fit(const c3_iso_scheduler_t *s,uint32_t generation,
    uint64_t now,bool has_cutoff,uint64_t cutoff,uint32_t lead)
{
    uint8_t first=0u,omitted=0u;
    if(!s || lead>20000u || now>=C3_ISO_SCHED_WRAP ||
       !c3_acl_protection_selection(s,generation,&first,&omitted) || omitted!=0u)return false;
    (void)first;
    uint64_t anchor=s->entries[0].request.start_hus;
    if(anchor>=C3_ISO_SCHED_WRAP)return false;
    uint64_t anchor_lead=standalone_elapsed(anchor,now);
    uint64_t horizon=(anchor_lead<20000u)?(20000u+anchor_lead):(20000u+lead);
    uint64_t eff_cutoff=horizon;
    if(has_cutoff) {
        if(!cutoff || cutoff>=C3_ISO_SCHED_WRAP/2u)return false;
        if(cutoff<eff_cutoff)eff_cutoff=cutoff;
    }
    for(unsigned i=0u;i<s->count;++i) {
        const c3_iso_sched_request_t *r=&s->entries[i].request;
        if(r->start_hus>=C3_ISO_SCHED_WRAP || r->duration_hus<625u || r->duration_hus>20000u)return false;
        uint64_t offset=standalone_elapsed(r->start_hus,anchor);
        if(offset>20000u || r->duration_hus>20000u-offset)return false;
        uint64_t start=standalone_elapsed(r->start_hus,now);
        if(start<lead || start>eff_cutoff || r->duration_hus>eff_cutoff-start)return false;
    }
    return true;
}
static bool standalone_find_cutoff(uint64_t now,bool allow_acl_defer,
    bool *out_has_cutoff,uint64_t *out_cutoff,bool *out_adv_overlap,
    void *out_rt_cut)
{
#if C3_CIS_RE_RT_SCHED
    c3_rt_sched_cutoff_t cut;
    bool ok=c3_rt_sched_standalone_cutoff(now,allow_acl_defer,C3_CIS_RE_ACL_STREAM_SETUP_HUS,&cut);
    if(out_rt_cut)*(c3_rt_sched_cutoff_t *)out_rt_cut=cut;
    if(cut.acl_prio_seen) {
        uint32_t prev=atomic_load_explicit(&diag_acl_prio_max,memory_order_relaxed);
        if(cut.acl_prio_seen>prev)
            atomic_store_explicit(&diag_acl_prio_max,cut.acl_prio_seen,memory_order_relaxed);
    }
    if(cut.acl_prio_blocked)atomic_fetch_add_explicit(&diag_acl_prio,1u,memory_order_relaxed);
    if(cut.acl_close_blocked)atomic_fetch_add_explicit(&diag_acl_close,1u,memory_order_relaxed);
    if(cut.acl_nondef_blocked)atomic_fetch_add_explicit(&diag_acl_nondef,1u,memory_order_relaxed);
    if(out_adv_overlap)*out_adv_overlap=cut.adv_overlap;
    if(!ok || !cut.valid)return false;
    *out_has_cutoff=cut.has_cutoff;
    *out_cutoff=cut.cutoff_hus;
    return true;
#else
    (void)out_rt_cut;
    if(out_adv_overlap)*out_adv_overlap=false;
    uintptr_t w=*(volatile uintptr_t *)(sch_arb_env+0u);
    bool acl_deferred_one=false;
    unsigned hop=0u;
    for(;w!=0u && hop<8u;++hop) {
        if(w<0x3fc80000u || w>0x3fce0000u-36u || (w&3u))return false;
        uint32_t wc=*(volatile uint32_t *)(w+4u);
        uint32_t wf=*(volatile uint32_t *)(w+8u);
        if(wc>0x0fffffffu || wf>=625u)return false;
        uint64_t wait_start=(uint64_t)wc*625u+wf;
        uint64_t lead=standalone_elapsed(wait_start,now);
        uint8_t mode=(uint8_t)(*(volatile uint16_t *)(w+20u)>>14);
        uint8_t prio=*(volatile uint8_t *)(w+22u);
        if(mode!=0u && prio<250u && lead>=2600u && lead<C3_ISO_SCHED_WRAP/2u) {
            if(out_adv_overlap && lead<22000u)*out_adv_overlap=true;
            w=*(volatile uintptr_t *)w;
            continue;
        }
        if(allow_acl_defer && !acl_deferred_one && mode==0u) {
            uint32_t prev=atomic_load_explicit(&diag_acl_prio_max,memory_order_relaxed);
            if(prio>prev)atomic_store_explicit(&diag_acl_prio_max,prio,memory_order_relaxed);
            if(prio>=250u) {
                atomic_fetch_add_explicit(&diag_acl_prio,1u,memory_order_relaxed);
            } else if(lead<3500u || lead>=C3_ISO_SCHED_WRAP/2u) {
                atomic_fetch_add_explicit(&diag_acl_close,1u,memory_order_relaxed);
            } else {
                acl_deferred_one=true;
                w=*(volatile uintptr_t *)w;
                continue;
            }
        }
        const uint32_t wait_guard=(C3_CIS_RE_ACL_STREAM_SETUP_HUS>1400u)?C3_CIS_RE_ACL_STREAM_SETUP_HUS:1400u;
        uint64_t guarded=wait_start>=wait_guard
            ?wait_start-wait_guard
            :C3_ISO_SCHED_WRAP-(wait_guard-wait_start);
        uint64_t cutoff=standalone_elapsed(guarded,now);
        if(!cutoff || cutoff>=C3_ISO_SCHED_WRAP/2u)return false;
        *out_has_cutoff=true;
        *out_cutoff=cutoff;
        return true;
    }
    if(hop==8u && w!=0u)return false;
    *out_has_cutoff=false;
    *out_cutoff=0u;
    return true;
#endif
}
static bool standalone_load_and_fit(uint64_t now,const c3_iso_sched_request_t *reqs,unsigned count,
    bool has_cutoff,uint64_t cutoff,uint32_t min_lead)
{
    if(++stream_generation==0u)++stream_generation;
    return c3_iso_scheduler_load_workspace(&stream_model,stream_generation,reqs,count,
        NULL,0u,now,min_lead,&stream_workspace) &&
        standalone_check_fit(&stream_model,stream_generation,now,has_cutoff,cutoff,min_lead);
}
static bool standalone_try_defer_fit(uint64_t now,bool has_cutoff,const c3_iso_sched_request_t *reqs,
    unsigned count,uint32_t min_lead,bool *defer_cached,bool *defer_valid,
    bool *defer_has_cutoff,uint64_t *defer_cutoff,bool *used_acl_defer)
{
#if C3_CIS_RE_RT_SCHED
    if(!has_cutoff)return false;
    if(!c3_rt_sched_acl_defer_allowed()) {
        atomic_fetch_add_explicit(&diag_acl_streak,1u,memory_order_relaxed);
        return false;
    }
    if(!*defer_cached) {
        *defer_cached=true;
        *defer_valid=standalone_find_cutoff(now,true,defer_has_cutoff,defer_cutoff,NULL,NULL);
    }
    if(!*defer_valid)return false;
    if(standalone_load_and_fit(now,reqs,count,*defer_has_cutoff,*defer_cutoff,min_lead)) {
        *used_acl_defer=true;
        return true;
    }
#else
    (void)now;(void)has_cutoff;(void)reqs;(void)count;(void)min_lead;
    (void)defer_cached;(void)defer_valid;(void)defer_has_cutoff;(void)defer_cutoff;(void)used_acl_defer;
#endif
    return false;
}
static void stream_poll(void)
{
    uint16_t handle;
    if(!c3_acl_controller_noop_ready(&handle))return;
    (void)handle;
    portENTER_CRITICAL(&mux);
    bool prog_busy=*(volatile uint8_t *)(sch_prog_env+258u)!=0u ||
        *(volatile uint8_t *)(sch_prog_env+256u)!=*(volatile uint8_t *)(sch_prog_env+257u);
    bool arb_busy=*(volatile uintptr_t *)(sch_arb_env+8u)!=0u ||
        *(volatile uintptr_t *)(sch_arb_env+12u)!=0u;
    if(prog_busy)atomic_fetch_add_explicit(&diag_prog_busy,1u,memory_order_relaxed);
    else if(arb_busy)atomic_fetch_add_explicit(&diag_arb_busy,1u,memory_order_relaxed);
    bool ok=!prog_busy && !arb_busy &&
        c3_activity_guard_standalone_slots_free();
    uint32_t c=0u,f=0u;
    c3_bt_probe_time_read(&c,&f);
    if(c>0x0fffffffu || f>=625u)ok=false;
    uint64_t now=(uint64_t)c*625u+f;
    bool has_cutoff=false;uint64_t cutoff=0u;
    bool adv_overlap=false;
    bool used_acl_defer=false;
    bool defer_cached=false,defer_valid=false,defer_has_cutoff=false;
    uint64_t defer_cutoff=0u;
#if C3_CIS_RE_RT_SCHED
    c3_rt_sched_cutoff_t base_cut={0};
    if(ok && !standalone_find_cutoff(now,false,&has_cutoff,&cutoff,&adv_overlap,&base_cut)) {
#else
    if(ok && !standalone_find_cutoff(now,false,&has_cutoff,&cutoff,&adv_overlap,NULL)) {
#endif
        atomic_fetch_add_explicit(&diag_wait_close,1u,memory_order_relaxed);
        ok=false;
    }
    /* Snapshot complete; run request generation and workspace planning outside
     * the global critical section. standalone_commit_locked() re-validates the
     * live arbiter window under MSTATUS_MIE=0 before submitting any node. */
    portEXIT_CRITICAL(&mux);
    if(ok)atomic_fetch_add(&stream_stage[0],1u);
    if(ok)ok=c3_acl_controller_rx_request(now,&stream_request);
#if C3_CIS_RE_RT_SCHED
    /* When Interleaved packing rearms early (~7-8 ms before N+1), do not
     * displace an ACL sitting cleanly in Gap #2 of interval N just to
     * pre-insert N+1 early. Wait for the ACL to finish (on_foreign_idle wakes
     * stream_poll() immediately) and admit N+1 afterwards with zero skips. */
    if(ok && c3_rt_sched_should_wait_gap_acl(now,stream_request.start_hus,&base_cut)) {
        return;
    }
#endif
    if(ok)atomic_fetch_add(&stream_stage[1],1u);
    bool selected=ok && stream_request.bis>=1u && stream_request.bis<=2u && stream_request.copy<3u;
    if(selected)atomic_fetch_add(&request_by_bis_copy[stream_request.bis-1u][stream_request.copy],1u);
    if(++stream_generation==0u)++stream_generation;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    unsigned f3_et_pairs=0u;
#endif
    if(ok) {
        const uint32_t min_lead=3000u;
        bool admit=false,used_primary_only=false;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
        if(stream_request.copy==0u && c3_acl_controller_rx_f3_et_eligible(&stream_request)) {
            c3_iso_sched_request_t f3_req={0};
            for(unsigned p=3u;p>=1u && !admit;--p) {
                if(c3_acl_controller_rx_f3_et_batch(&stream_request,p,&f3_req) &&
                   standalone_load_and_fit(now,&f3_req,1u,has_cutoff,cutoff,min_lead)) {
                    admit=true;
                    f3_et_pairs=p;
                }
            }
            for(unsigned p=3u;p>=1u && !admit;--p) {
                if(c3_acl_controller_rx_f3_et_batch(&stream_request,p,&f3_req) &&
                   standalone_try_defer_fit(now,has_cutoff,&f3_req,1u,min_lead,
                       &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer)) {
                    admit=true;
                    f3_et_pairs=p;
                }
            }
            goto f3_et_done;
        }
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
        if(stream_request.copy==0u) {
            unsigned rec_count=0u;
            bool batch_built=false;
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(stream_request.bis==1u &&
               c3_acl_controller_rx_rmt_recovery_batch(&stream_request,stream_rec_batch,&rec_count,true,true) &&
               (rec_count==6u || rec_count==3u)) {
                batch_built=true;
                if(rec_count==3u) {
                    /* Adaptive strided 3-slot dual-BIS batch for tight commercial
                     * Max_PDU==SDU streams (e.g. [B1c0,B1c1,B2c2] or [B1c0,B1c2,B2c1]). */
                    admit=standalone_load_and_fit(now,stream_rec_batch,3u,has_cutoff,cutoff,min_lead);
                    if(!admit) {
                        admit=standalone_try_defer_fit(now,has_cutoff,stream_rec_batch,3u,min_lead,
                            &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                    }
                    if(!admit) {
                        unsigned b2i=(stream_rec_batch[1].bis==2u)?1u:2u;
                        c3_iso_sched_request_t strided_pair[2]={
                            stream_rec_batch[0],
                            stream_rec_batch[b2i]
                        };
                        strided_pair[1].token=2u;
                        admit=standalone_load_and_fit(now,strided_pair,2u,has_cutoff,cutoff,min_lead);
                        if(!admit) {
                            admit=standalone_try_defer_fit(now,has_cutoff,strided_pair,2u,min_lead,
                                &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                        }
                    }
                } else {
                static const unsigned slices[3]={6u,4u,3u};
                uint64_t span6=standalone_elapsed(stream_rec_batch[5].start_hus,stream_rec_batch[0].start_hus)+
                               stream_rec_batch[5].duration_hus;
                /* Drop 6-copy to 4-copy on ADV-overlapping intervals only when
                 * span6 > 13500 hus (6.75 ms, e.g. MaxPDU=251 at 13880 hus);
                 * MaxPDU=225 (12840 hus) leaves 7160 hus free for 1-ch ADV. */
                unsigned first_slice=(adv_overlap && span6>13500u)?1u:0u;
                const bool batch_interleaved=(stream_rec_batch[1].bis==2u);
                /* 1. Try 6-copy then 4-copy WITHOUT deferring ACL first so ACL
                 *    events landing in Gap #2 execute cleanly and keep
                 *    acl_skip_streak / lld_con RX-window drift small. */
                for(unsigned si=first_slice;si<2u && !admit;++si) {
                    admit=standalone_load_and_fit(now,stream_rec_batch,slices[si],has_cutoff,cutoff,min_lead);
                }
#if C3_CIS_RE_RT_SCHED
                /* 1b. For Interleaved packing, once ACL has been deferred at
                 *     least twice in a row, allow a tight [B1c0, B2c0] pair
                 *     (~1.95 ms) without deferring ACL so mid-interval Gap #2
                 *     ACL phases (e.g. 3.75/5.00 ms) execute cleanly and reset
                 *     acl_skip_streak before hitting acl_defer_max. */
                if(!admit && batch_interleaved && c3_rt_sched_acl_skip_streak()>=2u) {
                    c3_iso_sched_request_t c0_pair[2]={
                        stream_rec_batch[0],
                        stream_rec_batch[1]
                    };
                    c0_pair[1].token=2u;
                    admit=standalone_load_and_fit(now,c0_pair,2u,has_cutoff,cutoff,min_lead);
                }
#endif
                /* 2. When ACL collides with BIS1/BIS2 c0 and must be deferred,
                 *    run full 6-copy (3+3) first so both BIS channels retain
                 *    c1/c2 RF recovery across the deferred interval. */
                if(!admit && first_slice==0u) {
                    admit=standalone_try_defer_fit(now,has_cutoff,stream_rec_batch,slices[0],min_lead,
                        &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                }
                if(!admit) {
                    admit=standalone_try_defer_fit(now,has_cutoff,stream_rec_batch,slices[1],min_lead,
                        &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                }
                if(!admit) {
                    c3_iso_sched_request_t c0_pair[2]={
                        stream_rec_batch[0],
                        stream_rec_batch[batch_interleaved?1u:3u]
                    };
                    c0_pair[1].token=2u;
                    if(batch_interleaved) {
                        admit=standalone_load_and_fit(now,c0_pair,2u,has_cutoff,cutoff,min_lead);
                    }
                    if(!admit) {
                        admit=standalone_try_defer_fit(now,has_cutoff,c0_pair,2u,min_lead,
                            &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                    }
                }
                if(!admit && !batch_interleaved) {
                    admit=standalone_load_and_fit(now,stream_rec_batch,slices[2],has_cutoff,cutoff,min_lead);
                    if(!admit) {
                        admit=standalone_try_defer_fit(now,has_cutoff,stream_rec_batch,slices[2],min_lead,
                            &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                    }
                    if(admit)used_primary_only=true;
                }
                }
            }
            if(!admit && !batch_built && stream_request.bis==1u) {
                stream_chain[0]=stream_request;
                if(c3_acl_controller_rx_chain_partner(&stream_request,&stream_chain[1])) {
                    admit=standalone_load_and_fit(now,stream_chain,2u,has_cutoff,cutoff,min_lead);
                    if(!admit) {
                        admit=standalone_try_defer_fit(now,has_cutoff,stream_chain,2u,min_lead,
                            &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                    }
                }
            }
#endif
            if(!admit && !batch_built &&
               c3_acl_controller_rx_rmt_recovery_batch(&stream_request,stream_rec_batch,&rec_count,false,false) &&
               rec_count==3u) {
                admit=standalone_load_and_fit(now,stream_rec_batch,3u,has_cutoff,cutoff,min_lead);
                if(!admit) {
                    admit=standalone_try_defer_fit(now,has_cutoff,stream_rec_batch,3u,min_lead,
                        &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                }
                if(admit && C3_CIS_RE_ACL_STREAM_ISR_CHAIN && stream_request.bis==1u)used_primary_only=true;
            }
        } else {
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(stream_request.bis==1u) {
                stream_chain[0]=stream_request;
                if(c3_acl_controller_rx_chain_partner(&stream_request,&stream_chain[1])) {
                    admit=standalone_load_and_fit(now,stream_chain,2u,has_cutoff,cutoff,min_lead);
                    if(!admit) {
                        admit=standalone_try_defer_fit(now,has_cutoff,stream_chain,2u,min_lead,
                            &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
                    }
                }
            }
#endif
        }
#elif C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        stream_chain[0]=stream_request;
        unsigned count=1u;
        if(stream_request.bis==1u && c3_acl_controller_rx_chain_partner(&stream_request,&stream_chain[1]))
            count=2u;
        admit=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_chain,count,
            NULL,0u,now,min_lead,&stream_workspace) &&
            standalone_check_fit(&stream_model,stream_generation,now,has_cutoff,cutoff,min_lead);
#endif
        if(!admit) {
            admit=standalone_load_and_fit(now,&stream_request,1u,has_cutoff,cutoff,min_lead);
            if(!admit) {
                admit=standalone_try_defer_fit(now,has_cutoff,&stream_request,1u,min_lead,
                    &defer_cached,&defer_valid,&defer_has_cutoff,&defer_cutoff,&used_acl_defer);
            }
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(admit && stream_request.bis==1u)used_primary_only=true;
#endif
        }
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
f3_et_done:
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        if(used_primary_only)atomic_fetch_add(&isr_chain_primary_only,1u);
#else
        (void)used_primary_only;
#endif
        ok=admit;
        if(ok)atomic_fetch_add(&stream_stage[2],1u);
        if(!ok) {
            atomic_fetch_add_explicit(&diag_fit_fail,1u,memory_order_relaxed);
            stream_second=(c3_acl_timing_snapshot_t){0};
            stream_refusal(now);
        }
    }
    if(ok)atomic_fetch_add(&stream_stage[3],1u);
    if(ok)ok=c3_activity_guard_standalone_slots_free();
    if(ok)atomic_fetch_add(&stream_stage[4],1u);
    atomic_fetch_add(&stream_checks,1u);
    if(ok) {
        if(selected)atomic_fetch_add(&fit_by_bis_copy[stream_request.bis-1u][stream_request.copy],1u);
        atomic_fetch_add(&stream_fits,1u);
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
        if(f3_et_pairs>0u) {
            c3_acl_controller_noop_try_standalone_f3_et(&stream_model,f3_et_pairs,used_acl_defer);
        } else
#endif
        c3_acl_controller_noop_try_standalone(&stream_model,used_acl_defer);
    }
}
#else
static void stream_poll(void)
{
    uint16_t handle;
    if(!c3_acl_controller_noop_ready(&handle))return;
    /* Controller task only. The owner publishes ready after backing/rearm.
     * Capture concrete native ACL timing here, not a stale host mailbox. */
    portENTER_CRITICAL(&mux);
    bool ok=c3_coex_acl_timing_capture(handle,&current) &&
        c3_coex_acl_timing_capture(handle,&stream_second);
    if(ok)atomic_fetch_add(&stream_stage[0],1u);
    uint64_t now=(uint64_t)stream_second.captured_coarse*625u+stream_second.captured_fine;
#if C3_CIS_RE_ACL_STREAM_PROFILE
    if(ok)c3_acl_controller_rx_prof_poll(now);
#endif
    if(ok)ok=c3_acl_controller_rx_request(now,&stream_request);
    if(ok)atomic_fetch_add(&stream_stage[1],1u);
    bool selected=ok && stream_request.bis>=1u && stream_request.bis<=2u && stream_request.copy<3u;
    if(selected)atomic_fetch_add(&request_by_bis_copy[stream_request.bis-1u][stream_request.copy],1u);
    if(++stream_generation==0u)++stream_generation;
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
    if(ok) {
        stream_pair[0]=stream_request;
        unsigned count=1u;
        if(stream_request.copy==0u) {
            ok=c3_acl_controller_rx_pair_tail(&stream_request,&stream_pair[1]);count=2u;
        }
        if(ok)ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_pair,count,
            NULL,0u,now,3075u,&stream_workspace);
    }
    if(ok)atomic_fetch_add(&stream_stage[2],1u);
    if(ok) {
        ok=c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
            handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
        if(!ok && stream_model.count==2u) {
            if(++stream_generation==0u)++stream_generation;
            ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,&stream_request,1u,
                NULL,0u,now,3075u,&stream_workspace) &&
                c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                    handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
            if(ok)atomic_fetch_add(&pair_primary_only,1u);
        }
#endif
        if(!ok)stream_refusal(now);
    }
#elif C3_CIS_RE_RMT_COPY_RECOVERY
    if(ok) {
        bool admit=false,used_primary_only=false;
        if(stream_request.copy==0u) {
            unsigned rec_count=0u;
            bool batch_built=false;
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(stream_request.bis==1u) {
                if(c3_acl_controller_rx_rmt_recovery_batch(&stream_request,stream_rec_batch,&rec_count,true,true) &&
                   rec_count==6u) {
                    batch_built=true;
                    const bool batch_interleaved=(stream_rec_batch[1].bis==2u);
                    static const unsigned seq_slices[3]={6u,4u,3u};
                    static const unsigned ilv_slices[3]={6u,4u,2u};
                    const unsigned *slices=batch_interleaved?ilv_slices:seq_slices;
                    for(unsigned si=0u;si<3u && !admit;++si) {
                        if(++stream_generation==0u)++stream_generation;
                        admit=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_rec_batch,slices[si],
                            NULL,0u,now,3075u,&stream_workspace) &&
                            c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                                handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
                        if(admit && slices[si]==3u)used_primary_only=true;
                    }
                }
            }
#endif
            if(!admit && !batch_built &&
               c3_acl_controller_rx_rmt_recovery_batch(&stream_request,stream_rec_batch,&rec_count,false,false) &&
               rec_count==3u) {
                if(++stream_generation==0u)++stream_generation;
                admit=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_rec_batch,3u,
                    NULL,0u,now,3075u,&stream_workspace) &&
                    c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                        handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
                if(admit && C3_CIS_RE_ACL_STREAM_ISR_CHAIN && stream_request.bis==1u)used_primary_only=true;
            }
        } else {
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(stream_request.bis==1u) {
                stream_chain[0]=stream_request;
                if(c3_acl_controller_rx_chain_partner(&stream_request,&stream_chain[1])) {
                    if(++stream_generation==0u)++stream_generation;
                    admit=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_chain,2u,
                        NULL,0u,now,3075u,&stream_workspace) &&
                        c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                            handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
                }
            }
#endif
        }
        if(!admit) {
            if(++stream_generation==0u)++stream_generation;
            admit=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,&stream_request,1u,
                NULL,0u,now,3075u,&stream_workspace) &&
                c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                    handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(admit && stream_request.bis==1u)used_primary_only=true;
#endif
        }
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        if(used_primary_only)atomic_fetch_add(&isr_chain_primary_only,1u);
#else
        (void)used_primary_only;
#endif
        ok=admit;
        if(ok)atomic_fetch_add(&stream_stage[2],1u);
        if(!ok)stream_refusal(now);
    }
#elif C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    if(ok) {
        stream_chain[0]=stream_request;
        unsigned count=1u;
        if(stream_request.bis==1u && c3_acl_controller_rx_chain_partner(&stream_request,&stream_chain[1]))
            count=2u;
        ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,stream_chain,count,
            NULL,0u,now,3075u,&stream_workspace);
    }
    if(ok)atomic_fetch_add(&stream_stage[2],1u);
    if(ok) {
        ok=c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
            handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
        if(!ok && stream_model.count==2u) {
            if(++stream_generation==0u)++stream_generation;
            ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,&stream_request,1u,
                NULL,0u,now,3075u,&stream_workspace) &&
                c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
                    handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
            if(ok)atomic_fetch_add(&isr_chain_primary_only,1u);
        }
        if(!ok)stream_refusal(now);
    }
#else
    if(ok)ok=c3_iso_scheduler_load_workspace(&stream_model,stream_generation,&stream_request,1u,
        NULL,0u,now,3075u,&stream_workspace);
    if(ok)atomic_fetch_add(&stream_stage[2],1u);
    if(ok) {
        ok=c3_acl_protection_before_anchor(&stream_model,stream_generation,&current,&stream_second,
            handle,now,2000u,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,3075u);
        if(!ok)stream_refusal(now);
    }
#endif
    if(ok)atomic_fetch_add(&stream_stage[3],1u);
    if(ok) {
        static const uint8_t ids[7]={2,3,8,4,5,6,7};uint16_t mask=0;
        ok=c3_coex_backing_preview(handle,&stream_second,&backing) &&
            c3_backing_observation_validate(&backing,handle,ids,7u,&mask);
    }
    if(ok)atomic_fetch_add(&stream_stage[4],1u);
    atomic_fetch_add(&stream_checks,1u);
    if(ok){
        if(selected)atomic_fetch_add(&fit_by_bis_copy[stream_request.bis-1u][stream_request.copy],1u);
        atomic_fetch_add(&stream_fits,1u);c3_acl_controller_noop_try(&stream_model,&stream_second);
    }
    portEXIT_CRITICAL(&mux);
}
#endif
#endif
void c3_acl_controller_preflight_poll(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    stream_poll();return;
#endif
    unsigned expected=2u;
    if(!atomic_compare_exchange_strong_explicit(&state,&expected,3u,
        memory_order_acquire,memory_order_relaxed))return;
    result.task=(uintptr_t)xTaskGetCurrentTaskHandle();
    result.handle=request.handle;result.event=request.timing.identity.event_counter;
    result.offered_tick=request.offered_tick;result.tick=(uint32_t)xTaskGetTickCount();
    result.before=result.after=0;result.captured=result.fit=result.backing_valid=false;
    result.backing_mask=0;
    portENTER_CRITICAL(&mux);
    uint32_t begin=esp_cpu_get_cycle_count();
    result.readable=c3_acl_epoch_current(&result.before);
    if(result.readable && result.before==request.timing.lifecycle_epoch) {
        result.captured=c3_coex_acl_timing_capture(request.handle,&current);
        if(result.captured)result.fit=c3_acl_protection_before_anchor(&request.model,
            request.model.generation,&request.timing,&current,request.handle,
            (uint64_t)current.captured_coarse*625u+current.captured_fine,2000u,2500u,2500u,3075u);
    }
    if(result.fit) {
        static const uint8_t ids[7]={2,3,8,4,5,6,7};
        result.backing_valid=c3_coex_backing_preview(request.handle,&current,&backing) &&
            c3_backing_observation_validate(&backing,request.handle,ids,7u,&result.backing_mask);
    }
    bool stable=c3_acl_epoch_current(&result.after) && result.after==result.before;
    result.fit=result.fit && stable;
    result.backing_valid=result.backing_valid && stable;
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
    bool permitted=result.fit;
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
    permitted=permitted && result.backing_valid;
#endif
    if(permitted)c3_acl_controller_noop_try(&request.model,&current);
#endif
    result.cycles=esp_cpu_get_cycle_count()-begin;
    portEXIT_CRITICAL(&mux);
    atomic_store_explicit(&state,4u,memory_order_release);
}
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
static void log_result(const preflight_result_t *value)
{
    ESP_LOGI("c3_acl_ctrl_check","task=%08" PRIxPTR " name=%s handle=%u event=%u delay_ticks=%" PRIu32
        " readable=%u captured=%u fit=%u epoch=%" PRIu32 "/%" PRIu32 " cycles=%" PRIu32
        " dropped=%u preflight_only=%u backing_preview=%u backing_mask=%03x writes=0 lease=0",
        value->task,pcTaskGetName((TaskHandle_t)value->task),value->handle,value->event,
        value->tick-value->offered_tick,value->readable,value->captured,value->fit,
        value->before,value->after,value->cycles,atomic_load_explicit(&dropped,memory_order_relaxed),!C3_CIS_RE_ACL_CONTROLLER_NOOP,value->backing_valid,value->backing_mask);
}
#endif
void c3_acl_controller_preflight_drain(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
    c3_acl_controller_noop_drain();
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    bool stream_clean;
    if(!refusal_logged && c3_acl_controller_stream_done(&stream_clean)) {
        refusal_logged=true;
        for(unsigned b=0;b<2u;++b)
            ESP_LOGI("c3_acl_ctrl_admission","bis=%u requests=%u/%u/%u fits=%u/%u/%u",
                b+1u,atomic_load(&request_by_bis_copy[b][0]),atomic_load(&request_by_bis_copy[b][1]),
                atomic_load(&request_by_bis_copy[b][2]),atomic_load(&fit_by_bis_copy[b][0]),
                atomic_load(&fit_by_bis_copy[b][1]),atomic_load(&fit_by_bis_copy[b][2]));
        unsigned n=atomic_load_explicit(&refusal_count,memory_order_acquire);
        ESP_LOGI("c3_acl_ctrl_refusal","records=%u dropped=%u",n,atomic_load(&refusal_dropped));
#if defined(C3_CIS_RE_STREAM_VERBOSE_DEBUG) && C3_CIS_RE_STREAM_VERBOSE_DEBUG
        for(unsigned i=0;i<n;++i)
            ESP_LOGI("c3_acl_ctrl_refusal","bis=%u copy=%u payload=%" PRIu64 " now_hus=%" PRIu64
                " receive_hus=%" PRIu64 " acl_hus=%" PRIu64 " acl_event=%u",
                refusals[i].bis,refusals[i].copy+1u,refusals[i].payload,refusals[i].now,
                refusals[i].receive,refusals[i].acl,refusals[i].event);
#endif
    }
    static bool stream_summary_logged;
#if defined(C3_CIS_RE_STREAM_VERBOSE_DEBUG) && C3_CIS_RE_STREAM_VERBOSE_DEBUG
    const bool log_summary=true;
#else
    const bool log_summary=(!stream_summary_logged && c3_acl_controller_stream_done(&stream_clean));
#endif
    if(log_summary) {
        if(c3_acl_controller_stream_done(&stream_clean))stream_summary_logged=true;
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
        ESP_LOGI("c3_acl_ctrl_stream","primary_only=%u",atomic_load(&pair_primary_only));
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        ESP_LOGI("c3_acl_ctrl_stream","isr_chain_primary_only=%u",atomic_load(&isr_chain_primary_only));
#endif
        ESP_LOGI("c3_acl_ctrl_stream","controller_checks=%u fits=%u",atomic_load(&stream_checks),atomic_load(&stream_fits));
        ESP_LOGI("c3_acl_ctrl_stream","wakes=%u errors=%u",atomic_load(&stream_wakes),atomic_load(&stream_wake_errors));
        ESP_LOGI("c3_acl_ctrl_stream","stages capture/request/model/protection/backing=%u/%u/%u/%u/%u",atomic_load(&stream_stage[0]),atomic_load(&stream_stage[1]),atomic_load(&stream_stage[2]),atomic_load(&stream_stage[3]),atomic_load(&stream_stage[4]));
    }
#elif C3_CIS_RE_ACL_CONTROLLER_BUFFERED
    unsigned r=atomic_load_explicit(&receipt_read,memory_order_relaxed);
    unsigned w=atomic_load_explicit(&receipt_write,memory_order_acquire);
    while(r!=w) {
        log_result(&receipts[r%RECEIPTS]);
        atomic_store_explicit(&receipt_read,++r,memory_order_release);
    }
#else
    if(atomic_load_explicit(&state,memory_order_acquire)!=4u)return;
    log_result(&result);
    atomic_store_explicit(&state,0u,memory_order_release);
#endif
}

void c3_acl_controller_preflight_get_standalone_diag(uint32_t out[9])
{
    if(!out)return;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM && C3_CIS_RE_STANDALONE_STREAM
    out[0]=atomic_load_explicit(&diag_prog_busy,memory_order_relaxed);
    out[1]=atomic_load_explicit(&diag_arb_busy,memory_order_relaxed);
    out[2]=atomic_load_explicit(&diag_wait_close,memory_order_relaxed);
    out[3]=atomic_load_explicit(&diag_acl_prio,memory_order_relaxed);
    out[4]=atomic_load_explicit(&diag_acl_close,memory_order_relaxed);
    out[5]=atomic_load_explicit(&diag_acl_nondef,memory_order_relaxed);
    out[6]=atomic_load_explicit(&diag_acl_streak,memory_order_relaxed);
    out[7]=atomic_load_explicit(&diag_fit_fail,memory_order_relaxed);
    out[8]=atomic_load_explicit(&diag_acl_prio_max,memory_order_relaxed);
#else
    for(unsigned i=0u;i<9u;++i)out[i]=0u;
#endif
}
