#include "c3_rmt_watchdog.h"
#include "c3_rmt_core.h"
#include <string.h>

#if defined(ESP_PLATFORM)
#include "soc/soc_caps.h"
#if SOC_RMT_SUPPORTED
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_intr_alloc.h"
#include "esp_rom_gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "hal/rmt_ll.h"
#include "soc/gpio_sig_map.h"
#include "soc/interrupts.h"
#include "soc/rmt_struct.h"
#endif
#endif

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#ifndef DRAM_ATTR
#define DRAM_ATTR
#endif

#define WDOG_PHYS_CH 1u

static inline void IRAM_ATTR zero_wdog_program(c3_rmt_wdog_program_t *out)
{
    uint8_t *p = (uint8_t *)out;
    for (size_t i = 0u; i < sizeof(*out); ++i) {
        p[i] = 0u;
    }
}

bool IRAM_ATTR c3_rmt_wdog_encode_timeout_us(uint32_t timeout_us, c3_rmt_wdog_program_t *out)
{
    if (!out || timeout_us < C3_RMT_WDOG_MIN_TIMEOUT_US ||
        timeout_us > C3_RMT_WDOG_MAX_TIMEOUT_US) {
        return false;
    }

    zero_wdog_program(out);
    uint32_t total_ticks = (timeout_us / 25u) * 8u + ((timeout_us % 25u) * 8u + 12u) / 25u;
    if (total_ticks < 2u) {
        return false;
    }

    uint32_t rem = total_ticks;
    uint8_t count = 0u;
    while (rem > 0u) {
        if (count >= C3_RMT_WDOG_MAX_SYMBOLS || rem < 2u) {
            zero_wdog_program(out);
            return false;
        }
        uint32_t chunk;
        if (rem > 65534u) {
            chunk = (rem == 65535u) ? 65532u : 65534u;
        } else {
            chunk = rem;
        }
        uint32_t d0 = (chunk > 32767u) ? 32767u : (chunk / 2u);
        uint32_t d1 = chunk - d0;
        if (d0 == 0u || d0 > 32767u || d1 == 0u || d1 > 32767u) {
            zero_wdog_program(out);
            return false;
        }
        out->symbols[count++] = (d0 & 0x7FFFu) | (1u << 15) | ((d1 & 0x7FFFu) << 16);
        rem -= chunk;
    }

    out->symbols[count] = 0u;
    out->timeout_us = timeout_us;
    out->encoded_ticks = total_ticks;
    out->count = count;
    out->valid = true;
    return true;
}

#if defined(ESP_PLATFORM) && SOC_RMT_SUPPORTED
static DRAM_ATTR portMUX_TYPE s_wdog_mux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR bool s_wdog_inited;
static DRAM_ATTR int s_wdog_gpio = -1;
static DRAM_ATTR c3_rmt_wdog_cb_t s_wdog_cb;
static DRAM_ATTR void *s_wdog_ctx;
static DRAM_ATTR c3_rmt_wdog_program_t s_wdog_prog;
static DRAM_ATTR c3_rmt_wdog_stats_t s_wdog_stats;
static DRAM_ATTR uint32_t s_last_pet_cyc;
static DRAM_ATTR bool s_have_pet;
static intr_handle_t s_wdog_intr;

static void IRAM_ATTR rmt_wdog_isr(void *arg)
{
    (void)arg;
    const uint32_t mask = RMT_LL_EVENT_TX_DONE(WDOG_PHYS_CH) |
                          RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH);
    uint32_t status = RMT.int_st.val & mask;
    if (!status) {
        return;
    }
    rmt_ll_clear_interrupt_status(&RMT, status);

    c3_rmt_wdog_cb_t cb = NULL;
    void *ctx = NULL;

    portENTER_CRITICAL_ISR(&s_wdog_mux);
    if (status & RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH)) {
        ++s_wdog_stats.errors;
    }
    if (status & RMT_LL_EVENT_TX_DONE(WDOG_PHYS_CH)) {
        ++s_wdog_stats.timeouts;
        s_wdog_stats.timed_out = true;
        s_wdog_stats.running = false;
        cb = s_wdog_cb;
        ctx = s_wdog_ctx;
    }
    portEXIT_CRITICAL_ISR(&s_wdog_mux);

    if (cb) {
        cb(ctx);
    }
}

