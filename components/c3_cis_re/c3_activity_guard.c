#include "c3_activity_guard.h"
#include "c3_sync_probe.h"
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE || C3_CIS_RE_ACL_RADIO_SCOPE
#include "c3_coex_identity.h"
#endif
#if C3_CIS_RE_ACL_RADIO_SCOPE || C3_CIS_RE_STANDALONE_STREAM
#include "c3_rx_owner.h"
#endif
#if C3_CIS_RE_ACL_RADIO_SCOPE
#include "c3_radio_jobs.h"
#if !C3_CIS_RE_LEAN_BUILD
#include "c3_radio_callback_probe.h"
#endif
#endif
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include <stdatomic.h>

/* ROM4002c5a8 and archive callers: a0 points to one writable output byte;
 * returned a0 is status0/7. Exhaustion leaves output == configured count.
 * No other return/register/structure ABI is assumed. */
extern unsigned __real_r_llm_activity_free_get(uint8_t *id);
unsigned __wrap_r_llm_activity_free_get(uint8_t *id);
#ifdef ESP_PLATFORM
extern uintptr_t *r_ip_funcs_p;
#endif
static DRAM_ATTR atomic_uint active_count,blocked,in_flight;
static DRAM_ATTR _Atomic(TaskHandle_t) owner;
static DRAM_ATTR atomic_bool acl_probe;
#if C3_CIS_RE_STANDALONE_STREAM
static DRAM_ATTR atomic_bool standalone_active;
static DRAM_ATTR uintptr_t standalone_table;
static DRAM_ATTR uint8_t standalone_count;
static DRAM_ATTR uint8_t standalone_id_count;
static DRAM_ATTR uint16_t standalone_mask;
static DRAM_ATTR uint8_t standalone_ids[7];
#endif
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE || C3_CIS_RE_ACL_RADIO_SCOPE || C3_CIS_RE_STANDALONE_STREAM
extern uint8_t *lld_test_env,*lld_scan_env;
#endif
#if C3_CIS_RE_ACL_RADIO_SCOPE
static DRAM_ATTR atomic_bool acl_radio,radio_claimed,constructor_only;
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
#include "c3_acl_bis_single.h"
static DRAM_ATTR atomic_bool single_claimed;
bool c3_activity_guard_claim_acl_single(void)
{
    if(!c3_activity_guard_acl_constructor_owned() || !c3_activity_guard_acl_radio_ready())return false;
    bool expected=false;
    return atomic_compare_exchange_strong(&single_claimed,&expected,true);
}
bool c3_activity_guard_retire_acl_single(void)
{
    if(!c3_activity_guard_acl_constructor_owned() || !single_claimed ||
       !c3_acl_bis_single_retired())return false;
    atomic_store(&single_claimed,false);return true;
}
#endif
static c3_coex_identity_t radio_binding;
static uint16_t radio_handle;
static uint32_t radio_generation;
static uint8_t radio_activities[7];
static bool radio_candidate(const c3_coex_identity_t *s,uint16_t handle,bool preparing,const uint8_t *ordered)
{
    c3_coex_backing_plan_t plan;
    uint8_t activities[7];
    if(preparing) {
        if(!s || s->states[0]!=0u || !c3_coex_probe_candidate(s,handle))return false;
    } else if(!c3_coex_freeze_candidate(s,handle))return false;
    for(unsigned i=0;i<7u;i++)
        activities[i]=ordered?ordered[i]:c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,i);
    return c3_coex_backing_ordered(s,handle,activities,7u,&plan)==C3_COEX_PLAN_OK;
}
static bool same_binding(const c3_coex_identity_t *a,const c3_coex_identity_t *b,
    uint16_t handle,bool preparing)
{ return preparing?c3_coex_probe_same_acl(a,b,handle):c3_coex_same_acl(a,b,handle); }
static bool acquire_acl(uint16_t handle,bool preparing,const uint8_t *ordered)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || lld_test_env || lld_scan_env ||
       !c3_sync_probe_activity_released() || !c3_rx_owner_idle() ||
       atomic_load_explicit(&active_count,memory_order_acquire))return false;
