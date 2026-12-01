#include "c3_rmt_sequencer.h"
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

bool IRAM_ATTR c3_rmt_seq_encode_delay_us(uint32_t delay_us, uint32_t pulse_us, uint32_t *out_word)
{
    if (!out_word || delay_us < C3_RMT_SEQ_MIN_DELAY_US || delay_us > C3_RMT_SEQ_MAX_DELAY_US) {
        return false;
    }
    uint32_t p = pulse_us ? pulse_us : 10u;
    if (p >= delay_us) {
        p = delay_us / 2u;
    }
    if (p == 0u) {
        p = 1u;
    }
    uint32_t d0 = 0u;
    uint32_t d1 = 0u;
    if (delay_us - p > 32767u) {
        d0 = delay_us - 32767u;
        d1 = 32767u;
    } else {
        d0 = p;
        d1 = delay_us - p;
    }
    if (d0 == 0u || d0 > 32767u || d1 == 0u || d1 > 32767u) {
        return false;
    }
    *out_word = (d0 & 0x7FFFu) | (1u << 15) | ((d1 & 0x7FFFu) << 16);
    return true;
}

static inline void IRAM_ATTR zero_seq_program(c3_rmt_seq_program_t *out)
{
    uint8_t *p = (uint8_t *)out;
    for (size_t i = 0u; i < sizeof(*out); ++i) {
        p[i] = 0u;
    }
}

bool IRAM_ATTR c3_rmt_seq_build_program(const c3_rmt_seq_hop_t *hops, unsigned count,
                                        uint16_t loop_count, c3_rmt_seq_program_t *out)
{
    if (!hops || !out || count < 1u || count > C3_RMT_SEQ_MAX_HOPS ||
        loop_count > C3_RMT_SEQ_MAX_LOOPS) {
        return false;
    }
    zero_seq_program(out);
    for (unsigned i = 0u; i < count; ++i) {
        if (!c3_rmt_seq_encode_delay_us(hops[i].delay_us, 10u, &out->symbols[i])) {
            zero_seq_program(out);
            return false;
        }
        out->hops[i] = hops[i];
    }
    out->symbols[count] = 0u;
    out->count = (uint8_t)count;
    out->loop_count = loop_count;
    out->valid = true;
    return true;
}

bool c3_rmt_seq_build_bis_subevents(uint32_t lead_us, const c3_bis_plan_t *bis1,
                                    const c3_bis_plan_t *bis2, uint32_t iso_interval_us,
                                    uint16_t loop_count, c3_rmt_seq_program_t *out)
{
    if (!bis1 || !out || bis1->count < 1u || bis1->count > C3_BIS_PLAN_SUBEVENTS ||
        lead_us < C3_RMT_SEQ_MIN_DELAY_US || lead_us > C3_RMT_SEQ_MAX_DELAY_US) {
        return false;
    }
    if (bis2 && (bis2->count < 1u || bis2->count > C3_BIS_PLAN_SUBEVENTS)) {
        return false;
    }

    struct {
        uint64_t off_hus;
        uint8_t bis;
        uint8_t copy;
        uint8_t channel;
    } entries[C3_BIS_PLAN_SUBEVENTS * 2u];
    unsigned n = 0u;
    uint64_t base_hus = bis1->start_hus[0];

    const c3_bis_plan_t *plans[2] = {bis1, bis2};
    for (unsigned p = 0u; p < 2u; ++p) {
        if (!plans[p]) {
            continue;
        }
        for (unsigned c = 0u; c < plans[p]->count; ++c) {
            uint64_t off = (plans[p]->start_hus[c] + C3_BT_CLOCK_WRAP_HUS - base_hus) %
                           C3_BT_CLOCK_WRAP_HUS;
            if (off >= C3_BT_CLOCK_WRAP_HUS / 2u) {
                return false;
            }
            entries[n].off_hus = off;
            entries[n].bis = plans[p]->bis_index;
            entries[n].copy = (uint8_t)c;
            entries[n].channel = plans[p]->channel[c];
            ++n;
        }
    }

    for (unsigned i = 1u; i < n; ++i) {
        __typeof__(entries[0]) key = entries[i];
        unsigned j = i;
        while (j > 0u && entries[j - 1u].off_hus > key.off_hus) {
            entries[j] = entries[j - 1u];
            --j;
        }
        entries[j] = key;
    }

    c3_rmt_seq_hop_t hops[C3_RMT_SEQ_MAX_HOPS];
    memset(hops, 0, sizeof(hops));
    for (unsigned i = 0u; i < n; ++i) {
        uint32_t d_us = lead_us;
        if (i > 0u) {
            uint64_t diff_hus = entries[i].off_hus - entries[i - 1u].off_hus;
            d_us = (uint32_t)((diff_hus + 1u) / 2u);
        }
        if (d_us < C3_RMT_SEQ_MIN_DELAY_US || d_us > C3_RMT_SEQ_MAX_DELAY_US) {
            return false;
        }
        hops[i] = (c3_rmt_seq_hop_t){
            .delay_us = d_us,
            .tag = (uint16_t)i,
            .bis = entries[i].bis,
            .copy = entries[i].copy,
            .channel = entries[i].channel,
        };
    }

    unsigned count = n;
    if (loop_count != 1u && iso_interval_us > 0u) {
        uint32_t span_us = (uint32_t)((entries[n - 1u].off_hus + 1u) / 2u);
        if (iso_interval_us > span_us + 1u) {
            uint32_t wrap_us = iso_interval_us - span_us;
            if (count >= C3_RMT_SEQ_MAX_HOPS || wrap_us < C3_RMT_SEQ_MIN_DELAY_US ||
                wrap_us > C3_RMT_SEQ_MAX_DELAY_US) {
                return false;
            }
            hops[count] = (c3_rmt_seq_hop_t){
                .delay_us = wrap_us,
                .tag = 0xFFFFu,
                .bis = 0u,
                .copy = 0u,
                .channel = 0u,
            };
            ++count;
        }
    }

    return c3_rmt_seq_build_program(hops, count, loop_count, out);
}