bool c3_rmt_wdog_init(int debug_gpio, c3_rmt_wdog_cb_t cb, void *ctx)
{
    if (s_wdog_inited) {
        return false;
    }
    if (!c3_rmt_core_acquire()) {
        return false;
    }

    const uint32_t mask = RMT_LL_EVENT_TX_MASK(WDOG_PHYS_CH) | RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH);
    rmt_ll_enable_interrupt(&RMT, mask, false);
    rmt_ll_tx_stop(&RMT, WDOG_PHYS_CH);
    rmt_ll_tx_enable_loop(&RMT, WDOG_PHYS_CH, false);
    rmt_ll_tx_set_mem_blocks(&RMT, WDOG_PHYS_CH, 1);
    rmt_ll_tx_set_channel_clock_div(&RMT, WDOG_PHYS_CH, C3_RMT_WDOG_CLK_DIV);
    rmt_ll_tx_reset_channels_clock_div(&RMT, 1u << WDOG_PHYS_CH);
    rmt_ll_tx_enable_carrier_modulation(&RMT, WDOG_PHYS_CH, false);
    rmt_ll_tx_fix_idle_level(&RMT, WDOG_PHYS_CH, 0, true);
    rmt_ll_tx_enable_wrap(&RMT, WDOG_PHYS_CH, false);
    rmt_ll_tx_reset_pointer(&RMT, WDOG_PHYS_CH);
    rmt_ll_clear_interrupt_status(&RMT, mask);

    if (debug_gpio >= 0) {
        gpio_reset_pin((gpio_num_t)debug_gpio);
        gpio_set_direction((gpio_num_t)debug_gpio, GPIO_MODE_OUTPUT);
        esp_rom_gpio_connect_out_signal((uint32_t)debug_gpio, RMT_SIG_OUT1_IDX, false, false);
    }

#if defined(C3_CIS_RE_IRQ_PRIORITY_SHAPING) && C3_CIS_RE_IRQ_PRIORITY_SHAPING
    int prio_flag = ESP_INTR_FLAG_LEVEL3;
#else
    int prio_flag = ESP_INTR_FLAG_LOWMED;
#endif
    int intr_flags = ESP_INTR_FLAG_SHARED | ESP_INTR_FLAG_IRAM | prio_flag;
    const uint32_t isr_mask = RMT_LL_EVENT_TX_DONE(WDOG_PHYS_CH) |
                              RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH);
    if (esp_intr_alloc_intrstatus(ETS_RMT_INTR_SOURCE, intr_flags,
                                  (uint32_t)(uintptr_t)rmt_ll_get_interrupt_status_reg(&RMT),
                                  isr_mask, rmt_wdog_isr, NULL, &s_wdog_intr) != ESP_OK) {
        if (debug_gpio >= 0) {
            gpio_reset_pin((gpio_num_t)debug_gpio);
        }
        c3_rmt_core_release();
        return false;
    }

    portENTER_CRITICAL(&s_wdog_mux);
    memset(&s_wdog_prog, 0, sizeof(s_wdog_prog));
    memset(&s_wdog_stats, 0, sizeof(s_wdog_stats));
    s_wdog_gpio = debug_gpio;
    s_wdog_cb = cb;
    s_wdog_ctx = ctx;
    s_last_pet_cyc = 0u;
    s_have_pet = false;
    s_wdog_inited = true;
    portEXIT_CRITICAL(&s_wdog_mux);
    return true;
}

bool c3_rmt_wdog_start(uint32_t timeout_us)
{
    c3_rmt_wdog_program_t prog;
    if (!c3_rmt_wdog_encode_timeout_us(timeout_us, &prog)) {
        return false;
    }
    volatile uint32_t *mem = c3_rmt_core_mem(WDOG_PHYS_CH);
    if (!mem) {
        return false;
    }

    portENTER_CRITICAL(&s_wdog_mux);
    if (!s_wdog_inited) {
        portEXIT_CRITICAL(&s_wdog_mux);
        return false;
    }

    const uint32_t mask = RMT_LL_EVENT_TX_DONE(WDOG_PHYS_CH) |
                          RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH);
    rmt_ll_enable_interrupt(&RMT, mask, false);
    rmt_ll_tx_stop(&RMT, WDOG_PHYS_CH);
    rmt_ll_tx_reset_pointer(&RMT, WDOG_PHYS_CH);

    s_wdog_prog = prog;
    for (unsigned i = 0u; i <= prog.count; ++i) {
        mem[i] = prog.symbols[i];
    }

    s_last_pet_cyc = esp_cpu_get_cycle_count();
    s_have_pet = false;
    s_wdog_stats.timeout_us = timeout_us;
    s_wdog_stats.running = true;
    s_wdog_stats.timed_out = false;
    ++s_wdog_stats.starts;

    rmt_ll_clear_interrupt_status(&RMT, mask);
    rmt_ll_enable_interrupt(&RMT, mask, true);
    rmt_ll_tx_start(&RMT, WDOG_PHYS_CH);
    portEXIT_CRITICAL(&s_wdog_mux);
    return true;
}