#ifdef ESP_PLATFORM
    uintptr_t ip=(uintptr_t)r_ip_funcs_p;
    if(ip<0x3fc80000u || ip>0x3fce0000u-1200u || (ip&3u) ||
       r_ip_funcs_p[1196u/4u]!=(uintptr_t)__wrap_r_llm_activity_free_get)return false;
#endif
    c3_coex_identity_t before,after;
    uint32_t generation=c3_rx_owner_generation();
    if(!c3_coex_identity_capture(handle,&before) || !radio_candidate(&before,handle,preparing,ordered))return false;
    unsigned expected=0;
    if(!atomic_compare_exchange_strong_explicit(&active_count,&expected,before.count,
        memory_order_seq_cst,memory_order_seq_cst))return false;
    if(atomic_load_explicit(&in_flight,memory_order_seq_cst) ||
       !c3_coex_acl_barrier(handle) || lld_test_env || lld_scan_env ||
       !c3_sync_probe_activity_released() || !c3_rx_owner_idle() ||
       c3_rx_owner_generation()!=generation || !c3_coex_identity_capture(handle,&after) ||
       !same_binding(&before,&after,handle,preparing) ||
       !radio_candidate(&after,handle,preparing,ordered)) {
        atomic_store_explicit(&active_count,0u,memory_order_seq_cst);return false;
    }
    radio_binding=after;radio_handle=handle;radio_generation=generation;
    for(unsigned i=0;i<7u;++i)radio_activities[i]=ordered?ordered[i]:
        c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,i);
    owner=xTaskGetCurrentTaskHandle();radio_claimed=false;constructor_only=preparing;
    atomic_store_explicit(&acl_radio,true,memory_order_release);return true;
}
bool c3_activity_guard_acquire_acl_radio(uint16_t handle)
{ return acquire_acl(handle,false,NULL); }
bool c3_activity_guard_acquire_acl_constructor(uint16_t handle)
{ return acquire_acl(handle,true,NULL); }
bool c3_activity_guard_acquire_acl_constructor_map(uint16_t handle,const uint8_t activities[7])
{ return activities && acquire_acl(handle,true,activities); }
bool c3_activity_guard_acl_constructor_authorized(uint16_t handle)
{
    return constructor_only && radio_handle==handle && owner &&
        c3_activity_guard_acl_radio_ready();
}
bool c3_activity_guard_acl_constructor_owned(void)
{ return constructor_only && c3_activity_guard_acl_radio_owned(); }
bool c3_activity_guard_acl_radio_owned(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() && acl_radio &&
        owner==xTaskGetCurrentTaskHandle() && atomic_load_explicit(&active_count,memory_order_acquire);
}
bool IRAM_ATTR c3_activity_guard_acl_radio_active(void)
{
    return atomic_load_explicit(&acl_radio,memory_order_acquire) &&
        atomic_load_explicit(&active_count,memory_order_acquire)!=0u;
}
bool c3_activity_guard_acl_radio_ready(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !acl_radio ||
       !atomic_load_explicit(&active_count,memory_order_acquire) || lld_test_env || lld_scan_env ||
       !c3_sync_probe_activity_released() || !c3_rx_owner_idle() ||
       c3_rx_owner_generation()!=radio_generation)return false;
    c3_coex_identity_t fresh;
    return c3_coex_identity_capture(radio_handle,&fresh) &&
        same_binding(&radio_binding,&fresh,radio_handle,constructor_only) &&
        radio_candidate(&fresh,radio_handle,constructor_only,radio_activities);
}
bool c3_activity_guard_claim_acl_radio(void)
{
    if(constructor_only || !c3_activity_guard_acl_radio_owned() || !c3_activity_guard_acl_radio_ready())return false;
    bool expected=false;
    return atomic_compare_exchange_strong_explicit(&radio_claimed,&expected,true,
        memory_order_acq_rel,memory_order_acquire);
}
bool c3_activity_guard_abort_acl_unstarted(void)
{
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    if(atomic_load(&single_claimed))return false;
#endif
    if(!c3_activity_guard_acl_radio_owned() || radio_claimed || lld_test_env ||
       !c3_rx_owner_idle() || c3_rx_owner_generation()!=radio_generation ||
       (constructor_only && !c3_activity_guard_acl_radio_ready()))return false;
    owner=NULL;acl_radio=false;constructor_only=false;
    atomic_store_explicit(&active_count,0u,memory_order_seq_cst);return true;
}
#endif
#if C3_CIS_RE_STANDALONE_STREAM
bool c3_activity_guard_acquire_standalone_slots(const uint8_t *activities, unsigned id_count)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !activities || id_count<1u || id_count>7u ||
       lld_test_env || lld_scan_env || !c3_sync_probe_activity_released() ||
       !c3_rx_owner_idle() || atomic_load_explicit(&active_count,memory_order_acquire) ||
       atomic_load_explicit(&standalone_active,memory_order_acquire))return false;