#if defined(ESP_PLATFORM) && SOC_RMT_SUPPORTED
static DRAM_ATTR portMUX_TYPE s_seq_mux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR bool s_seq_inited;
static DRAM_ATTR int s_seq_gpio = -1;
static DRAM_ATTR c3_rmt_seq_hop_cb_t s_seq_cb;
static DRAM_ATTR void *s_seq_ctx;
static DRAM_ATTR c3_rmt_seq_program_t s_active_prog;
static DRAM_ATTR c3_rmt_seq_stats_t s_seq_stats;
static DRAM_ATTR unsigned s_hop_cursor;
static DRAM_ATTR unsigned s_loop_iter;
static DRAM_ATTR uint32_t s_last_cyc;
static intr_handle_t s_seq_intr;

static inline bool IRAM_ATTR seq_is_looping(const c3_rmt_seq_program_t *prog)
{
    return prog->loop_count != 1u;
}

typedef struct {
    unsigned idx;
    unsigned iter;
    c3_rmt_seq_hop_t hop;
    c3_rmt_seq_hop_cb_t cb;
    void *ctx;
} seq_pending_cb_t;

static void IRAM_ATTR seq_pop_hop_locked(seq_pending_cb_t *out)
{
    uint32_t now_cyc = esp_cpu_get_cycle_count();
    uint32_t dt_us = (now_cyc - s_last_cyc) / 160u;
    s_last_cyc = now_cyc;
    s_seq_stats.last_hop_us = dt_us;
    if (s_seq_stats.hops_fired == 0u) {
        s_seq_stats.min_hop_us = dt_us;
        s_seq_stats.max_hop_us = dt_us;
    } else {
        if (dt_us < s_seq_stats.min_hop_us) {
            s_seq_stats.min_hop_us = dt_us;
        }
        if (dt_us > s_seq_stats.max_hop_us) {
            s_seq_stats.max_hop_us = dt_us;
        }
    }

    out->idx = s_hop_cursor;
    out->iter = s_loop_iter;
    out->hop = s_active_prog.hops[out->idx];
    out->cb = s_seq_cb;
    out->ctx = s_seq_ctx;

    s_seq_stats.active_hop = (uint8_t)out->idx;
    ++s_seq_stats.hops_fired;
    ++s_hop_cursor;
    if (seq_is_looping(&s_active_prog) && s_hop_cursor >= s_active_prog.count) {
        s_hop_cursor = 0u;
        ++s_loop_iter;
    }
}

