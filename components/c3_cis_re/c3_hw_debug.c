#include "c3_hw_debug.h"

#if defined(ESP_PLATFORM)
#include "esp_cpu.h"
#include "esp_err.h"
#include "soc/soc_caps.h"
#if SOC_ASSIST_DEBUG_SUPPORTED
#include "hal/assist_debug_ll.h"
#include "soc/assist_debug_reg.h"
#endif
#endif

static uint8_t s_wp_mask;
static uint8_t s_area_mask;

bool c3_hw_debug_watchpoint_valid(unsigned slot,
                                  uintptr_t addr,
                                  size_t size,
                                  c3_hw_debug_trigger_t trigger)
{
    if (slot >= C3_HW_DEBUG_MAX_WATCHPOINTS || !addr || !size ||
        (size & (size - 1u)) != 0u || (size_t)size > 0x80000000u ||
        (addr & (size - 1u)) != 0u) {
        return false;
    }
    return trigger == C3_HW_WP_READ || trigger == C3_HW_WP_WRITE ||
           trigger == C3_HW_WP_ACCESS;
}

bool c3_hw_debug_area_valid(unsigned area,
                            uintptr_t min_addr,
                            uintptr_t max_addr,
                            bool watch_read,
                            bool watch_write)
{
    if (area >= C3_HW_DEBUG_MAX_AREAS || (!watch_read && !watch_write)) {
        return false;
    }
    return min_addr >= C3_HW_DEBUG_DRAM_LOW && max_addr < C3_HW_DEBUG_DRAM_HIGH &&
           min_addr <= max_addr;
}

bool c3_hw_debug_watchpoint_arm(unsigned slot,
                                uintptr_t addr,
                                size_t size,
                                c3_hw_debug_trigger_t trigger)
{
    if (!c3_hw_debug_watchpoint_valid(slot, addr, size, trigger)) {
        return false;
    }
#if defined(ESP_PLATFORM)
    esp_cpu_watchpoint_trigger_t esp_trigger =
        trigger == C3_HW_WP_READ ? ESP_CPU_WATCHPOINT_LOAD :
        (trigger == C3_HW_WP_WRITE ? ESP_CPU_WATCHPOINT_STORE : ESP_CPU_WATCHPOINT_ACCESS);
    if (esp_cpu_set_watchpoint((int)slot, (const void *)addr, size, esp_trigger) != ESP_OK) {
        return false;
    }
#endif
    s_wp_mask |= (uint8_t)(1u << slot);
    return true;
}

bool c3_hw_debug_watchpoint_disarm(unsigned slot)
{
    if (slot >= C3_HW_DEBUG_MAX_WATCHPOINTS) {
        return false;
    }
#if defined(ESP_PLATFORM)
    if (esp_cpu_clear_watchpoint((int)slot) != ESP_OK) {
        return false;
    }
#endif
    s_wp_mask &= (uint8_t)~(1u << slot);
    return true;
}

void c3_hw_debug_watchpoint_disarm_all(void)
{
    for (unsigned slot = 0u; slot < C3_HW_DEBUG_MAX_WATCHPOINTS; ++slot) {
        if (s_wp_mask & (1u << slot)) {
            (void)c3_hw_debug_watchpoint_disarm(slot);
        }
    }
}

static uint32_t area_bits(unsigned area, bool watch_read, bool watch_write)
{
    uint32_t bits = 0u;
    if (area == 0u) {
        if (watch_read) {
            bits |= 1u << 0;
        }
        if (watch_write) {
            bits |= 1u << 1;
        }
    } else if (area == 1u) {
        if (watch_read) {
            bits |= 1u << 2;
        }
        if (watch_write) {
            bits |= 1u << 3;
        }
    }
    return bits;
}

bool c3_hw_debug_area_arm(unsigned area,
                          uintptr_t min_addr,
                          uintptr_t max_addr,
                          bool watch_read,
                          bool watch_write,
                          bool trap_irq)
{
    if (!c3_hw_debug_area_valid(area, min_addr, max_addr, watch_read, watch_write)) {
        return false;
    }
#if defined(ESP_PLATFORM) && SOC_ASSIST_DEBUG_SUPPORTED
    uint32_t all_area_bits = area_bits(area, true, true);
    uint32_t req_bits = area_bits(area, watch_read, watch_write);
    assist_debug_ll_enable_bus_clock(0u, true);
    REG_CLR_BIT(ASSIST_DEBUG_CORE_0_INTR_RLS_REG, all_area_bits);
    REG_CLR_BIT(ASSIST_DEBUG_CORE_0_INTR_ENA_REG, all_area_bits);
    if (area == 0u) {
        REG_WRITE(ASSIST_DEBUG_CORE_0_AREA_DRAM0_0_MIN_REG, (uint32_t)min_addr);
        REG_WRITE(ASSIST_DEBUG_CORE_0_AREA_DRAM0_0_MAX_REG, (uint32_t)max_addr);
    } else {
        REG_WRITE(ASSIST_DEBUG_CORE_0_AREA_DRAM0_1_MIN_REG, (uint32_t)min_addr);
        REG_WRITE(ASSIST_DEBUG_CORE_0_AREA_DRAM0_1_MAX_REG, (uint32_t)max_addr);
    }
    REG_WRITE(ASSIST_DEBUG_CORE_0_INTR_CLR_REG, all_area_bits);
    REG_SET_BIT(ASSIST_DEBUG_CORE_0_INTR_ENA_REG, req_bits);
    if (trap_irq) {
        REG_SET_BIT(ASSIST_DEBUG_CORE_0_INTR_RLS_REG, req_bits);
    }
#else
    (void)trap_irq;
    (void)area_bits(area, watch_read, watch_write);
#endif
    s_area_mask |= (uint8_t)(1u << area);
    return true;
}

bool c3_hw_debug_area_poll(unsigned area, c3_hw_debug_hit_t *out, bool clear)
{
    if (area >= C3_HW_DEBUG_MAX_AREAS || !out) {
        return false;
    }
    c3_hw_debug_hit_t res = {0};
#if defined(ESP_PLATFORM) && SOC_ASSIST_DEBUG_SUPPORTED
    uint32_t all_bits = area_bits(area, true, true);
    uint32_t raw = REG_READ(ASSIST_DEBUG_CORE_0_INTR_RAW_REG);
    res.raw_status = raw & all_bits;
    res.fired = res.raw_status != 0u;
    if (res.fired) {
        res.pc = REG_READ(ASSIST_DEBUG_CORE_0_AREA_PC_REG);
        res.sp = REG_READ(ASSIST_DEBUG_CORE_0_AREA_SP_REG);
    }
    if (clear && (s_area_mask & (1u << area))) {
        REG_WRITE(ASSIST_DEBUG_CORE_0_INTR_CLR_REG, all_bits);
    }
#else
    (void)clear;
#endif
    *out = res;
    return true;
}

bool c3_hw_debug_area_disarm(unsigned area)
{
    if (area >= C3_HW_DEBUG_MAX_AREAS) {
        return false;
    }
#if defined(ESP_PLATFORM) && SOC_ASSIST_DEBUG_SUPPORTED
    uint32_t all_bits = area_bits(area, true, true);
    REG_CLR_BIT(ASSIST_DEBUG_CORE_0_INTR_RLS_REG, all_bits);
    REG_CLR_BIT(ASSIST_DEBUG_CORE_0_INTR_ENA_REG, all_bits);
    REG_WRITE(ASSIST_DEBUG_CORE_0_INTR_CLR_REG, all_bits);
#endif
    s_area_mask &= (uint8_t)~(1u << area);
    return true;
}