#ifdef ESP_PLATFORM
    uintptr_t ip=(uintptr_t)r_ip_funcs_p;
    if(ip<0x3fc80000u || ip>0x3fce0000u-1200u || (ip&3u) ||
       r_ip_funcs_p[1196u/4u]!=(uintptr_t)__wrap_r_llm_activity_free_get)return false;
#endif
    uint8_t states[20];uint32_t table_raw=0u;
    unsigned count=c3_sync_probe_manager_snapshot(states,&table_raw);
    uintptr_t table=(uintptr_t)table_raw;
#ifdef ESP_PLATFORM
    if(count<9u || count>10u || table<0x3fc80000u || table>0x3fce0000u-count*68u)return false;
#else
    if(count<9u || count>10u || !table)return false;
#endif
    uint16_t seen=0u;
    for(unsigned i=0u;i<id_count;++i) {
        uint8_t id=activities[i];
        if(id<2u || id>=count || (seen&(1u<<id)))return false;
        seen|=(uint16_t)(1u<<id);
    }
    for(unsigned i=0u;i<id_count;++i)if(states[activities[i]]!=0u)return false;
    standalone_table=table;
    standalone_count=(uint8_t)count;
    standalone_id_count=(uint8_t)id_count;
    standalone_mask=seen;
    for(unsigned i=0u;i<id_count;++i)standalone_ids[i]=activities[i];
    owner=xTaskGetCurrentTaskHandle();
    atomic_store_explicit(&standalone_active,true,memory_order_seq_cst);
    bool settled=false;
    for(unsigned w=0u;w<200u;++w) {
        if(atomic_load_explicit(&in_flight,memory_order_seq_cst)==0u){settled=true;break;}
#ifdef ESP_PLATFORM
        if((w&7u)==7u)vTaskDelay(1);
        else taskYIELD();
#else
        vTaskDelay(1);
#endif
    }
    uint8_t after_states[20];uint32_t after_table=0u;
    unsigned after_count=settled?c3_sync_probe_manager_snapshot(after_states,&after_table):0u;
    bool clean=settled && after_count==count && (uintptr_t)after_table==table &&
        !lld_test_env && !lld_scan_env && c3_sync_probe_activity_released() && c3_rx_owner_idle();
    for(unsigned i=0u;i<id_count && clean;++i)if(after_states[activities[i]]!=0u)clean=false;
    if(!clean) {
        atomic_store_explicit(&standalone_active,false,memory_order_seq_cst);
        standalone_table=0u;standalone_count=0u;standalone_id_count=0u;standalone_mask=0u;owner=NULL;return false;
    }
    return true;
}
bool c3_activity_guard_acquire_standalone(const uint8_t activities[7])
{
    return c3_activity_guard_acquire_standalone_slots(activities, 7u);
}
bool c3_activity_guard_release_standalone(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       !atomic_load_explicit(&standalone_active,memory_order_acquire) ||
       owner!=xTaskGetCurrentTaskHandle())return false;
    owner=NULL;
    atomic_store_explicit(&standalone_active,false,memory_order_seq_cst);
    standalone_table=0u;standalone_count=0u;standalone_id_count=0u;standalone_mask=0u;
    return true;
}
bool IRAM_ATTR c3_activity_guard_standalone_active(void)
{
    return atomic_load_explicit(&standalone_active,memory_order_acquire);
}
bool c3_activity_guard_standalone_owned(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() &&
        atomic_load_explicit(&standalone_active,memory_order_acquire) &&
        owner==xTaskGetCurrentTaskHandle();
}
bool IRAM_ATTR c3_activity_guard_standalone_slots_free(void)
{
    if(!atomic_load_explicit(&standalone_active,memory_order_acquire) ||
       !standalone_table || standalone_count<9u || !standalone_id_count)return false;
    for(unsigned i=0u;i<standalone_id_count;++i) {
        if(*(volatile const uint8_t *)(standalone_table+68u*standalone_ids[i]+64u)!=0u)return false;
    }
    return true;
}
#endif
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
extern uint8_t *lld_test_env, *lld_scan_env;
bool c3_activity_guard_acquire_acl_probe(uint16_t handle)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || lld_test_env || lld_scan_env ||
       atomic_load_explicit(&active_count,memory_order_acquire))return false;
