#include "c3_rmt_radio_prof.h"
#include "c3_rmt_core.h"
#include <string.h>

#if defined(ESP_PLATFORM)
#include "soc/soc_caps.h"
#if SOC_RMT_SUPPORTED
#include "driver/gpio.h"
#include "esp_attr.h"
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

#ifndef RW_RX_ON_IDX
#define RW_RX_ON_IDX 110
#endif
#ifndef SYNCFOUND_FLAG_IDX
#define SYNCFOUND_FLAG_IDX 102
#endif
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#ifndef DRAM_ATTR
#define DRAM_ATTR
#endif

c3_rmt_radio_config_t c3_rmt_radio_default_config(uint32_t iso_interval_us)
{
    return (c3_rmt_radio_config_t){
        .prof_gpio = 5,
        .prof_sig_idx = RW_RX_ON_IDX,
        .drift_gpio = 6,
        .drift_sig_idx = SYNCFOUND_FLAG_IDX,
        .iso_interval_us = iso_interval_us,
        .drift_window_intervals = 100u,
    };
}

void c3_rmt_prof_stats_reset(c3_rmt_radio_prof_stats_t *st)
{
    if (st) {
        memset(st, 0, sizeof(*st));
    }
}

static inline void IRAM_ATTR record_half_symbol(c3_rmt_radio_prof_stats_t *st,
                                                uint32_t dur,
                                                uint32_t level,
                                                uint32_t tick_ps)
{
    if (!dur) {
        return;
    }
    uint32_t ns = (uint32_t)(((uint64_t)dur * tick_ps + 500u) / 1000u);
    if (level) {
        if (st->high_count == 0u || ns < st->high_min_ns) {
            st->high_min_ns = ns;
        }
        if (ns > st->high_max_ns) {
            st->high_max_ns = ns;
        }
        st->high_sum_ns += ns;
        ++st->high_count;
    } else {
        if (st->low_count == 0u || ns < st->low_min_ns) {
            st->low_min_ns = ns;
        }
        if (ns > st->low_max_ns) {
            st->low_max_ns = ns;
        }
        st->low_sum_ns += ns;
        ++st->low_count;
    }
}

void IRAM_ATTR c3_rmt_prof_ingest_symbols(c3_rmt_radio_prof_stats_t *st,
                                          const uint32_t *symbols,
                                          unsigned count,
                                          uint32_t tick_ps)
{
    if (!st || !symbols || !count || !tick_ps) {
        return;
    }
    ++st->bursts;
    for (unsigned i = 0u; i < count; ++i) {
        uint32_t w = symbols[i];
        record_half_symbol(st, w & 0x7FFFu, (w >> 15) & 1u, tick_ps);
        record_half_symbol(st, (w >> 16) & 0x7FFFu, (w >> 31) & 1u, tick_ps);
        st->recent_symbols[(st->symbols + i) & 15u] = w;
    }
    st->symbols += count;
    st->recent_count = st->symbols < 16u ? (uint8_t)st->symbols : 16u;
}

bool c3_rmt_drift_init(c3_rmt_drift_t *d, uint32_t nominal_interval_us,
                       uint32_t tick_ps, uint32_t window_intervals)
{
    if (!d || !nominal_interval_us || !tick_ps || !window_intervals) {
        return false;
    }
    uint64_t nom = ((uint64_t)nominal_interval_us * 1000000ULL) / tick_ps;
    if (!nom || nom > UINT32_MAX / 8u) {
        return false;
    }
    memset(d, 0, sizeof(*d));
    d->nominal_ticks = (uint32_t)nom;
    d->tol_ticks = d->nominal_ticks / 200u;
    if (d->tol_ticks == 0u) {
        d->tol_ticks = 1u;
    }
    d->window_intervals = window_intervals;
    d->tick_ps = tick_ps;
    return true;
}

