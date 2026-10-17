#include "c3_rx_admission.h"
#include "c3_sync_probe.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_private/cache_utils.h"
#include <stdint.h>
#include <stdatomic.h>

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
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       !spi_flash_cache_enabled() || atomic_load_explicit(&armed,memory_order_acquire) ||
       !callsite_valid() || !c3_sync_probe_retained_scan_idle())return false;
    TaskHandle_t task=xTaskGetHandle("btController");
    if(!task || task==xTaskGetCurrentTaskHandle())return false;
    controller=task;begin=xTaskGetTickCount();
    atomic_store_explicit(&armed,1u,memory_order_release);
    return true;
}
void c3_rx_admission_disarm(void)
{ atomic_store_explicit(&armed,0u,memory_order_release); }
static unsigned filter(unsigned stock,uintptr_t caller)
{
    if(caller!=(uintptr_t)f_hci_le_enh_rx_test_cmd_handler+0x1cu ||
       !atomic_load_explicit(&armed,memory_order_acquire))return stock;
    /* Consume even if this matching invocation cannot be admitted. */
    if(!atomic_exchange_explicit(&armed,0u,memory_order_acq_rel))return stock;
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