#ifdef ESP_PLATFORM
    uintptr_t ip=(uintptr_t)r_ip_funcs_p;
    if(ip<0x3fc80000u || ip>0x3fce0000u-1200u || (ip&3u) ||
       r_ip_funcs_p[1196u/4u]!=(uintptr_t)__wrap_r_llm_activity_free_get)return false;
#endif
    c3_coex_identity_t before,after;
    if(!c3_coex_identity_capture(handle,&before) ||
       !c3_coex_probe_candidate(&before,handle))return false;
    unsigned expected=0u;
    if(!atomic_compare_exchange_strong_explicit(&active_count,&expected,before.count,
        memory_order_seq_cst,memory_order_seq_cst))return false;
    if(atomic_load_explicit(&in_flight,memory_order_seq_cst) ||
       !c3_coex_acl_barrier(handle) || lld_test_env || lld_scan_env ||
       !c3_coex_identity_capture(handle,&after) ||
       !c3_coex_probe_same_acl(&before,&after,handle)) {
        atomic_store_explicit(&active_count,0u,memory_order_seq_cst);return false;
    }
    owner=xTaskGetCurrentTaskHandle(); acl_probe=true;
    return true;
}
bool c3_activity_guard_release_acl_probe(void)
{
    if(!acl_probe || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       owner!=xTaskGetCurrentTaskHandle() ||
       !atomic_load_explicit(&active_count,memory_order_acquire))return false;
    /* Publish availability LAST, after owner/mode metadata is retired. */
    owner=NULL;acl_probe=false;
    atomic_store_explicit(&active_count,0u,memory_order_seq_cst);
    return true;
}
bool c3_activity_guard_acl_probe_owned(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() && acl_probe &&
        owner==xTaskGetCurrentTaskHandle() &&
        atomic_load_explicit(&active_count,memory_order_acquire)!=0u;
}
#endif

bool c3_activity_guard_acquire(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       atomic_load_explicit(&active_count,memory_order_acquire) ||
       !c3_sync_probe_retained_scan_idle())return false;
#ifdef ESP_PLATFORM
    uintptr_t ip=(uintptr_t)r_ip_funcs_p;
    if(ip<0x3fc80000u || ip>0x3fce0000u-1200u || (ip&3u) ||
       r_ip_funcs_p[1196u/4u]!=(uintptr_t)__wrap_r_llm_activity_free_get)return false;