bool IRAM_ATTR c3_rmt_drift_observe_ticks(c3_rmt_drift_t *d, uint32_t dt_ticks)
{
    if (!d || !dt_ticks || !d->nominal_ticks || !d->window_intervals) {
        return false;
    }
    d->accum_ticks += dt_ticks;
    if (d->accum_ticks + d->tol_ticks < d->nominal_ticks) {
        return false;
    }

    for (uint32_t k = 1u; k <= 4u; ++k) {
        uint64_t target = (uint64_t)k * d->nominal_ticks;
        uint64_t tol = (uint64_t)k * d->tol_ticks;
        int64_t err = (int64_t)d->accum_ticks - (int64_t)target;
        uint64_t abs_err = err >= 0 ? (uint64_t)err : (uint64_t)(-err);
        if (abs_err <= tol) {
            d->win_err_ticks += err;
            d->win_nom_ticks += target;
            d->win_count += k;
            d->total_intervals += k;
            d->accum_ticks = 0u;
            if (d->win_count >= d->window_intervals && d->win_nom_ticks > 0u) {
                int64_t half = (int64_t)(d->win_nom_ticks / 2u);
                int64_t num = -(d->win_err_ticks * 1000000LL);
                int64_t raw_ppm = (num + (num >= 0 ? half : -half)) / (int64_t)d->win_nom_ticks;
                if (raw_ppm >= -500 && raw_ppm <= 500) {
                    if (raw_ppm > 100) {
                        raw_ppm = 100;
                    } else if (raw_ppm < -100) {
                        raw_ppm = -100;
                    }
                    d->last_ppm = (int32_t)raw_ppm;
                    d->ppm_valid = true;
                }
                d->win_err_ticks = 0;
                d->win_nom_ticks = 0u;
                d->win_count = 0u;
            }
            return true;
        }
    }

    d->accum_ticks = 0u;
    ++d->rejected_gaps;
    return false;
}

bool c3_rmt_drift_get_ppm(const c3_rmt_drift_t *d, int32_t *out_ppm)
{
    if (!d || !out_ppm || !d->ppm_valid) {
        return false;
    }
    *out_ppm = d->last_ppm;
    return true;
}

#if defined(ESP_PLATFORM) && SOC_RMT_SUPPORTED
static DRAM_ATTR portMUX_TYPE s_prof_mux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR bool s_prof_active;
static DRAM_ATTR int s_prof_gpio = -1;
static DRAM_ATTR int s_drift_gpio = -1;
static DRAM_ATTR c3_rmt_radio_prof_stats_t s_prof_stats;
static DRAM_ATTR c3_rmt_drift_t s_drift;
static DRAM_ATTR unsigned s_drift_rptr;
static intr_handle_t s_prof_intr;

static inline void IRAM_ATTR drain_drift_ring_locked(uint32_t wptr)
{
    volatile uint32_t *mem = c3_rmt_core_mem(3u);
    if (!mem) {
        return;
    }
    while (s_drift_rptr != wptr) {
        uint32_t w = mem[s_drift_rptr];
        uint32_t dt = (w & 0x7FFFu) + ((w >> 16) & 0x7FFFu);
        if (dt > 0u) {
            (void)c3_rmt_drift_observe_ticks(&s_drift, dt);
        }
        s_drift_rptr = (s_drift_rptr + 1u) % C3_RMT_MEM_WORDS_PER_CH;
    }
}

static void IRAM_ATTR rmt_prof_isr(void *arg)
{
    (void)arg;
    const uint32_t mask = RMT_LL_EVENT_RX_MASK(0) | RMT_LL_EVENT_RX_MASK(1) |
                          RMT_LL_EVENT_RX_ERROR(0) | RMT_LL_EVENT_RX_ERROR(1);
    uint32_t status = RMT.int_st.val & mask;
    if (!status) {
        return;
    }
    rmt_ll_clear_interrupt_status(&RMT, status);

    portENTER_CRITICAL_ISR(&s_prof_mux);
    if (status & RMT_LL_EVENT_RX_DONE(0)) {
        rmt_ll_rx_enable(&RMT, 0, false);
        rmt_ll_rx_set_mem_owner(&RMT, 0, RMT_LL_MEM_OWNER_SW);
        uint32_t len = rmt_ll_rx_get_memory_writer_offset(&RMT, 0);
        if (len > C3_RMT_MEM_WORDS_PER_CH) {
            len = C3_RMT_MEM_WORDS_PER_CH;
        }
        volatile uint32_t *mem0 = c3_rmt_core_mem(2u);
        uint32_t buf[C3_RMT_MEM_WORDS_PER_CH];
        if (mem0 && len > 0u) {
            for (uint32_t i = 0u; i < len; ++i) {
                buf[i] = mem0[i];
            }
            c3_rmt_prof_ingest_symbols(&s_prof_stats, buf, len, 12500u);
        }
        rmt_ll_rx_reset_pointer(&RMT, 0);
        rmt_ll_rx_set_mem_owner(&RMT, 0, RMT_LL_MEM_OWNER_HW);
        rmt_ll_rx_enable(&RMT, 0, true);
    }

    if (status & (RMT_LL_EVENT_RX_THRES(1) | RMT_LL_EVENT_RX_DONE(1))) {
        rmt_ll_rx_set_mem_owner(&RMT, 1, RMT_LL_MEM_OWNER_SW);
        uint32_t wptr = rmt_ll_rx_get_memory_writer_offset(&RMT, 1) % C3_RMT_MEM_WORDS_PER_CH;
        drain_drift_ring_locked(wptr);
        if (status & RMT_LL_EVENT_RX_DONE(1)) {
            rmt_ll_rx_enable(&RMT, 1, false);
            rmt_ll_rx_reset_pointer(&RMT, 1);
            s_drift_rptr = 0u;
            rmt_ll_rx_set_mem_owner(&RMT, 1, RMT_LL_MEM_OWNER_HW);
            rmt_ll_rx_enable(&RMT, 1, true);
        } else {
            rmt_ll_rx_set_mem_owner(&RMT, 1, RMT_LL_MEM_OWNER_HW);
        }
    }
    portEXIT_CRITICAL_ISR(&s_prof_mux);
}

