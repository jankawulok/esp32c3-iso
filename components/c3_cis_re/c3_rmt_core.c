#include "c3_rmt_core.h"
#include <stddef.h>

#if defined(ESP_PLATFORM)
#include "soc/soc_caps.h"
#if SOC_RMT_SUPPORTED
#include "esp_attr.h"
#include "esp_private/periph_ctrl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "hal/rmt_ll.h"
#include "soc/rmt_struct.h"
#endif
#endif

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

#if defined(ESP_PLATFORM) && SOC_RMT_SUPPORTED

extern volatile uint32_t RMTMEM[];
static DRAM_ATTR portMUX_TYPE s_rmt_core_mux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR unsigned s_rmt_core_refs;

bool c3_rmt_core_acquire(void)
{
    portENTER_CRITICAL(&s_rmt_core_mux);
    if (s_rmt_core_refs == 0u) {
        PERIPH_RCC_ATOMIC() {
            rmt_ll_enable_bus_clock(0, true);
            rmt_ll_reset_register(0);
        }
        rmt_ll_mem_force_power_on(&RMT);
        rmt_ll_enable_mem_access_nonfifo(&RMT, true);
        PERIPH_RCC_ATOMIC() {
            rmt_ll_set_group_clock_src(&RMT, 0, RMT_CLK_SRC_APB, 1, 0, 0);
            rmt_ll_enable_group_clock(&RMT, true);
        }
    }
    ++s_rmt_core_refs;
    portEXIT_CRITICAL(&s_rmt_core_mux);
    return true;
}

void c3_rmt_core_release(void)
{
    portENTER_CRITICAL(&s_rmt_core_mux);
    if (s_rmt_core_refs > 0u) {
        --s_rmt_core_refs;
        if (s_rmt_core_refs == 0u) {
            PERIPH_RCC_ATOMIC() {
                rmt_ll_enable_group_clock(&RMT, false);
            }
            rmt_ll_mem_power_by_pmu(&RMT);
            PERIPH_RCC_ATOMIC() {
                rmt_ll_enable_bus_clock(0, false);
            }
        }
    }
    portEXIT_CRITICAL(&s_rmt_core_mux);
}

volatile uint32_t * IRAM_ATTR c3_rmt_core_mem(unsigned phys_ch)
{
    if (phys_ch >= 4u) {
        return NULL;
    }
    return &RMTMEM[phys_ch * C3_RMT_MEM_WORDS_PER_CH];
}
#else
bool c3_rmt_core_acquire(void) { return false; }
void c3_rmt_core_release(void) {}
volatile uint32_t * IRAM_ATTR c3_rmt_core_mem(unsigned phys_ch)
{
    (void)phys_ch;
    return NULL;
}
#endif
