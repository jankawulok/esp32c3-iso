#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "c3_sched_insert_native.h"
#include "c3_sched_remove_native.h"
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
#include "c3_acl_controller_rx.h"
#endif
#include "c3_acl_controller_noop.h"
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
#include "c3_iso_arbiter_shadow.h"
extern uint8_t rwip_prog_delay;
static c3_iso_shadow_calendar_t receipt_replay_scratch;
#endif
#include "c3_acl_epoch.h"
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
#include "c3_activity_guard.h"
#include "c3_backing_observation.h"
#endif
#include "c3_rx_param_probe.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdatomic.h>
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
/* Sampler-owned acquire/release lifecycle; controller only validates.
 * 0=unacquired, 1=held, 2=released, 3=failed release (retained). */
static atomic_uint lease_state;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
static uint16_t stream_handle;
static DRAM_ATTR TaskHandle_t stream_owner;
static portMUX_TYPE stream_stop_mux=portMUX_INITIALIZER_UNLOCKED;
#endif
#endif
#include <inttypes.h>
/* Existing qualified raw132-byte node offsets, not a native C layout.
 * Same fixed-time flag mask as c3_split_radio. Optional RX delegates one
 * programmer event to c3_acl_controller_rx; ordinary nodes remain no-radio. */
extern uint8_t sch_arb_env[],sch_prog_env[];
#if C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH
#define NOOP_SLOTS 7u
#else
#define NOOP_SLOTS 3u
#endif
static DRAM_ATTR _Alignas(4) uint32_t nodes[NOOP_SLOTS][33];
/* UNUSED/CALLING/ACCEPTED/CALLBACK/RETIRED/UNCERTAIN. Default never recycles;
 * optional bounded experiment permits one qualified slot0 reuse. */
static DRAM_ATTR atomic_uint states[NOOP_SLOTS],ready;
static DRAM_ATTR atomic_bool fault;
static DRAM_ATTR atomic_uint called_mask,accepted_mask;
#if C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH
static atomic_bool batch_claimed;
static atomic_uint planned_mask;
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
static uint32_t reported_retired=UINT32_MAX;
#endif
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
static unsigned rx_slot;
#if C3_CIS_RE_ACL_CONTROLLER_RECYCLE && !C3_CIS_RE_ACL_CONTROLLER_STREAM
static bool recycled;
#endif
#endif
#endif
typedef struct {
    uint32_t requested_c,requested_f,callback_c,callback_f;
    uint32_t before,after,queue_before,queue_after,remove_rc,kind;
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    uint8_t prog_delay;
#endif
} noop_receipt_t;
static DRAM_ATTR noop_receipt_t receipts[NOOP_SLOTS];
static uint32_t insertion_rc[NOOP_SLOTS],publication_lead[NOOP_SLOTS];
static atomic_bool submit_logged[NOOP_SLOTS],receipt_logged[NOOP_SLOTS];
static bool fault_logged;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
/* Fixed software diagnostics; no native layout changes. One controller-task
 * producer; atomic counters permit task inspection without callback logging. */
typedef struct {
    atomic_uint entered,lease_refused,state_refused,claim_refused,inserted;
    atomic_uint publish_expired,insert_refused,snapshot_epoch;
    atomic_uint result[C3_ACL_ADMIT_RESULTS];
    atomic_uint samples,min_lead,max_lead,max_age;
} final_admission_t;
static final_admission_t final_admission[2][3];
static bool final_admission_logged;
static final_admission_t *final_admission_for(const c3_iso_scheduler_t *model)
{
    if(!model || !model->count)return NULL;
    const c3_iso_sched_request_t *r=&model->entries[0].request;
    return r->bis>=1u && r->bis<=2u && r->copy<3u?&final_admission[r->bis-1u][r->copy]:NULL;
}
static void final_admission_record(final_admission_t *v,const c3_iso_scheduler_t *model,
    const c3_acl_timing_snapshot_t *timing,uint64_t now,c3_acl_admission_result_t result)
{
    if(!v)return;
    uint64_t start=model->entries[0].request.start_hus;
    uint64_t captured=(uint64_t)timing->captured_coarse*625u+timing->captured_fine;
    uint64_t lead=start>=now?start-now:C3_ISO_SCHED_WRAP-(now-start);
    uint64_t age=now>=captured?now-captured:C3_ISO_SCHED_WRAP-(captured-now);
    uint32_t l=lead>UINT32_MAX?UINT32_MAX:(uint32_t)lead;
    uint32_t a=age>UINT32_MAX?UINT32_MAX:(uint32_t)age;
    if(!atomic_fetch_add(&v->samples,1u) || l<atomic_load(&v->min_lead))atomic_store(&v->min_lead,l);
    if(l>atomic_load(&v->max_lead))atomic_store(&v->max_lead,l);
    if(a>atomic_load(&v->max_age))atomic_store(&v->max_age,a);
    atomic_fetch_add(&v->result[result],1u);
    if(result==C3_ACL_ADMIT_SNAPSHOT) {
        uint32_t ticket;
        if(!c3_acl_epoch_current(&ticket) || ticket!=timing->lifecycle_epoch)
            atomic_fetch_add(&v->snapshot_epoch,1u);
    }
}
#endif

