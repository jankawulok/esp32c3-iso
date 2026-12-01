#pragma once
#include <stdbool.h>
#include <stdint.h>

#define C3_RMT_APB_CLK_HZ 80000000u
#define C3_RMT_MEM_WORDS_PER_CH 48u

bool c3_rmt_core_acquire(void);
void c3_rmt_core_release(void);
volatile uint32_t *c3_rmt_core_mem(unsigned phys_ch);