void IRAM_ATTR c3_rmt_wdog_pet(void)
{
    portENTER_CRITICAL_SAFE(&s_wdog_mux);
    if (s_wdog_inited && s_wdog_prog.valid) {
        uint32_t now_cyc = esp_cpu_get_cycle_count();
        if (s_have_pet) {
            uint32_t gap_us = (now_cyc - s_last_pet_cyc) / 160u;
            s_wdog_stats.last_gap_us = gap_us;
            if (gap_us > s_wdog_stats.max_gap_us) {
                s_wdog_stats.max_gap_us = gap_us;
            }
        }
        s_last_pet_cyc = now_cyc;
        s_have_pet = true;
        ++s_wdog_stats.pets;
        s_wdog_stats.timed_out = false;
        s_wdog_stats.running = true;

        const uint32_t mask = RMT_LL_EVENT_TX_DONE(WDOG_PHYS_CH) |
                              RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH);
        rmt_ll_tx_stop(&RMT, WDOG_PHYS_CH);
        rmt_ll_clear_interrupt_status(&RMT, mask);
        rmt_ll_tx_reset_pointer(&RMT, WDOG_PHYS_CH);
        rmt_ll_enable_interrupt(&RMT, mask, true);
        rmt_ll_tx_start(&RMT, WDOG_PHYS_CH);
    }
    portEXIT_CRITICAL_SAFE(&s_wdog_mux);
}

void IRAM_ATTR c3_rmt_wdog_stop(void)
{
    portENTER_CRITICAL_SAFE(&s_wdog_mux);
    if (s_wdog_inited) {
        const uint32_t mask = RMT_LL_EVENT_TX_DONE(WDOG_PHYS_CH) |
                              RMT_LL_EVENT_TX_ERROR(WDOG_PHYS_CH);
        rmt_ll_enable_interrupt(&RMT, mask, false);
        rmt_ll_tx_stop(&RMT, WDOG_PHYS_CH);
        rmt_ll_clear_interrupt_status(&RMT, mask);
        s_wdog_stats.running = false;
    }
    portEXIT_CRITICAL_SAFE(&s_wdog_mux);
}

void c3_rmt_wdog_deinit(void)
{
    if (!s_wdog_inited) {
        return;
    }
    c3_rmt_wdog_stop();
    if (s_wdog_intr) {
        esp_intr_free(s_wdog_intr);
        s_wdog_intr = NULL;
    }
    if (s_wdog_gpio >= 0) {
        gpio_reset_pin((gpio_num_t)s_wdog_gpio);
        s_wdog_gpio = -1;
    }
    portENTER_CRITICAL(&s_wdog_mux);
    s_wdog_inited = false;
    s_wdog_cb = NULL;
    s_wdog_ctx = NULL;
    s_wdog_prog.valid = false;
    portEXIT_CRITICAL(&s_wdog_mux);
    c3_rmt_core_release();
}

void c3_rmt_wdog_get_stats(c3_rmt_wdog_stats_t *out)
{
    if (!out) {
        return;
    }
    portENTER_CRITICAL(&s_wdog_mux);
    *out = s_wdog_stats;
    portEXIT_CRITICAL(&s_wdog_mux);
}
#else
static bool s_host_wdog_inited;
static c3_rmt_wdog_cb_t s_host_wdog_cb;
static void *s_host_wdog_ctx;
static c3_rmt_wdog_program_t s_host_wdog_prog;
static c3_rmt_wdog_stats_t s_host_wdog_stats;

bool c3_rmt_wdog_init(int debug_gpio, c3_rmt_wdog_cb_t cb, void *ctx)
{
    (void)debug_gpio;
    if (s_host_wdog_inited) {
        return false;
    }
    memset(&s_host_wdog_prog, 0, sizeof(s_host_wdog_prog));
    memset(&s_host_wdog_stats, 0, sizeof(s_host_wdog_stats));
    s_host_wdog_cb = cb;
    s_host_wdog_ctx = ctx;
    s_host_wdog_inited = true;
    return true;
}

bool c3_rmt_wdog_start(uint32_t timeout_us)
{
    if (!s_host_wdog_inited || !c3_rmt_wdog_encode_timeout_us(timeout_us, &s_host_wdog_prog)) {
        return false;
    }
    s_host_wdog_stats.timeout_us = timeout_us;
    s_host_wdog_stats.running = true;
    s_host_wdog_stats.timed_out = false;
    ++s_host_wdog_stats.starts;
    return true;
}

void c3_rmt_wdog_pet(void)
{
    if (!s_host_wdog_inited || !s_host_wdog_prog.valid) {
        return;
    }
    ++s_host_wdog_stats.pets;
    s_host_wdog_stats.timed_out = false;
    s_host_wdog_stats.running = true;
}

void c3_rmt_wdog_stop(void)
{
    if (s_host_wdog_inited) {
        s_host_wdog_stats.running = false;
    }
}

void c3_rmt_wdog_deinit(void)
{
    s_host_wdog_inited = false;
    s_host_wdog_cb = NULL;
    s_host_wdog_ctx = NULL;
    s_host_wdog_prog.valid = false;
    s_host_wdog_stats.running = false;
}

void c3_rmt_wdog_get_stats(c3_rmt_wdog_stats_t *out)
{
    if (out) {
        *out = s_host_wdog_stats;
    }
}
#endif