static void setup_loopback_pin(int gpio_num, int out_sig_idx, int in_sig_idx)
{
    gpio_reset_pin((gpio_num_t)gpio_num);
    gpio_set_direction((gpio_num_t)gpio_num, GPIO_MODE_INPUT_OUTPUT);
    esp_rom_gpio_connect_out_signal((uint32_t)gpio_num, (uint32_t)out_sig_idx, false, false);
    esp_rom_gpio_connect_in_signal((uint32_t)gpio_num, (uint32_t)in_sig_idx, false);
}

bool c3_rmt_radio_prof_start(const c3_rmt_radio_config_t *cfg)
{
    if (!cfg || !cfg->iso_interval_us || !cfg->drift_window_intervals ||
        cfg->prof_gpio < 0 || cfg->drift_gpio < 0 || cfg->prof_gpio == cfg->drift_gpio) {
        return false;
    }
    if (s_prof_active) {
        return false;
    }
    if (!c3_rmt_core_acquire()) {
        return false;
    }

    uint32_t drift_div = (cfg->iso_interval_us <= 15000u) ? 40u : 80u;
    uint32_t drift_tick_ps = (uint32_t)(((uint64_t)drift_div * 1000000ULL) / 80ULL);
    if (!c3_rmt_drift_init(&s_drift, cfg->iso_interval_us, drift_tick_ps, cfg->drift_window_intervals)) {
        c3_rmt_core_release();
        return false;
    }
    c3_rmt_prof_stats_reset(&s_prof_stats);
    s_drift_rptr = 0u;
    s_prof_gpio = cfg->prof_gpio;
    s_drift_gpio = cfg->drift_gpio;

    const uint32_t mask = RMT_LL_EVENT_RX_MASK(0) | RMT_LL_EVENT_RX_MASK(1) |
                          RMT_LL_EVENT_RX_ERROR(0) | RMT_LL_EVENT_RX_ERROR(1);
    rmt_ll_enable_interrupt(&RMT, mask, false);
    rmt_ll_rx_enable(&RMT, 0, false);
    rmt_ll_rx_enable(&RMT, 1, false);

    /* RX ch0 (phys ch2): 80 MHz = 12.5 ns/tick burst profiler */
    rmt_ll_rx_set_mem_blocks(&RMT, 0, 1);
    rmt_ll_rx_set_channel_clock_div(&RMT, 0, 1);
    rmt_ll_rx_set_idle_thres(&RMT, 0, 32767);
    rmt_ll_rx_enable_filter(&RMT, 0, false);
    rmt_ll_rx_enable_carrier_demodulation(&RMT, 0, false);
    rmt_ll_rx_enable_wrap(&RMT, 0, false);
    rmt_ll_rx_reset_pointer(&RMT, 0);
    rmt_ll_rx_set_mem_owner(&RMT, 0, RMT_LL_MEM_OWNER_HW);

    /* RX ch1 (phys ch3): wrap-enabled HUS/us interval counter */
    rmt_ll_rx_set_mem_blocks(&RMT, 1, 1);
    rmt_ll_rx_set_channel_clock_div(&RMT, 1, drift_div);
    rmt_ll_rx_set_idle_thres(&RMT, 1, 32767);
    rmt_ll_rx_enable_filter(&RMT, 1, false);
    rmt_ll_rx_enable_carrier_demodulation(&RMT, 1, false);
    rmt_ll_rx_enable_wrap(&RMT, 1, true);
    rmt_ll_rx_set_limit(&RMT, 1, 8u);
    rmt_ll_rx_reset_pointer(&RMT, 1);
    rmt_ll_rx_set_mem_owner(&RMT, 1, RMT_LL_MEM_OWNER_HW);
    rmt_ll_rx_reset_channels_clock_div(&RMT, 0x3u);

    setup_loopback_pin(cfg->prof_gpio, cfg->prof_sig_idx, RMT_SIG_IN0_IDX);
    setup_loopback_pin(cfg->drift_gpio, cfg->drift_sig_idx, RMT_SIG_IN1_IDX);

#if defined(C3_CIS_RE_IRQ_PRIORITY_SHAPING) && C3_CIS_RE_IRQ_PRIORITY_SHAPING
    int prio_flag = ESP_INTR_FLAG_LEVEL3;
#else
    int prio_flag = ESP_INTR_FLAG_LOWMED;
#endif
    int intr_flags = ESP_INTR_FLAG_SHARED | ESP_INTR_FLAG_IRAM | prio_flag;
    if (esp_intr_alloc_intrstatus(ETS_RMT_INTR_SOURCE, intr_flags,
                                  (uint32_t)(uintptr_t)rmt_ll_get_interrupt_status_reg(&RMT),
                                  mask, rmt_prof_isr, NULL, &s_prof_intr) != ESP_OK) {
        c3_rmt_core_release();
        return false;
    }

    rmt_ll_clear_interrupt_status(&RMT, mask);
    rmt_ll_enable_interrupt(&RMT, RMT_LL_EVENT_RX_DONE(0) | RMT_LL_EVENT_RX_MASK(1), true);
    rmt_ll_rx_enable(&RMT, 0, true);
    rmt_ll_rx_enable(&RMT, 1, true);
    s_prof_active = true;
    return true;
}