static void IRAM_ATTR rmt_seq_isr(void *arg)
{
    (void)arg;
    const uint32_t mask = RMT_LL_EVENT_TX_THRES(0) | RMT_LL_EVENT_TX_DONE(0) |
                          RMT_LL_EVENT_TX_LOOP_END(0) | RMT_LL_EVENT_TX_ERROR(0);
    uint32_t status = RMT.int_st.val & mask;
    if (!status) {
        return;
    }
    rmt_ll_clear_interrupt_status(&RMT, status);

    seq_pending_cb_t pending[2];
    unsigned pending_count = 0u;

    portENTER_CRITICAL_ISR(&s_seq_mux);
    if (status & RMT_LL_EVENT_TX_ERROR(0)) {
        ++s_seq_stats.errors;
    }
    if ((status & RMT_LL_EVENT_TX_THRES(0)) && s_active_prog.valid &&
        s_hop_cursor < s_active_prog.count) {
        seq_pop_hop_locked(&pending[pending_count++]);
    }
    if (status & RMT_LL_EVENT_TX_DONE(0)) {
        if (!seq_is_looping(&s_active_prog) && s_active_prog.valid &&
            s_hop_cursor < s_active_prog.count) {
            seq_pop_hop_locked(&pending[pending_count++]);
        }
        s_seq_stats.running = false;
        ++s_seq_stats.done_events;
    }
    if (status & RMT_LL_EVENT_TX_LOOP_END(0)) {
        rmt_ll_tx_stop(&RMT, 0);
        rmt_ll_tx_enable_loop(&RMT, 0, false);
        s_seq_stats.running = false;
        ++s_seq_stats.loop_events;
    }
    portEXIT_CRITICAL_ISR(&s_seq_mux);

    for (unsigned i = 0u; i < pending_count; ++i) {
        if (pending[i].cb) {
            pending[i].cb(pending[i].idx, &pending[i].hop, pending[i].iter, pending[i].ctx);
        }
    }
}

bool c3_rmt_seq_init(int debug_gpio, c3_rmt_seq_hop_cb_t cb, void *ctx)
{
    if (s_seq_inited) {
        return false;
    }
    if (!c3_rmt_core_acquire()) {
        return false;
    }

    const uint32_t mask = RMT_LL_EVENT_TX_MASK(0) | RMT_LL_EVENT_TX_ERROR(0);
    rmt_ll_enable_interrupt(&RMT, mask, false);
    rmt_ll_tx_stop(&RMT, 0);
    rmt_ll_tx_enable_loop(&RMT, 0, false);
    rmt_ll_tx_set_mem_blocks(&RMT, 0, 1);
    rmt_ll_tx_set_channel_clock_div(&RMT, 0, 80); /* 80 MHz / 80 = 1 MHz (1 us/tick) */
    rmt_ll_tx_reset_channels_clock_div(&RMT, 1u);
    rmt_ll_tx_enable_carrier_modulation(&RMT, 0, false);
    rmt_ll_tx_fix_idle_level(&RMT, 0, 0, true);
    rmt_ll_tx_enable_wrap(&RMT, 0, false);
    rmt_ll_tx_set_limit(&RMT, 0, 1u);
    rmt_ll_tx_reset_pointer(&RMT, 0);
    rmt_ll_clear_interrupt_status(&RMT, mask);

    if (debug_gpio >= 0) {
        gpio_reset_pin((gpio_num_t)debug_gpio);
        gpio_set_direction((gpio_num_t)debug_gpio, GPIO_MODE_OUTPUT);
        esp_rom_gpio_connect_out_signal((uint32_t)debug_gpio, RMT_SIG_OUT0_IDX, false, false);
    }

#if defined(C3_CIS_RE_IRQ_PRIORITY_SHAPING) && C3_CIS_RE_IRQ_PRIORITY_SHAPING
    int prio_flag = ESP_INTR_FLAG_LEVEL3;
#else
    int prio_flag = ESP_INTR_FLAG_LOWMED;
#endif
    int intr_flags = ESP_INTR_FLAG_SHARED | ESP_INTR_FLAG_IRAM | prio_flag;
    if (esp_intr_alloc_intrstatus(ETS_RMT_INTR_SOURCE, intr_flags,
                                  (uint32_t)(uintptr_t)rmt_ll_get_interrupt_status_reg(&RMT),
                                  mask, rmt_seq_isr, NULL, &s_seq_intr) != ESP_OK) {
        if (debug_gpio >= 0) {
            gpio_reset_pin((gpio_num_t)debug_gpio);
        }
        c3_rmt_core_release();
        return false;
    }

    portENTER_CRITICAL(&s_seq_mux);
    memset(&s_active_prog, 0, sizeof(s_active_prog));
    memset(&s_seq_stats, 0, sizeof(s_seq_stats));
    s_seq_gpio = debug_gpio;
    s_seq_cb = cb;
    s_seq_ctx = ctx;
    s_hop_cursor = 0u;
    s_loop_iter = 0u;
    s_seq_inited = true;
    portEXIT_CRITICAL(&s_seq_mux);
    return true;
}