#endif
    uint8_t states[20];uint32_t address;
    unsigned count=c3_sync_probe_manager_snapshot(states,&address);
    if(count<8u || count>10u)return false;
    /* Same serialized owner as the receive bootstrap, before any callback can
     * copy/publish BIS backing. Count is immutable until clean retirement. */
    unsigned expected=0u;
    if(!atomic_compare_exchange_strong_explicit(&active_count,&expected,count,
        memory_order_seq_cst,memory_order_seq_cst))return false;
    /* Freeze new allocation BEFORE checking for an already entered allocator.
     * Sequential consistency pairs with wrapper entry/recheck: either this
     * sees it in flight or that invocation sees the freeze and never calls stock. */
    if(atomic_load_explicit(&in_flight,memory_order_seq_cst) ||
       !c3_sync_probe_retained_scan_idle()) {
        atomic_store_explicit(&active_count,0u,memory_order_seq_cst);return false;
    }
    owner=xTaskGetCurrentTaskHandle();
    return true;
}
bool c3_activity_guard_release(bool retired)
{
    if(!retired || acl_probe || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       owner!=xTaskGetCurrentTaskHandle() ||
       !atomic_load_explicit(&active_count,memory_order_acquire))return false;
#if C3_CIS_RE_ACL_RADIO_SCOPE
    if(acl_radio) {
#if C3_CIS_RE_LEAN_BUILD
        return false;
#else
        /* A preceding stream's stop receipt cannot release this lease. */
        if(!radio_claimed || c3_rx_owner_generation()!=radio_generation+1u ||
           lld_test_env || !c3_rx_owner_idle() || !c3_radio_callback_probe_stop_retired())return false;
        acl_radio=false;radio_claimed=false;constructor_only=false;
#endif
    }
#endif
    /* A different fixed task may acquire after count becomes0. Clear owner
     * first so that task's new ownership cannot be overwritten by this release. */
    owner=NULL;
    atomic_store_explicit(&active_count,0u,memory_order_seq_cst);
    return true;
}
unsigned IRAM_ATTR __wrap_r_llm_activity_free_get(uint8_t *id)
{
    atomic_fetch_add_explicit(&in_flight,1u,memory_order_seq_cst);
#if C3_CIS_RE_STANDALONE_STREAM
    if(atomic_load_explicit(&standalone_active,memory_order_seq_cst)) {
        uintptr_t tbl=standalone_table;
        unsigned cnt=standalone_count;
        uint16_t mask=standalone_mask;
        bool allow=false;
        for(unsigned i=0u;i<cnt;++i) {
            if(*(volatile const uint8_t *)(tbl+68u*i+64u)==0u) {
                allow=!(mask&(1u<<i));
                break;
            }
        }
        if(allow) {
            unsigned res=__real_r_llm_activity_free_get(id);
            if(res==0u && id && (*id>=cnt || (mask&(1u<<*id)))) {
                *id=(uint8_t)cnt;
                res=7u;
            }
            atomic_fetch_sub_explicit(&in_flight,1u,memory_order_seq_cst);
            return res;
        }
        *id=(uint8_t)cnt;
        atomic_fetch_add_explicit(&blocked,1u,memory_order_relaxed);
        atomic_fetch_sub_explicit(&in_flight,1u,memory_order_seq_cst);
        return 7u;
    }
#endif
    unsigned count=atomic_load_explicit(&active_count,memory_order_seq_cst);
    if(!count) {
        unsigned result=__real_r_llm_activity_free_get(id);
        atomic_fetch_sub_explicit(&in_flight,1u,memory_order_seq_cst);
        return result;
    }
    /* Preserve native exhaustion output/status; do NOT invoke stock initialization
     * on a BIS record and then try another slot. Caller supplies native-valid id. */
    *id=(uint8_t)count;
    atomic_fetch_add_explicit(&blocked,1u,memory_order_relaxed);
    atomic_fetch_sub_explicit(&in_flight,1u,memory_order_seq_cst);
    return 7u;
}
void c3_activity_guard_log(void)
{
#if C3_CIS_RE_ACL_RADIO_SCOPE
    ESP_LOGI("c3_activity_guard","ACL radio scope=%u claimed=%u generation=%" PRIu32 "/%" PRIu32,
        (unsigned)atomic_load_explicit(&acl_radio,memory_order_acquire),
        (unsigned)atomic_load_explicit(&radio_claimed,memory_order_acquire),
        radio_generation,c3_rx_owner_generation());
#endif
    ESP_LOGI("c3_activity_guard","active_count=%u allocations_blocked=%u",
        atomic_load_explicit(&active_count,memory_order_acquire),
        atomic_load_explicit(&blocked,memory_order_relaxed));
}