#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
static atomic_uint pair_started,pair_retired,pair_absent_checks,pair_expired;
#endif
static int IRAM_ATTR slot_of(uintptr_t object)
{
    for(unsigned i=0;i<NOOP_SLOTS;++i)if(object==(uintptr_t)nodes[i])return (int)i;
    return -1;
}
static uint32_t IRAM_ATTR queue_word(void)
{
    return *(volatile uint8_t *)(sch_prog_env+256u)|
        ((uint32_t)*(volatile uint8_t *)(sch_prog_env+257u)<<8)|
        ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<16);
}
static uint32_t IRAM_ATTR remove_own(uintptr_t object)
{
    c3_acl_epoch_transition_begin();
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    const uint32_t result=c3_sched_remove_native_dispatch((uint32_t)object,1u);
#else
    register uintptr_t a0 __asm__("a0")=object;
    register uintptr_t a1 __asm__("a1")=1u;
    __asm__ volatile("call __real_r_sch_arb_remove":"+r"(a0),"+r"(a1)::
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    uint32_t result=(uint32_t)a0;
#endif
    c3_acl_epoch_transition_end();return result;
}
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
static void IRAM_ATTR pair_notify_owner(void)
{
    if(!stream_owner)return;
    if(xPortInIsrContext()) {
        BaseType_t wake=pdFALSE;vTaskNotifyGiveFromISR(stream_owner,&wake);
        if(wake)portYIELD_FROM_ISR();
    } else xTaskNotifyGive(stream_owner);
}
#endif
static void IRAM_ATTR started(uintptr_t object)
{
    int slot=slot_of(object);unsigned expected=2u;
    if(slot<0 || !atomic_compare_exchange_strong_explicit(&states[slot],&expected,3u,
        memory_order_acquire,memory_order_relaxed)) {
        atomic_store_explicit(&fault,true,memory_order_release);return;
    }
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    atomic_fetch_add(&pair_started,1u);
#endif
    uint32_t *node=nodes[slot];noop_receipt_t *r=&receipts[slot];
    r->kind=1;r->requested_c=node[1];r->requested_f=node[2];
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    r->prog_delay=rwip_prog_delay;
#endif
    c3_rx_param_probe_time(&r->callback_c,&r->callback_f);
    r->before=*(volatile uint32_t *)(sch_arb_env+8u);
    r->queue_before=queue_word();r->remove_rc=UINT32_MAX;
    /* Do not touch a foreign active object or a live packet programmer. */
    bool empty=!(r->queue_before>>16) && (r->queue_before&255u)<16u &&
        (r->queue_before&255u)==((r->queue_before>>8)&255u);
#if C3_CIS_RE_ACL_CONTROLLER_RX
    bool receive=C3_CIS_RE_ACL_STREAM_PAIR_PROBE?
        (C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST || slot==1):(C3_CIS_RE_ACL_CONTROLLER_REPEAT || slot==0);
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
    if(slot==1 && c3_acl_controller_rx_pair_skip_tail())receive=false;
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
    if(receive && slot==1 && !empty && r->before==(uintptr_t)node &&
       c3_acl_controller_rx_pair_defer(object)) {
        r->kind=4u;return; /* Accepted, not programmed: native head still first. */
    }
#endif
    if(receive && r->before==(uintptr_t)node && empty) {
        r->kind=2;
        if(!c3_acl_controller_rx_start(object)) {
            atomic_store(&states[slot],5u);atomic_store(&fault,true);
        }
        return; /* Only the exact programmer retirement hook can retire RX. */
    }
#endif
    if(r->before==(uintptr_t)node && empty)
        r->remove_rc=remove_own(object);
    r->after=*(volatile uint32_t *)(sch_arb_env+8u);
    r->queue_after=queue_word();
    bool clean=empty && r->before==(uintptr_t)node && r->after==0u &&
        !r->remove_rc && r->queue_before==r->queue_after;
    atomic_store_explicit(&states[slot],clean?4u:5u,memory_order_release);
    if(!clean)atomic_store_explicit(&fault,true,memory_order_release);
    atomic_fetch_or_explicit(&ready,1u<<(unsigned)slot,memory_order_release);
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    if(clean){atomic_fetch_add(&pair_retired,1u);pair_notify_owner();}
#endif
}
static void IRAM_ATTR canceled(uintptr_t object)
{
    int slot=slot_of(object);
    if(slot>=0) {
        noop_receipt_t *r=&receipts[slot];r->kind=3u;
        c3_rx_param_probe_time(&r->callback_c,&r->callback_f);
        r->before=*(volatile uint32_t *)(sch_arb_env+8u);
        r->queue_before=queue_word();
        atomic_store_explicit(&states[slot],5u,memory_order_release);
    }
    atomic_store_explicit(&fault,true,memory_order_release);
    /* Never infer ownership absence from a cancel/defer callback. */
}
static void prepare_node(unsigned slot,uint64_t target,uint32_t flags)
{
    uint32_t *node=nodes[slot];
    for(unsigned i=0;i<33u;++i)node[i]=0;
    node[1]=target/625u;node[2]=target%625u;node[4]=625u;
#if C3_CIS_RE_ACL_CONTROLLER_RX
    if(C3_CIS_RE_ACL_STREAM_PAIR_PROBE?(C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST || slot==1):(C3_CIS_RE_ACL_CONTROLLER_REPEAT || slot==0))
        node[4]=C3_CIS_RE_ACL_CONTROLLER_BIS?3000u:2300u;
#endif
    node[5]=flags&0xffff3fffu;
    node[6]=(uint32_t)(uintptr_t)started;node[8]=(uint32_t)(uintptr_t)canceled;
    insertion_rc[slot]=UINT32_MAX;
}
static bool submit_node(unsigned slot,uint64_t target)
{
    uint32_t *node=nodes[slot];unsigned expected;
    atomic_fetch_or_explicit(&called_mask,1u<<slot,memory_order_relaxed);
    c3_acl_epoch_transition_begin();
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    insertion_rc[slot]=c3_sched_insert_native_dispatch((uint32_t)(uintptr_t)node);
#else
    register uintptr_t a0 __asm__("a0")=(uintptr_t)node;
    __asm__ volatile("call __real_r_sch_arb_insert":"+r"(a0)::
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    insertion_rc[slot]=(uint32_t)a0;
#endif
    c3_acl_epoch_transition_end();
    expected=1u;
    if(insertion_rc[slot] || node[1]!=target/625u || node[2]!=target%625u ||
       !atomic_compare_exchange_strong_explicit(&states[slot],&expected,2u,
        memory_order_release,memory_order_relaxed)) {
        atomic_store_explicit(&states[slot],5u,memory_order_release);
        atomic_store_explicit(&fault,true,memory_order_release);return false;
    }
    atomic_fetch_or_explicit(&accepted_mask,1u<<slot,memory_order_release);return true;
}
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_acl_controller_noop_ready(uint16_t *handle)
{
    if(!handle || atomic_load_explicit(&lease_state,memory_order_acquire)!=1u ||
       atomic_load_explicit(&batch_claimed,memory_order_acquire) || atomic_load(&fault))return false;
    *handle=stream_handle;return true;
}
#endif
void c3_acl_controller_noop_try(const c3_iso_scheduler_t *model,
    const c3_acl_timing_snapshot_t *timing)
{
    uint8_t first,omitted;uint32_t c,f;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    final_admission_t *trace=final_admission_for(model);
    if(trace)atomic_fetch_add(&trace->entered,1u);
#endif
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
    if(atomic_load_explicit(&lease_state,memory_order_acquire)!=1u || !timing ||
       !c3_activity_guard_acl_constructor_authorized(timing->identity.link_id)) {
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        if(trace)atomic_fetch_add(&trace->lease_refused,1u);
#endif
        return;
    }
#endif
#if C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH
    if(!model || !timing || atomic_load_explicit(&fault,memory_order_acquire) ||
       atomic_load_explicit(&batch_claimed,memory_order_acquire) ||
       !c3_acl_protection_selection(model,model->generation,&first,&omitted)) {
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        if(trace)atomic_fetch_add(&trace->state_refused,1u);
#endif
        return;
    }
    c3_rx_param_probe_time(&c,&f);
    c3_acl_admission_result_t admission=c3_acl_protection_check_before_anchor(model,model->generation,timing,timing,
        timing->identity.link_id,(uint64_t)c*625u+f,2000u,
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS,
#else
        2500u,2500u,
#endif
        3075u);
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    final_admission_record(trace,model,timing,(uint64_t)c*625u+f,admission);
#endif
    if(admission!=C3_ACL_ADMIT_OK)return;
    bool expected_batch=false;
    if(!atomic_compare_exchange_strong_explicit(&batch_claimed,&expected_batch,true,
        memory_order_acq_rel,memory_order_relaxed)) {
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        if(trace)atomic_fetch_add(&trace->claim_refused,1u);
#endif
        return;
    }
    unsigned planned=((1u<<model->count)-1u)&~omitted;
#if C3_CIS_RE_ACL_CONTROLLER_RX
    if(omitted&1u){atomic_store(&fault,true);return;}
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
    if(rx_slot>=NOOP_SLOTS){atomic_store(&fault,true);return;}
    planned=C3_CIS_RE_ACL_STREAM_PAIR_PROBE?((1u<<model->count)-1u):1u<<rx_slot;
#else
    planned=1u;
#endif
#endif
    #if C3_CIS_RE_ACL_CONTROLLER_STREAM
    atomic_store_explicit(&planned_mask,planned,memory_order_release);
#else
    atomic_fetch_or_explicit(&planned_mask,planned,memory_order_release);
#endif
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    if(!c3_acl_controller_rx_bind(timing->identity.link_id,&model->entries[(C3_CIS_RE_ACL_STREAM_PAIR_PROBE && !C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST)?1u:0u].request,
        C3_CIS_RE_ACL_STREAM_PAIR_PROBE && model->count==2u)) {
        atomic_store(&fault,true);return;
    }
#endif
    uint32_t flags=*(volatile uint32_t *)(timing->identity.link_env+20u);
    for(unsigned i=0;i<7u;++i)if(planned&(1u<<i)) {
        atomic_store_explicit(&states[i],1u,memory_order_relaxed);
        prepare_node(i,model->entries[(C3_CIS_RE_ACL_CONTROLLER_REPEAT && !C3_CIS_RE_ACL_STREAM_PAIR_PROBE)?0u:i].request.start_hus,flags);
    }
    for(unsigned i=0;i<7u;++i)if(planned&(1u<<i)) {
        c3_rx_param_probe_time(&c,&f);
        uint64_t now=(uint64_t)c*625u+f,target=model->entries[(C3_CIS_RE_ACL_CONTROLLER_REPEAT && !C3_CIS_RE_ACL_STREAM_PAIR_PROBE)?0u:i].request.start_hus;
        uint64_t lead=target>=now?target-now:C3_ISO_SCHED_WRAP-(now-target);
        publication_lead[i]=lead>UINT32_MAX?UINT32_MAX:(uint32_t)lead;
        if(lead<3075u || lead>=C3_ISO_SCHED_WRAP/2u) {
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
            if(trace)atomic_fetch_add(&trace->publish_expired,1u);
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
            bool unpublished=i==0u && !atomic_load(&called_mask) && !atomic_load(&accepted_mask) &&
                c3_acl_controller_rx_unpublished();
            for(unsigned j=0;j<2u && unpublished;++j) {
                uintptr_t own=(uintptr_t)nodes[j];
                unsigned st=atomic_load(&states[j]);
                if((st!=0u && st!=1u) || *(volatile uintptr_t *)(sch_arb_env+0u)==own ||
                   *(volatile uintptr_t *)(sch_arb_env+8u)==own ||
                   *(volatile uintptr_t *)(sch_arb_env+12u)==own)unpublished=false;
            }
            if(unpublished) {
                /* No insert call occurred, including an ambiguous refusal.
                 * Staged backing remains leased and checked for the next bind. */
                atomic_store(&states[0],0u);atomic_store(&states[1],0u);
                atomic_store(&planned_mask,0u);atomic_fetch_add(&pair_expired,1u);
                atomic_store_explicit(&batch_claimed,false,memory_order_release);return;
            }
#endif
            atomic_store_explicit(&states[i],5u,memory_order_release);
            atomic_store_explicit(&fault,true,memory_order_release);return;
        }
        if(!submit_node(i,target)) {
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
            if(trace)atomic_fetch_add(&trace->insert_refused,1u);
#endif
            return;
        }
    }
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(trace)atomic_fetch_add(&trace->inserted,1u);
#endif
#else
    unsigned expected=0u,slot=0;
    if(atomic_load_explicit(&fault,memory_order_acquire))return;
    while(slot<NOOP_SLOTS && atomic_load_explicit(&states[slot],memory_order_acquire)==4u)++slot;
    if(slot==NOOP_SLOTS)return;
    if(!model || !timing ||
       !c3_acl_protection_selection(model,model->generation,&first,&omitted) ||
       !atomic_compare_exchange_strong_explicit(&states[slot],&expected,1u,
        memory_order_acquire,memory_order_relaxed))return;
    c3_rx_param_probe_time(&c,&f);
    if(!c3_acl_protection_before_anchor(model,model->generation,timing,timing,
        timing->identity.link_id,(uint64_t)c*625u+f,2000u,2500u,2500u,3075u)) {
        /* No native call; leave this slot unused. */
        atomic_store_explicit(&states[slot],0u,memory_order_release);return;
    }
    uint64_t target=model->entries[first].request.start_hus;
    prepare_node(slot,target,*(volatile uint32_t *)(timing->identity.link_env+20u));
    (void)submit_node(slot,target);
#endif
}

void c3_acl_controller_noop_drain(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    bool clean;
    if(!final_admission_logged && c3_acl_controller_stream_done(&clean)) {
        final_admission_logged=true;
        for(unsigned b=0;b<2u;++b)for(unsigned c=0;c<3u;++c) {
            const final_admission_t *v=&final_admission[b][c];
            if(!atomic_load(&v->entered))continue;
            ESP_LOGI("c3_acl_ctrl_final","bis=%u copy=%u entered=%u lease=%u state=%u claim=%u inserted=%u",
                b+1u,c+1u,atomic_load(&v->entered),atomic_load(&v->lease_refused),
                atomic_load(&v->state_refused),atomic_load(&v->claim_refused),atomic_load(&v->inserted));
            ESP_LOGI("c3_acl_ctrl_final","bis=%u copy=%u expired=%u insert_refused=%u snapshot_epoch=%u",
                b+1u,c+1u,atomic_load(&v->publish_expired),atomic_load(&v->insert_refused),
                atomic_load(&v->snapshot_epoch));
            ESP_LOGI("c3_acl_ctrl_final","bis=%u copy=%u lead_min/max_hus=%u/%u age_max_hus=%u",
                b+1u,c+1u,atomic_load(&v->min_lead),atomic_load(&v->max_lead),atomic_load(&v->max_age));
            for(unsigned r=0;r<C3_ACL_ADMIT_RESULTS;++r)
                if(atomic_load(&v->result[r]))ESP_LOGI("c3_acl_ctrl_final","bis=%u copy=%u reason=%u count=%u",
                    b+1u,c+1u,r,atomic_load(&v->result[r]));
        }
    }
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
    c3_acl_controller_rx_drain();
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE && !C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    if(!atomic_load(&receipt_logged[0]) && atomic_load(&states[0])==4u && atomic_load(&states[1])==4u) {
        atomic_store(&receipt_logged[0],true);
        for(unsigned i=0;i<2u;++i) {
            noop_receipt_t *r=&receipts[i];
            ESP_LOGI("c3_acl_ctrl_pair","slot=%u state=%u kind=%" PRIu32 " insert=%" PRIu32
                " lead_hus=%" PRIu32 " requested=%" PRIu32 ",%" PRIu32 " callback=%" PRIu32 ",%" PRIu32
                " queue=%06" PRIx32 "->%06" PRIx32 " remove=%" PRIu32,
                i,atomic_load(&states[i]),r->kind,insertion_rc[i],publication_lead[i],
                r->requested_c,r->requested_f,r->callback_c,r->callback_f,r->queue_before,r->queue_after,r->remove_rc);
        }
    }
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    ESP_LOGI("c3_acl_ctrl_stream","native_nodes started=%u retired=%u absent_checks=%u",
        atomic_load(&pair_started),atomic_load(&pair_retired),atomic_load(&pair_absent_checks));
    ESP_LOGI("c3_acl_ctrl_stream","unpublished_expired=%u",atomic_load(&pair_expired));
#endif
    if(atomic_load_explicit(&fault,memory_order_acquire) && !fault_logged) {
        ESP_LOGE("c3_acl_ctrl_noop","fault latched; nodes retained and further submissions disabled");
        fault_logged=true;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        for(unsigned i=0;i<NOOP_SLOTS;++i) {
            ESP_LOGE("c3_acl_ctrl_noop","fault slot=%u state=%u insert=%" PRIu32 " lead=%" PRIu32 " node=%08" PRIxPTR " requested=%" PRIu32 ",%" PRIu32,
                i,atomic_load(&states[i]),insertion_rc[i],publication_lead[i],(uintptr_t)nodes[i],nodes[i][1],nodes[i][2]);
            const noop_receipt_t *r=&receipts[i];
            ESP_LOGE("c3_acl_ctrl_noop","fault receipt slot=%u kind=%" PRIu32
                " callback=%" PRIu32 ",%" PRIu32 " active=%08" PRIx32 "->%08" PRIx32
                " queue=%06" PRIx32 "->%06" PRIx32 " remove=%" PRIu32,
                i,r->kind,r->callback_c,r->callback_f,r->before,r->after,
                r->queue_before,r->queue_after,r->remove_rc);
        }
        c3_acl_controller_stream_finish(false);
#endif
    }
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
#if C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH
    uint32_t retired=0;
    for(unsigned i=0;i<NOOP_SLOTS;++i)
        if(atomic_load_explicit(&states[i],memory_order_acquire)==4u)retired|=1u<<i;
    if(atomic_load_explicit(&batch_claimed,memory_order_acquire) && retired!=reported_retired) {
        ESP_LOGI("c3_acl_ctrl_noop","batch planned=%02x called=%02x accepted=%02x retired=%02" PRIx32 " fault=%u",
            atomic_load_explicit(&planned_mask,memory_order_acquire),
            atomic_load_explicit(&called_mask,memory_order_acquire),
            atomic_load_explicit(&accepted_mask,memory_order_acquire),retired,
            atomic_load_explicit(&fault,memory_order_acquire));
        reported_retired=retired;
    }
#endif
    for(unsigned i=0;i<NOOP_SLOTS;++i) {
        unsigned status=atomic_load_explicit(&states[i],memory_order_acquire);
        if(status && !submit_logged[i]) {
            ESP_LOGI("c3_acl_ctrl_noop","slot=%u state=%u node=%08" PRIxPTR " insert_rc=%" PRIu32
                " requested=%" PRIu32 ",%" PRIu32 " duration_hus=%" PRIu32 " rx_enabled=%u lead_hus=%" PRIu32,
                i,status,(uintptr_t)nodes[i],insertion_rc[i],nodes[i][1],nodes[i][2],nodes[i][4],C3_CIS_RE_ACL_CONTROLLER_RX,publication_lead[i]);submit_logged[i]=true;
        }
        if((atomic_load_explicit(&ready,memory_order_acquire)&(1u<<i)) && !receipt_logged[i]) {
            const noop_receipt_t *r=&receipts[i];
            ESP_LOGI("c3_acl_ctrl_noop","receipt slot=%u state=%u kind=%" PRIu32 " requested=%" PRIu32 ",%" PRIu32
                " callback=%" PRIu32 ",%" PRIu32 " active=%08" PRIx32 "->%08" PRIx32
                " queue=%06" PRIx32 "->%06" PRIx32 " remove_rc=%" PRIu32,
                i,status,r->kind,r->requested_c,r->requested_f,r->callback_c,r->callback_f,
                r->before,r->after,r->queue_before,r->queue_after,r->remove_rc);
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
            const c3_iso_shadow_noop_receipt_t observed={
                .object=(uintptr_t)nodes[i],.active_before=r->before,.active_after=r->after,
                .queue_before=r->queue_before,.queue_after=r->queue_after,
                .insert_rc=insertion_rc[i],.remove_rc=r->remove_rc,.kind=r->kind,
                .requested_coarse=r->requested_c,.requested_fine=r->requested_f,
                .callback_coarse=r->callback_c,.callback_fine=r->callback_f,
                .duration_hus=nodes[i][4],.prog_delay=r->prog_delay,.retired=status==4u};
            ESP_LOGI("c3_arb_replay","slot=%u lifecycle_class=%u insertion_compared=0",
                i,(unsigned)c3_iso_shadow_noop_replay(&observed,&receipt_replay_scratch));
#endif
            receipt_logged[i]=true;
        }
    }
#endif
}

#if C3_CIS_RE_ACL_CONTROLLER_LEASE
void c3_acl_controller_noop_owner_poll(uint16_t handle)
{
#if C3_CIS_RE_ACL_CONTROLLER_RX
    if(c3_acl_controller_rx_faulted())atomic_store(&fault,true);
#endif
    unsigned state=atomic_load_explicit(&lease_state,memory_order_acquire);
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(state==1u && !atomic_load_explicit(&batch_claimed,memory_order_acquire) &&
       (c3_acl_controller_stream_stopping() || !c3_acl_controller_rx_source_ready())) {
        /* Close the software admission gate before examining any native node.
         * An already accepted native node is handled by normal retirement. */
        bool claim=false,absent=true;
        portENTER_CRITICAL(&stream_stop_mux);
        if(atomic_load(&lease_state)==1u && !atomic_load(&batch_claimed)) {
            atomic_store_explicit(&lease_state,3u,memory_order_release);claim=true;
            for(unsigned i=0;i<NOOP_SLOTS;++i) {
                uintptr_t node=(uintptr_t)nodes[i];unsigned st=atomic_load(&states[i]);
                if((st!=0u && st!=4u) || *(volatile uintptr_t *)(sch_arb_env+0u)==node ||
                   *(volatile uintptr_t *)(sch_arb_env+8u)==node ||
                   *(volatile uintptr_t *)(sch_arb_env+12u)==node)absent=false;
            }
        }
        portEXIT_CRITICAL(&stream_stop_mux);
        if(claim) {
            bool restored=absent && c3_acl_controller_stream_cancel_idle() && c3_coex_backing_stage(handle,true);
            bool released=restored && c3_activity_guard_abort_acl_unstarted();
            atomic_store_explicit(&lease_state,released?2u:3u,memory_order_release);
            c3_acl_controller_stream_finish(released);
            ESP_LOGI("c3_acl_ctrl_lease","idle release=%u all_nodes_absent=%u restored=%u",released,absent,restored);
            return;
        }
    }
#endif
    if(state==0u && handle!=UINT16_MAX) {
#if C3_CIS_RE_ACL_CONTROLLER_BIS
        if(!c3_acl_controller_rx_source_ready())return;
#endif
        static const uint8_t ids[7]={2,3,8,4,5,6,7};
        if(c3_activity_guard_acquire_acl_constructor_map(handle,ids)) {
            bool staged=true;
#if C3_CIS_RE_ACL_CONTROLLER_STAGE
            staged=c3_coex_backing_stage(handle,false);
#if C3_CIS_RE_ACL_CONTROLLER_RX
            staged=staged && c3_acl_controller_rx_prepare();
#endif
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
            stream_handle=handle;stream_owner=xTaskGetCurrentTaskHandle();
#endif
            atomic_store_explicit(&lease_state,staged?1u:3u,memory_order_release);
            ESP_LOGI("c3_acl_ctrl_lease","acquired handle=%u mask=1fc stage_enabled=%u stage_ok=%u rx_enabled=%u",
                handle,C3_CIS_RE_ACL_CONTROLLER_STAGE,staged,C3_CIS_RE_ACL_CONTROLLER_RX);
        }
    } else if(state==1u && atomic_load_explicit(&batch_claimed,memory_order_acquire) &&
              !atomic_load_explicit(&fault,memory_order_acquire)) {
        unsigned planned=atomic_load_explicit(&planned_mask,memory_order_acquire);
        if(!planned)return;
        for(unsigned i=0;i<NOOP_SLOTS;++i)if((planned&(1u<<i)) &&
            atomic_load_explicit(&states[i],memory_order_acquire)!=4u)return;
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
        if(!c3_acl_controller_rx_reported())return;
        unsigned next_slot=C3_CIS_RE_ACL_STREAM_PAIR_REPEAT?0u:
            (C3_CIS_RE_ACL_STREAM_PAIR_PROBE?NOOP_SLOTS:rx_slot+1u);
#if C3_CIS_RE_ACL_CONTROLLER_RECYCLE
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        if(!C3_CIS_RE_ACL_STREAM_PAIR_PROBE)next_slot%=NOOP_SLOTS;
        bool recycle=next_slot<NOOP_SLOTS && atomic_load_explicit(&states[next_slot],memory_order_acquire)==4u;
#else
        bool recycle=!recycled && next_slot==NOOP_SLOTS;
        if(recycled)next_slot=NOOP_SLOTS; /* One reuse only, not an unbounded loop. */
#endif
        if(recycle) {
            /* Raw receipt storage must not be overwritten while the logger
             * still reads it. Packet receipts have already been archived above. */
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
            if(!atomic_load_explicit(&receipt_logged[0],memory_order_acquire))return;
#endif
            if(!c3_acl_controller_rx_node_absent((uintptr_t)nodes[C3_CIS_RE_ACL_CONTROLLER_STREAM?next_slot:0u])) {
                atomic_store_explicit(&lease_state,3u,memory_order_release);
                ESP_LOGE("c3_acl_ctrl_lease","recycle reference check failed; ownership retained");return;
            }
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
            unsigned tail_state=atomic_load_explicit(&states[1],memory_order_acquire);
            if((tail_state!=0u && tail_state!=4u) ||
               (tail_state==4u && !c3_acl_controller_rx_node_absent((uintptr_t)nodes[1]))) {
                atomic_store_explicit(&lease_state,3u,memory_order_release);
                ESP_LOGE("c3_acl_ctrl_lease","pair tail recycle reference check failed; ownership retained");return;
            }
            atomic_fetch_add(&pair_absent_checks,1u);
#endif
            if(!C3_CIS_RE_ACL_CONTROLLER_STREAM)next_slot=0;
        }
#endif
        if(next_slot<NOOP_SLOTS && c3_acl_controller_rx_source_ready()
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
           && !c3_acl_controller_stream_stopping()
#endif
        ) {
            bool rearmed=c3_coex_backing_stage(handle,true) &&
                c3_acl_controller_rx_rearm() && c3_coex_backing_stage(handle,false);
            if(!rearmed) {
                atomic_store_explicit(&lease_state,3u,memory_order_release);
                ESP_LOGE("c3_acl_ctrl_lease","rearm failed; ownership retained");
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
                c3_acl_controller_stream_finish(false);
#endif
                return;
            }
#if C3_CIS_RE_ACL_CONTROLLER_RECYCLE
            if(recycle) {
                /* Native remove + exact programmer pop were confirmed for this
                 * node; current programmer has also passed rearm's absence scan.
                 * Reset only our receipt/state bookkeeping, never native lists. */
                unsigned slot=C3_CIS_RE_ACL_CONTROLLER_STREAM?next_slot:0u,bit=1u<<slot;
                atomic_fetch_and_explicit(&ready,~bit,memory_order_acq_rel);
                atomic_store_explicit(&states[slot],0u,memory_order_release);
                atomic_store(&submit_logged[slot],false);atomic_store(&receipt_logged[slot],false);
                atomic_fetch_and(&planned_mask,~bit);atomic_fetch_and(&called_mask,~bit);
                atomic_fetch_and(&accepted_mask,~bit);
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
                /* Both fixed slots were independently checked absent above.
                 * No logger reads mutable pair receipts in repeat mode. */
                atomic_fetch_and_explicit(&ready,~2u,memory_order_acq_rel);
                atomic_store_explicit(&states[1],0u,memory_order_release);
                atomic_store(&submit_logged[1],false);atomic_store(&receipt_logged[1],false);
                atomic_fetch_and(&planned_mask,~2u);atomic_fetch_and(&called_mask,~2u);
                atomic_fetch_and(&accepted_mask,~2u);
#endif
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
                recycled=true;
                ESP_LOGI("c3_acl_ctrl_lease","recycle slot=0 absent=1 retired=1 receipt_archived=1");
#endif
            }
#endif
            rx_slot=next_slot;
            atomic_store_explicit(&batch_claimed,false,memory_order_release);
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
            ESP_LOGI("c3_acl_ctrl_lease","rearmed next_slot=%u retained_lease=1 timer_allocations=0",rx_slot);
#endif
            return;
        }
#endif
        bool restored=true;
#if C3_CIS_RE_ACL_CONTROLLER_STAGE
#if C3_CIS_RE_ACL_CONTROLLER_RX
        restored=c3_acl_controller_rx_cleanup();
#endif
        restored=restored && c3_coex_backing_stage(handle,true);
#endif
        bool released=restored && c3_activity_guard_abort_acl_unstarted();
        atomic_store_explicit(&lease_state,released?2u:3u,memory_order_release);
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        c3_acl_controller_stream_finish(released);
#endif
        ESP_LOGI("c3_acl_ctrl_lease","release=%u all_nodes_retired=1 restored=%u stage_enabled=%u rx_enabled=%u",
            released,restored,C3_CIS_RE_ACL_CONTROLLER_STAGE,C3_CIS_RE_ACL_CONTROLLER_RX);
    }
}
#endif

#if C3_CIS_RE_ACL_CONTROLLER_RX
void IRAM_ATTR c3_acl_controller_noop_rx_retired(uintptr_t node,bool clean)
{
    int slot=slot_of(node);
    if(slot<0){atomic_store(&fault,true);return;}
    if(atomic_load(&states[slot])!=3u)clean=false;
    receipts[slot].after=*(volatile uint32_t *)(sch_arb_env+8u);
    receipts[slot].queue_after=queue_word();receipts[slot].remove_rc=clean?0u:UINT32_MAX;
    atomic_store_explicit(&states[slot],clean?4u:5u,memory_order_release);
    if(!clean)atomic_store(&fault,true);
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    if(clean)atomic_fetch_add(&pair_retired,1u);
#endif
    atomic_fetch_or_explicit(&ready,1u<<(unsigned)slot,memory_order_release);
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(stream_owner) {
        BaseType_t wake=pdFALSE;
        vTaskNotifyGiveFromISR(stream_owner,&wake);
        if(wake)portYIELD_FROM_ISR();
    }
#endif
}
#endif