bool IRAM_ATTR c3_rmt_seq_start(const c3_rmt_seq_program_t *prog)
{
    if (!prog || !prog->valid || prog->count < 1u || prog->count > C3_RMT_SEQ_MAX_HOPS ||
        prog->loop_count > C3_RMT_SEQ_MAX_LOOPS) {
        return false;
    }
    volatile uint32_t *mem = c3_rmt_core_mem(0u);
    if (!mem) {
        return false;
    }

    portENTER_CRITICAL_SAFE(&s_seq_mux);
    if (!s_seq_inited) {
        portEXIT_CRITICAL_SAFE(&s_seq_mux);
        return false;
    }

    const uint32_t all_mask = RMT_LL_EVENT_TX_MASK(0) | RMT_LL_EVENT_TX_ERROR(0);
    rmt_ll_enable_interrupt(&RMT, all_mask, false);
    rmt_ll_tx_stop(&RMT, 0);
    rmt_ll_tx_enable_loop(&RMT, 0, false);
    rmt_ll_tx_reset_pointer(&RMT, 0);

    s_active_prog = *prog;
    for (unsigned i = 0u; i <= prog->count; ++i) {
        mem[i] = prog->symbols[i];
    }

    bool looping = (prog->loop_count != 1u);
    rmt_ll_tx_enable_loop(&RMT, 0, looping);
    rmt_ll_tx_reset_loop_count(&RMT, 0);
    if (prog->loop_count > 1u) {
        rmt_ll_tx_set_loop_count(&RMT, 0, prog->loop_count);
        rmt_ll_tx_enable_loop_count(&RMT, 0, true);
    } else {
        rmt_ll_tx_enable_loop_count(&RMT, 0, false);
    }

    s_hop_cursor = 0u;
    s_loop_iter = 0u;
    s_last_cyc = esp_cpu_get_cycle_count();
    s_seq_stats.running = true;
    ++s_seq_stats.starts;

    uint32_t ena_mask = RMT_LL_EVENT_TX_ERROR(0);
    if (!looping && prog->count == 1u) {
        ena_mask |= RMT_LL_EVENT_TX_DONE(0);
    } else if (!looping) {
        ena_mask |= RMT_LL_EVENT_TX_THRES(0) | RMT_LL_EVENT_TX_DONE(0);
    } else {
        ena_mask |= RMT_LL_EVENT_TX_THRES(0);
        if (prog->loop_count > 1u) {
            ena_mask |= RMT_LL_EVENT_TX_LOOP_END(0);
        }
    }
    rmt_ll_clear_interrupt_status(&RMT, all_mask);
    rmt_ll_enable_interrupt(&RMT, ena_mask, true);
    rmt_ll_tx_start(&RMT, 0);
    portEXIT_CRITICAL_SAFE(&s_seq_mux);
    return true;
}

void IRAM_ATTR c3_rmt_seq_stop(void)
{
    portENTER_CRITICAL_SAFE(&s_seq_mux);
    if (s_seq_inited) {
        const uint32_t mask = RMT_LL_EVENT_TX_MASK(0) | RMT_LL_EVENT_TX_ERROR(0);
        rmt_ll_enable_interrupt(&RMT, mask, false);
        rmt_ll_tx_stop(&RMT, 0);
        rmt_ll_tx_enable_loop(&RMT, 0, false);
        rmt_ll_clear_interrupt_status(&RMT, mask);
        s_seq_stats.running = false;
    }
    portEXIT_CRITICAL_SAFE(&s_seq_mux);
}

void c3_rmt_seq_deinit(void)
{
    if (!s_seq_inited) {
        return;
    }
    c3_rmt_seq_stop();
    if (s_seq_intr) {
        esp_intr_free(s_seq_intr);
        s_seq_intr = NULL;
    }
    if (s_seq_gpio >= 0) {
        gpio_reset_pin((gpio_num_t)s_seq_gpio);
        s_seq_gpio = -1;
    }
    portENTER_CRITICAL(&s_seq_mux);
    s_seq_inited = false;
    s_seq_cb = NULL;
    s_seq_ctx = NULL;
    portEXIT_CRITICAL(&s_seq_mux);
    c3_rmt_core_release();
}

void c3_rmt_seq_get_stats(c3_rmt_seq_stats_t *out)
{
    if (!out) {
        return;
    }
    portENTER_CRITICAL(&s_seq_mux);
    *out = s_seq_stats;
    portEXIT_CRITICAL(&s_seq_mux);
}
#else
bool c3_rmt_seq_init(int debug_gpio, c3_rmt_seq_hop_cb_t cb, void *ctx)
{
    (void)debug_gpio;
    (void)cb;
    (void)ctx;
    return false;
}
bool c3_rmt_seq_start(const c3_rmt_seq_program_t *prog)
{
    (void)prog;
    return false;
}
void c3_rmt_seq_stop(void) {}
void c3_rmt_seq_deinit(void) {}
void c3_rmt_seq_get_stats(c3_rmt_seq_stats_t *out)
{
    if (out) {
        memset(out, 0, sizeof(*out));
    }
}
#endif