void c3_rmt_radio_prof_stop(void)
{
    if (!s_prof_active) {
        return;
    }
    const uint32_t mask = RMT_LL_EVENT_RX_MASK(0) | RMT_LL_EVENT_RX_MASK(1) |
                          RMT_LL_EVENT_RX_ERROR(0) | RMT_LL_EVENT_RX_ERROR(1);
    rmt_ll_enable_interrupt(&RMT, mask, false);
    rmt_ll_rx_enable(&RMT, 0, false);
    rmt_ll_rx_enable(&RMT, 1, false);
    rmt_ll_clear_interrupt_status(&RMT, mask);
    if (s_prof_intr) {
        esp_intr_free(s_prof_intr);
        s_prof_intr = NULL;
    }
    if (s_prof_gpio >= 0) {
        gpio_reset_pin((gpio_num_t)s_prof_gpio);
        s_prof_gpio = -1;
    }
    if (s_drift_gpio >= 0) {
        gpio_reset_pin((gpio_num_t)s_drift_gpio);
        s_drift_gpio = -1;
    }
    s_prof_active = false;
    c3_rmt_core_release();
}

bool c3_rmt_radio_prof_get_ppm(int32_t *out_ppm)
{
    if (!out_ppm) {
        return false;
    }
    portENTER_CRITICAL(&s_prof_mux);
    bool ok = c3_rmt_drift_get_ppm(&s_drift, out_ppm);
    portEXIT_CRITICAL(&s_prof_mux);
    return ok;
}

void c3_rmt_radio_prof_get_stats(c3_rmt_radio_prof_stats_t *prof_out,
                                 c3_rmt_drift_t *drift_out)
{
    portENTER_CRITICAL(&s_prof_mux);
    if (prof_out) {
        *prof_out = s_prof_stats;
    }
    if (drift_out) {
        *drift_out = s_drift;
    }
    portEXIT_CRITICAL(&s_prof_mux);
}
#else
bool c3_rmt_radio_prof_start(const c3_rmt_radio_config_t *cfg)
{
    (void)cfg;
    return false;
}
void c3_rmt_radio_prof_stop(void) {}
bool c3_rmt_radio_prof_get_ppm(int32_t *out_ppm)
{
    (void)out_ppm;
    return false;
}
void c3_rmt_radio_prof_get_stats(c3_rmt_radio_prof_stats_t *prof_out,
                                 c3_rmt_drift_t *drift_out)
{
    if (prof_out) {
        memset(prof_out, 0, sizeof(*prof_out));
    }
    if (drift_out) {
        memset(drift_out, 0, sizeof(*drift_out));
    }
}
#endif
