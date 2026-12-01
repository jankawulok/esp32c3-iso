#include "c3_intr_priority.h"
#include <stddef.h>

#if defined(ESP_PLATFORM)
#include "soc/soc_caps.h"
#if SOC_CPU_HAS_FLEXIBLE_INTC
#include "esp_cpu.h"
#include "esp_log.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupts.h"
#include "soc/soc.h"
#endif
#endif

bool c3_intr_priority_policy_valid(const c3_intr_priority_policy_t *p)
{
    if (!p) {
        return false;
    }
    if (p->ble_prio < 1u || p->ble_prio > C3_INTR_PRIO_FREERTOS_MAX ||
        p->gptimer_prio < 1u || p->gptimer_prio > C3_INTR_PRIO_FREERTOS_MAX ||
        p->i2s_prio < 1u || p->i2s_prio > C3_INTR_PRIO_FREERTOS_MAX ||
        p->aux_prio < 1u || p->aux_prio > C3_INTR_PRIO_FREERTOS_MAX) {
        return false;
    }
    return p->ble_prio >= p->gptimer_prio && p->ble_prio > p->i2s_prio &&
           p->gptimer_prio > p->i2s_prio && p->ble_prio >= p->aux_prio;
}

c3_intr_priority_policy_t c3_intr_priority_default_policy(void)
{
    return (c3_intr_priority_policy_t){
        .ble_prio = 3u,
        .gptimer_prio = 3u,
        .i2s_prio = 1u,
        .aux_prio = 1u,
    };
}

bool c3_intr_priority_query_source(int intr_source, c3_intr_priority_info_t *out)
{
    if (!out || intr_source < 0) {
        return false;
    }
#if defined(ESP_PLATFORM) && SOC_CPU_HAS_FLEXIBLE_INTC
    if (intr_source >= ETS_MAX_INTR_SOURCE) {
        return false;
    }
    uint32_t mapped = REG_READ(DR_REG_INTERRUPT_CORE0_BASE + 4u * (unsigned)intr_source) & 0x1Fu;
    if (mapped == 0u || mapped >= SOC_CPU_INTR_NUM) {
        *out = (c3_intr_priority_info_t){
            .source = intr_source,
            .cpu_intr = 0u,
            .priority = 0u,
            .mapped = false,
        };
        return true;
    }
    *out = (c3_intr_priority_info_t){
        .source = intr_source,
        .cpu_intr = (uint8_t)mapped,
        .priority = (uint8_t)esp_cpu_intr_get_priority((int)mapped),
        .mapped = true,
    };
    return true;
#else
    *out = (c3_intr_priority_info_t){.source = intr_source};
    return false;
#endif
}

bool c3_intr_priority_set_source_safe(int intr_source, uint8_t priority)
{
    if (priority < 1u || priority > C3_INTR_PRIO_FREERTOS_MAX) {
        return false;
    }
#if defined(ESP_PLATFORM) && SOC_CPU_HAS_FLEXIBLE_INTC
    c3_intr_priority_info_t info = {0};
    if (!c3_intr_priority_query_source(intr_source, &info) || !info.mapped) {
        return false;
    }
    esp_cpu_intr_set_priority((int)info.cpu_intr, (int)priority);
    return esp_cpu_intr_get_priority((int)info.cpu_intr) == (int)priority;
#else
    (void)intr_source;
    return false;
#endif
}

void c3_intr_priority_log_snapshot(void)
{
#if defined(ESP_PLATFORM) && SOC_CPU_HAS_FLEXIBLE_INTC
    static const struct {
        int source;
        const char *name;
    } sources[] = {
        {ETS_RWBLE_INTR_SOURCE, "rwble"},
        {ETS_TG0_T0_LEVEL_INTR_SOURCE, "tg0_t0"},
        {ETS_TG1_T0_LEVEL_INTR_SOURCE, "tg1_t0"},
        {ETS_I2S0_INTR_SOURCE, "i2s0"},
        {ETS_RMT_INTR_SOURCE, "rmt"},
        {ETS_USB_SERIAL_JTAG_INTR_SOURCE, "usb_jtag"},
    };
    for (unsigned i = 0u; i < sizeof(sources) / sizeof(sources[0]); ++i) {
        c3_intr_priority_info_t info = {0};
        if (c3_intr_priority_query_source(sources[i].source, &info)) {
            ESP_LOGI("c3_intr_prio", "src=%s(%d) mapped=%u cpu_intr=%u prio=%u",
                     sources[i].name, info.source, info.mapped, info.cpu_intr, info.priority);
        }
    }
#endif
}
