#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define C3_HW_DEBUG_MAX_WATCHPOINTS 8u
#define C3_HW_DEBUG_MAX_AREAS 2u
#define C3_HW_DEBUG_DRAM_LOW 0x3fc80000u
#define C3_HW_DEBUG_DRAM_HIGH 0x3fce0000u

typedef enum {
    C3_HW_WP_READ = 1,
    C3_HW_WP_WRITE = 2,
    C3_HW_WP_ACCESS = 3
} c3_hw_debug_trigger_t;

typedef struct {
    bool fired;
    uint32_t raw_status;
    uint32_t pc;
    uint32_t sp;
} c3_hw_debug_hit_t;

bool c3_hw_debug_watchpoint_valid(unsigned slot,
                                  uintptr_t addr,
                                  size_t size,
                                  c3_hw_debug_trigger_t trigger);

bool c3_hw_debug_area_valid(unsigned area,
                            uintptr_t min_addr,
                            uintptr_t max_addr,
                            bool watch_read,
                            bool watch_write);

bool c3_hw_debug_watchpoint_arm(unsigned slot,
                                uintptr_t addr,
                                size_t size,
                                c3_hw_debug_trigger_t trigger);

bool c3_hw_debug_watchpoint_disarm(unsigned slot);
void c3_hw_debug_watchpoint_disarm_all(void);

bool c3_hw_debug_area_arm(unsigned area,
                          uintptr_t min_addr,
                          uintptr_t max_addr,
                          bool watch_read,
                          bool watch_write,
                          bool trap_irq);

bool c3_hw_debug_area_poll(unsigned area, c3_hw_debug_hit_t *out, bool clear);
bool c3_hw_debug_area_disarm(unsigned area);
