#pragma once
#include <stdbool.h>
#include <stdint.h>

#define C3_RMT_WDOG_MAX_SYMBOLS 16u
#define C3_RMT_WDOG_CLK_DIV 250u /* 80 MHz / 250 = 320 kHz (3.125 us/tick, 320 ticks/ms) */
#define C3_RMT_WDOG_MIN_TIMEOUT_US 1000u
#define C3_RMT_WDOG_MAX_TIMEOUT_US 3000000u

typedef struct {
    uint32_t symbols[C3_RMT_WDOG_MAX_SYMBOLS + 1u];
    uint32_t timeout_us;
    uint32_t encoded_ticks;
    uint8_t count;
    bool valid;
} c3_rmt_wdog_program_t;

typedef struct {
    uint32_t starts;
    uint32_t pets;
    uint32_t timeouts;
    uint32_t errors;
    uint32_t timeout_us;
    uint32_t last_gap_us;
    uint32_t max_gap_us;
    bool running;
    bool timed_out;
} c3_rmt_wdog_stats_t;

typedef void (*c3_rmt_wdog_cb_t)(void *ctx);

bool c3_rmt_wdog_encode_timeout_us(uint32_t timeout_us, c3_rmt_wdog_program_t *out);
bool c3_rmt_wdog_init(int debug_gpio, c3_rmt_wdog_cb_t cb, void *ctx);
bool c3_rmt_wdog_start(uint32_t timeout_us);
void c3_rmt_wdog_pet(void);
void c3_rmt_wdog_stop(void);
void c3_rmt_wdog_deinit(void);
void c3_rmt_wdog_get_stats(c3_rmt_wdog_stats_t *out);
