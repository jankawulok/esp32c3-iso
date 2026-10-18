#include "c3_rx_admission.h"
#include "c3_sync_probe.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_private/cache_utils.h"
#include <stdint.h>
#include <stdatomic.h>
#if C3_CIS_RE_ACL_RADIO_SCOPE
#include "c3_activity_guard.h"
#endif
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
#include "c3_coex_identity.h"
#include "c3_activity_guard.h"
#include "c3_radio_jobs.h"
static c3_coex_identity_t shadow_identity;
static uint16_t shadow_handle;
static atomic_uint shadow_result;
#if C3_CIS_RE_ACL_RADIO_SCOPE
static bool shadow_radio;
#endif
#endif

/* Pinned C3 ROM4002b944 returns an integer boolean and consumes no arguments.
 * Archive IP-table relocation+1292 names this function. Native dispatch remains
 * installed for all unrelated callers, and is always invoked first. */
extern unsigned __real_r_llm_no_activity(void);
extern const uint8_t f_hci_le_enh_rx_test_cmd_handler[];
static DRAM_ATTR atomic_uint armed;
static DRAM_ATTR TaskHandle_t controller;
static DRAM_ATTR TickType_t begin;

static bool callsite_valid(void)
{
    /* Final linked handler: load IP+1292, save ra, move inputs, jalr a5,
     * then li a1,12. Refuse different instruction layouts, not just names. */
    static const uint8_t expected[]={0x83,0xa7,0xc7,0x50,0x06,0xce,
        0xae,0x84,0x2a,0x84,0x82,0x97,0xb1,0x45};
    for(unsigned i=0;i<sizeof expected;i++)
        if(f_hci_le_enh_rx_test_cmd_handler[0x10u+i]!=expected[i])return false;
    return true;
}
bool c3_rx_admission_arm(void)
{
#if C3_CIS_RE_ACL_RADIO_SCOPE
    bool radio=c3_activity_guard_acl_radio_owned();
#else
    bool radio=false;
#endif
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       !spi_flash_cache_enabled() || atomic_load_explicit(&armed,memory_order_acquire) ||
       !callsite_valid() || (!radio && !c3_sync_probe_retained_scan_idle()))return false;
    TaskHandle_t task=xTaskGetHandle("btController");
    if(!task || task==xTaskGetCurrentTaskHandle())return false;
#if C3_CIS_RE_ACL_RADIO_SCOPE
    if(radio && !c3_activity_guard_claim_acl_radio())return false;
#endif
    controller=task;begin=xTaskGetTickCount();
    atomic_store_explicit(&armed,radio?3u:1u,memory_order_release);
    return true;
}
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
static bool shadow_candidate(const c3_coex_identity_t *s,uint16_t handle)
{
    c3_coex_backing_plan_t plan;
    if(!c3_coex_freeze_candidate(s,handle) ||
       c3_coex_backing_plan(s,handle,7u,&plan)!=C3_COEX_PLAN_OK)return false;
    for(unsigned i=0;i<7u;i++)
        if(plan.activity[i]!=c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,i))return false;
    return true;
}
bool c3_rx_admission_arm_acl_shadow(uint16_t handle)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       !spi_flash_cache_enabled() || atomic_load_explicit(&armed,memory_order_acquire) ||
       !callsite_valid())return false;
    bool scope_owned=c3_activity_guard_acl_probe_owned();
#if C3_CIS_RE_ACL_RADIO_SCOPE
    shadow_radio=c3_activity_guard_acl_radio_owned() && c3_activity_guard_acl_radio_ready();
    scope_owned=scope_owned || shadow_radio;
#endif
    if(!scope_owned)return false;
    c3_coex_identity_t snapshot;
    if(!c3_coex_identity_capture(handle,&snapshot) || !shadow_candidate(&snapshot,handle))return false;
    TaskHandle_t task=xTaskGetHandle("btController");
    if(!task || task==xTaskGetCurrentTaskHandle())return false;
    shadow_identity=snapshot;shadow_handle=handle;controller=task;begin=xTaskGetTickCount();
    atomic_store_explicit(&shadow_result,0u,memory_order_release);
    atomic_store_explicit(&armed,2u,memory_order_release);
    return true;
}
unsigned c3_rx_admission_acl_shadow_result(void)
{ return atomic_load_explicit(&shadow_result,memory_order_acquire); }
#endif
void c3_rx_admission_disarm(void)
{ atomic_store_explicit(&armed,0u,memory_order_release); }
static unsigned filter(unsigned stock,uintptr_t caller)
{
    if(caller!=(uintptr_t)f_hci_le_enh_rx_test_cmd_handler+0x1cu ||
       !atomic_load_explicit(&armed,memory_order_acquire))return stock;
    /* Consume even if this matching invocation cannot be admitted. */
    unsigned mode=atomic_exchange_explicit(&armed,0u,memory_order_acq_rel);
    if(!mode)return stock;
#if C3_CIS_RE_ACL_RADIO_SCOPE
    if(mode==3u) {
        /* Actual admission policy; callers still need the independent
         * handoff/start/program guards. Wrong/stale scope always stays busy. */
        if(stock || !spi_flash_cache_enabled() || xPortInIsrContext() ||
           xTaskGetCurrentTaskHandle()!=controller ||
           (TickType_t)(xTaskGetTickCount()-begin)>pdMS_TO_TICKS(100u) ||
           !c3_activity_guard_acl_radio_ready())return 0u;
        return 1u;
    }
#endif
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
    if(mode==2u) {
        unsigned result=1u|(stock?4u:0u);
        c3_coex_identity_t fresh;
        if(spi_flash_cache_enabled() && !xPortInIsrContext() &&
           xTaskGetCurrentTaskHandle()==controller &&
           (TickType_t)(xTaskGetTickCount()-begin)<=pdMS_TO_TICKS(100u) &&
#if C3_CIS_RE_ACL_RADIO_SCOPE
           (!shadow_radio || c3_activity_guard_acl_radio_ready()) &&
#endif
           c3_coex_identity_capture(shadow_handle,&fresh) && shadow_candidate(&fresh,shadow_handle) &&
           c3_coex_same_acl(&shadow_identity,&fresh,shadow_handle))result|=2u;
        atomic_store_explicit(&shadow_result,result,memory_order_release);
        return 0u; /* Reject even if stock unexpectedly says idle. No constructor. */
    }
#endif
    if(stock || !spi_flash_cache_enabled() || xPortInIsrContext() ||
       xTaskGetCurrentTaskHandle()!=controller ||
       (TickType_t)(xTaskGetTickCount()-begin)>pdMS_TO_TICKS(100u) ||
       !c3_sync_probe_retained_scan_idle())return stock;
    return 1u;
}
unsigned IRAM_ATTR __wrap_r_llm_no_activity(void)
{
    uintptr_t caller=(uintptr_t)__builtin_return_address(0);
    unsigned stock=__real_r_llm_no_activity();
    /* Optional helpers/flash code require cache. Native ROM result is retained
     * around cache-off/ISR calls without touching the one-use token. */
    if(!spi_flash_cache_enabled() || xPortInIsrContext())return stock;
    return filter(stock,caller);
}
