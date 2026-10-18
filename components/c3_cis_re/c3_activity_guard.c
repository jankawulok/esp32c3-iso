#include "c3_activity_guard.h"
#include "c3_sync_probe.h"
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
#include "c3_coex_identity.h"
#endif
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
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
       !c3_coex_freeze_candidate(&before,handle))return false;
    unsigned expected=0u;
    if(!atomic_compare_exchange_strong_explicit(&active_count,&expected,before.count,
        memory_order_seq_cst,memory_order_seq_cst))return false;
    if(atomic_load_explicit(&in_flight,memory_order_seq_cst) || lld_test_env || lld_scan_env ||
       !c3_coex_identity_capture(handle,&after) ||
       !c3_coex_freeze_candidate(&after,handle) || before.count!=after.count ||
       before.manager!=after.manager || before.link_env!=after.link_env ||
       before.record!=after.record) {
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
    /* A different fixed task may acquire after count becomes0. Clear owner
     * first so that task's new ownership cannot be overwritten by this release. */
    owner=NULL;
    atomic_store_explicit(&active_count,0u,memory_order_seq_cst);
    return true;
}
unsigned IRAM_ATTR __wrap_r_llm_activity_free_get(uint8_t *id)
{
    atomic_fetch_add_explicit(&in_flight,1u,memory_order_seq_cst);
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
    ESP_LOGI("c3_activity_guard","active_count=%u allocations_blocked=%u",
        atomic_load_explicit(&active_count,memory_order_acquire),
        atomic_load_explicit(&blocked,memory_order_relaxed));
}
