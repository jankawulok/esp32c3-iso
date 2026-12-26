#include "c3_bis_pcm_output.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <string.h>
#include <stdbool.h>
#ifndef C3_CIS_RE_I2S_PRESENTATION_START
#define C3_CIS_RE_I2S_PRESENTATION_START 0
#endif
#ifndef C3_CIS_RE_I2S_START_RATE_PPM
#define C3_CIS_RE_I2S_START_RATE_PPM 0
#endif
#ifndef C3_CIS_RE_I2S_AUTO_RATE
#define C3_CIS_RE_I2S_AUTO_RATE 0
#endif
#ifndef C3_CIS_RE_I2S_FRACTIONAL
#define C3_CIS_RE_I2S_FRACTIONAL 0
#endif
#ifndef C3_CIS_RE_I2S_STREAM_FRACTIONAL
#define C3_CIS_RE_I2S_STREAM_FRACTIONAL 0
#endif
#ifndef C3_CIS_RE_ACL_STREAM_SECONDS
#define C3_CIS_RE_ACL_STREAM_SECONDS 20
#endif
#ifndef C3_CIS_RE_LEAN_BUILD
#define C3_CIS_RE_LEAN_BUILD 0
#endif
#if C3_CIS_RE_I2S_AUTO_RATE || C3_CIS_RE_I2S_STREAM_FRACTIONAL
#include "c3_bis_i2s_fractional.h"
#ifdef ESP_PLATFORM
#include "hal/i2s_ll.h"
#endif
#endif
#if C3_CIS_RE_I2S_PRESENTATION_START && defined(ESP_PLATFORM)
#include "hal/i2s_ll.h"
#include "driver/gptimer.h"
#endif
#if C3_CIS_RE_I2S_AUTO_RATE
#include "c3_bis_rate_feedback.h"
#include "hal/i2s_hal.h"
#endif
#if C3_CIS_RE_I2S_PRESENTATION_START
#include "c3_bis_playout_model.h"
#include "c3_bt_probe.h"
#include "esp_rom_sys.h"
static atomic_bool output_started;
static bool start_preloaded;
static uint64_t refill_wait_until;
static atomic_uint start_skipped,start_untimed;
/* Passive startup epoch: modulo32 microseconds, published before TX enable.
 * First descriptor EOF should be one5ms block after this target. */
static atomic_uint start_target_us32,start_counter;
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
static atomic_bool start_log_pending;
static uint64_t start_log_target,start_log_before,start_log_after;
static unsigned start_log_skip;
#endif
static unsigned silence_debt;
static atomic_uint phase_drops;
static atomic_int phase_last_us,phase_min_us,phase_max_us;
static atomic_uint hw_last_eof_us;
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
static c3_playout_phase_servo_t stream_phase_servo;
static atomic_int stream_ff_ppm;
#endif
#ifdef ESP_PLATFORM
static DRAM_ATTR atomic_bool start_isr_fired;
static DRAM_ATTR uint64_t start_isr_before_us,start_isr_after_us;
#endif
#endif
#if C3_CIS_RE_I2S_WRITE_TRACE
#include "c3_bis_i2s_observer.h"
#include "c3_bis_playout_model.h"
#include "c3_bis_i2s_rate_plan.h"
#include "c3_bt_probe.h"
#include "c3_bis_sdu_queue.h"
#endif
#define FRAMES 480u
#define SLOTS (C3_CIS_RE_LEAN_BUILD ? 4u : 6u)
#define TRACE_SLOTS (C3_CIS_RE_LEAN_BUILD ? 4u : 32u)
#define REFILL_GRACE_US 8000u
/* Measured ESP32-C3 I2S0 TX GDMA EOF lead ahead of DOUT sample boundary at
 * 48 kHz stereo (~2.5 samples = 52 us: serializer + TX AFIFO pipeline). */
#define C3_I2S_TX_EOF_FIFO_LEAD_US 52u
typedef struct {
    uintptr_t buffer;uint32_t bytes,local_us,generation;
#if C3_CIS_RE_I2S_AUTO_RATE
    uint32_t ordinal;
#endif
} dma_observation_t;
static dma_observation_t dma_trace[TRACE_SLOTS];
static atomic_uint trace_head,trace_tail,trace_drops,session_generation;
static c3_bis_pcm_tag_t pcm_tags[SLOTS];
static c3_bis_pcm_timeline_t timeline;
static atomic_uint timed_frames,plc_frames,tag_rejects,write_failures;
static atomic_uint observed_eofs,unknown_eofs,queue_wait_max_us;
static uintptr_t observed_buffers[8];
static unsigned observed_buffer_count;
static uint32_t buffer_last_us[8];
static atomic_uint cycle_min_us,cycle_max_us;
static atomic_uint candidate_eofs,observer_fault;
#if C3_CIS_RE_I2S_AUTO_RATE
static c3_bis_rate_feedback_t rate_feedback;
static c3_bis_pcm_tag_t rate_reference;
static uint64_t rate_origin_sample;
static uint32_t rate_eof,rate_origin_hz,rate_source_hz;
static atomic_uint rate_windows,rate_samples,rate_errors,rate_fault,rate_actual_hz,rate_updates,rate_reason,rate_noops;
static atomic_int rate_last_error;
static atomic_int rate_command_ppm,rate_slope;
static atomic_uint rate_center_windows,rate_measured_windows;
static atomic_int rate_measured_ppm;
static uint32_t rate_measure_time,rate_measure_ordinal;
static void rate_observe(const dma_observation_t *);
#endif
#if C3_CIS_RE_I2S_WRITE_TRACE
static c3_playout_clock_map_t output_clock;
#if C3_CIS_RE_I2S_AUTO_RATE
static c3_playout_clock_map_t rate_clock;
#endif
static c3_playout_shadow_t output_shadow;
static uint64_t clock_last_observation_us;
static unsigned output_rate;
static atomic_uint map_accepted,map_rejected,phase_candidates,phase_rejected,shadow_updates;
static atomic_int candidate_min_us,candidate_max_us,shadow_ppm,map_rate_ppm;
static void sample_clock(void)
{
    uint64_t before=(uint64_t)esp_timer_get_time();
#if !C3_CIS_RE_I2S_AUTO_RATE
    if(before-clock_last_observation_us<1000000u)return;
#endif
    uint32_t coarse,fine;c3_bt_probe_time_read(&coarse,&fine);
    uint64_t after=(uint64_t)esp_timer_get_time();
    if(coarse>=0x10000000u || fine>=625u || after<before || after-before>50u) {
        atomic_fetch_add(&map_rejected,1);return;
    }
    uint64_t raw=(uint64_t)coarse*625u+fine;
    if(before-clock_last_observation_us>=1000000u) {
        clock_last_observation_us=before;
        if(!c3_playout_clock_observe(&output_clock,raw,before,after)) {
            atomic_fetch_add(&map_rejected,1);return;
        }
        atomic_fetch_add(&map_accepted,1);
        if(output_clock.ready) {
            int64_t error=(int64_t)(output_clock.span_us*2)-(int64_t)output_clock.span_hus;
            atomic_store(&map_rate_ppm,(int32_t)(error*1000000/(int64_t)output_clock.span_hus));
        }
    }
#if C3_CIS_RE_I2S_AUTO_RATE
    /* Fresh task-side anchor, same independently fitted slope. The conservative
     * extrapolation bound must not age a full second between feedback samples. */
    uint64_t predicted;uint32_t bound;
    uint64_t mid=before+(after-before)/2;
    if(output_clock.ready && c3_playout_clock_project(&output_clock,raw,&predicted,&bound) &&
       (mid>=predicted?mid-predicted:predicted-mid)<=100u) {
        rate_clock=output_clock;rate_clock.raw_hus=raw;rate_clock.local_us=mid;
    }
#endif
}
static void candidate_completion(const c3_bis_i2s_completion_t *c,void *unused)
{
    (void)unused;
    uint64_t end=c->block_first_sample+c->samples;
    if(end<c->block_first_sample || end<c->frame.first_sample ||
       end-c->frame.first_sample>960u || !output_rate) {
        atomic_fetch_add(&phase_rejected,1);return;
    }
    uint64_t offset=(end-c->frame.first_sample)*2000000u/output_rate;
    if(c->frame.presentation_hus>=C3_BIS_SDU_CLOCK_WRAP) {
        atomic_fetch_add(&phase_rejected,1);return;
    }
    uint64_t target=(c->frame.presentation_hus+offset)%C3_BIS_SDU_CLOCK_WRAP;
    int32_t error;uint32_t uncertainty;
    uint64_t now=(uint64_t)esp_timer_get_time();
    if(!c3_playout_candidate_error(&output_clock,c->generation,target,c->local_us,now,&error,&uncertainty)) {
        atomic_fetch_add(&phase_rejected,1);return;
    }
    if(error<atomic_load(&candidate_min_us))atomic_store(&candidate_min_us,error);
    if(error>atomic_load(&candidate_max_us))atomic_store(&candidate_max_us,error);
    atomic_fetch_add(&phase_candidates,1);
    /* Copy-before-EOF is not a proven copy-before-DMA-read-start guarantee.
     * Keep real measurements OUT of shadow control until this is qualified. */
    const bool dma_read_start_qualified=false;
    int32_t command;
    if(c3_playout_shadow_observe(&output_shadow,c->generation,now,error,uncertainty,
        dma_read_start_qualified && !c->frame.plc,&command)) {
        atomic_store(&shadow_ppm,command);atomic_fetch_add(&shadow_updates,1);
    }
}
#endif
/* A lean player needs DMA observations only when feedback or tracing consumes them. */
#if C3_CIS_RE_LEAN_BUILD && !C3_CIS_RE_I2S_AUTO_RATE && !C3_CIS_RE_I2S_WRITE_TRACE && !C3_CIS_RE_I2S_PRESENTATION_START
#define OBSERVE_DMA 0
#else
#define OBSERVE_DMA 1
#endif

static void observe_drain(void)
{
    if (!OBSERVE_DMA) return;
#if C3_CIS_RE_I2S_WRITE_TRACE
    sample_clock();
    atomic_store(&candidate_eofs,c3_bis_i2s_observer_drain());
    atomic_store(&observer_fault,c3_bis_i2s_observer_faulted());
#endif
    unsigned t=atomic_load_explicit(&trace_tail,memory_order_relaxed);
    unsigned h=atomic_load_explicit(&trace_head,memory_order_acquire);
    while(t!=h) {
        dma_observation_t r=dma_trace[t%TRACE_SLOTS];
        if(r.generation!=atomic_load(&session_generation) || !r.buffer || !r.bytes || r.bytes%4u)
            atomic_fetch_add(&unknown_eofs,1);
        else {
            unsigned i=0;while(i<observed_buffer_count && observed_buffers[i]!=r.buffer)++i;
            if(i==observed_buffer_count && i<8u) {
                observed_buffers[observed_buffer_count++]=r.buffer;
            } else if(i<8u) {
                uint32_t delta=r.local_us-buffer_last_us[i];
                if(delta && delta<1000000u) {
                    if(delta<atomic_load(&cycle_min_us))atomic_store(&cycle_min_us,delta);
                    if(delta>atomic_load(&cycle_max_us))atomic_store(&cycle_max_us,delta);
                } else atomic_fetch_add(&unknown_eofs,1);
            }
            if(i<8u)buffer_last_us[i]=r.local_us;
            if(i>=8u)atomic_fetch_add(&unknown_eofs,1);
            atomic_fetch_add(&observed_eofs,1);
        }
#if C3_CIS_RE_I2S_AUTO_RATE
        rate_observe(&r);
#endif
        ++t;
    }
    atomic_store_explicit(&trace_tail,t,memory_order_release);
}
static int16_t ring[SLOTS][FRAMES*2];
static const int16_t silence[FRAMES*2];
static atomic_uint head,tail,drops,underruns,dma_ovf,errors;
static atomic_uint hw_eof_min_us,hw_eof_max_us,hw_eof_late,hw_zero_drop[2];
static uint32_t hw_eof_prev_us;
static uint8_t hw_prev_nonzero[2];
static unsigned health_underruns,health_dma_ovf,health_eof_late,health_zero_drop[2],health_drops,health_errors,health_obs_fault,health_rate_fault;
static atomic_uint pushed,consumed,depth_sum,depth_samples,depth_max;
static atomic_uint dma_blocks,dma_bytes,dma_first_us,dma_last_us;
static atomic_uint first_silence_us,first_silence_blocks,first_silence_consumed;
static atomic_uint pcm_peak_lr[2],pcm_clipped_lr[2],pcm_nonzero_lr[2];
static atomic_bool active,parked=true;
static atomic_bool discard_for_reanchor;
/* Producer-owned while writer is parked. Retained after failed restart. */
static bool reanchor_pending,reanchor_failed;
static i2s_chan_handle_t output;
static TaskHandle_t task;
static StaticTask_t tcb;
static StackType_t stack[2048];
static unsigned channels,frames;
#if (C3_CIS_RE_I2S_AUTO_RATE || C3_CIS_RE_I2S_STREAM_FRACTIONAL) && defined(ESP_PLATFORM)
static c3_i2s_fractional_t fractional;
static c3_i2s_fractional_observation_t IRAM_ATTR fraction_observe(void)
{
    i2s_dev_t *hw=I2S_LL_GET_HW(I2S_NUM_0);
    return (c3_i2s_fractional_observation_t){.control=hw->tx_clkm_conf.val,
        .format=hw->tx_conf1.val,.fraction=hw->tx_clkm_div_conf.val,
        .source_select=hw->tx_clkm_conf.tx_clk_sel,.integer=hw->tx_clkm_conf.tx_clkm_div_num,
        .rx_running=hw->rx_conf.rx_start,.rx_mclk=hw->rx_clkm_conf.mclk_sel,
        .tx_clock_active=hw->tx_clkm_conf.tx_clk_active,.tx_running=hw->tx_conf.tx_start};
}
#if (C3_CIS_RE_I2S_AUTO_RATE && C3_CIS_RE_I2S_FRACTIONAL) || C3_CIS_RE_I2S_STREAM_FRACTIONAL
static portMUX_TYPE fractional_mux=portMUX_INITIALIZER_UNLOCKED;
static atomic_uint fractional_steps,fractional_writes,fractional_critical_max_us;
#if C3_CIS_RE_I2S_FRACTIONAL
static atomic_uint fractional_plan_max_us;
#endif
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL
static atomic_int stream_frac_ppm;
static atomic_uint stream_frac_updates,stream_frac_fault;
static bool apply_stream_frac_ppm(int32_t ppm)
{
    if(ppm< -100 || ppm>100)return false;
    if(ppm==atomic_load(&stream_frac_ppm))return true;
    portENTER_CRITICAL(&fractional_mux);
    bool ok=c3_i2s_fractional_target(&fractional,ppm);
    portEXIT_CRITICAL(&fractional_mux);
    if(!ok){atomic_store(&stream_frac_fault,1u);return false;}
    atomic_store(&stream_frac_ppm,ppm);
    atomic_fetch_add(&stream_frac_updates,1u);
    return true;
}
#endif
static void IRAM_ATTR fraction_step_mode(bool check_rate_feedback)
{
    if(!atomic_load(&active))return;
    if(check_rate_feedback) {
#if C3_CIS_RE_I2S_AUTO_RATE
        if(!atomic_load(&output_started) || rate_feedback.faulted)return;
        if(atomic_load(&trace_drops) || atomic_load(&drops) || atomic_load(&underruns) || atomic_load(&write_failures)) {
            rate_feedback.faulted=true;atomic_store(&rate_fault,1);atomic_store(&rate_reason,7);return;
        }
#endif
    } else {
        if(atomic_load(&write_failures) || fractional.fault)return;
    }
    uint32_t word=0;bool write=false;
    portENTER_CRITICAL(&fractional_mux);
    uint32_t critical_before=(uint32_t)esp_timer_get_time();
    c3_i2s_fractional_observation_t observed=fraction_observe();
    bool ok=c3_i2s_fractional_step(&fractional,&observed,&word,&write);
    if(ok && write) {
        /* Single C3 fractional word only. Integer/source/DMA never changed. */
        I2S_LL_GET_HW(I2S_NUM_0)->tx_clkm_div_conf.val=word;
        observed=fraction_observe();
        ok=observed.fraction==word && observed.control==fractional.control &&
            observed.format==fractional.format && !observed.rx_running && !observed.rx_mclk && observed.tx_clock_active && observed.tx_running;
    }
    uint32_t critical_us=(uint32_t)esp_timer_get_time()-critical_before;
    portEXIT_CRITICAL(&fractional_mux);
    if(critical_us>atomic_load(&fractional_critical_max_us))atomic_store(&fractional_critical_max_us,critical_us);
    if(!ok) {
        fractional.fault=true;
        if(check_rate_feedback) {
#if C3_CIS_RE_I2S_AUTO_RATE
            rate_feedback.faulted=true;atomic_store(&rate_fault,1);atomic_store(&rate_reason,8);
#endif
        } else {
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL
            atomic_store(&stream_frac_fault,1u);
#endif
        }
        return;
    }
    atomic_store(&fractional_steps,fractional.steps);atomic_store(&fractional_writes,fractional.writes);
}
#endif
#endif
#if C3_CIS_RE_I2S_AUTO_RATE
static bool rate_apply(int32_t ppm)
{
    if(!rate_origin_hz || ppm< -100 || ppm>100) {
        rate_feedback.faulted=true;atomic_fetch_add(&rate_errors,1);return false;
    }
    if(ppm==atomic_load(&rate_command_ppm))return true;
#if C3_CIS_RE_I2S_FRACTIONAL && defined(ESP_PLATFORM)
    uint32_t plan_before=(uint32_t)esp_timer_get_time();
    if(!c3_i2s_fractional_target(&fractional,ppm)) {
        rate_feedback.faulted=true;atomic_fetch_add(&rate_errors,1);return false;
    }
    uint32_t plan_us=(uint32_t)esp_timer_get_time()-plan_before;
    if(plan_us>atomic_load(&fractional_plan_max_us))atomic_store(&fractional_plan_max_us,plan_us);
    atomic_store(&rate_command_ppm,ppm);
    /* Mean target, not a driver-reported instantaneous clock frequency. */
    atomic_store(&rate_actual_hz,(uint32_t)((int64_t)rate_origin_hz+(int64_t)rate_origin_hz*ppm/1000000));
    atomic_fetch_add(&rate_updates,1);return true;
#else
    int64_t scaled=(int64_t)rate_origin_hz*ppm;
    int32_t delta=(int32_t)((scaled+(scaled>=0?500000:-500000))/1000000);
    int32_t bound=(int32_t)((rate_origin_hz+9999u)/10000u);
    i2s_tuning_config_t cfg={.tune_mode=I2S_TUNING_MODE_SET,
        .tune_mclk_val=rate_origin_hz+delta,.min_delta_mclk=-bound,.max_delta_mclk=bound};
    /* Same pinned HAL calculator used by the public driver, arithmetic only.
     * Avoid rewriting a live divider when rounding produces the current rate. */
    hal_utils_clk_div_t div={0};
    i2s_hal_calc_mclk_precise_division(rate_source_hz,cfg.tune_mclk_val,&div);
    if(div.integer<2u || !div.denominator || div.numerator>=div.denominator) {
        rate_feedback.faulted=true;atomic_fetch_add(&rate_errors,1);return false;
    }
    uint32_t predicted=(uint32_t)((uint64_t)rate_source_hz*div.denominator/
        ((uint64_t)div.integer*div.denominator+div.numerator));
    if(predicted==atomic_load(&rate_actual_hz)) {
        atomic_store(&rate_command_ppm,ppm);atomic_fetch_add(&rate_noops,1);return true;
    }
    i2s_tuning_info_t info={0};
    if(i2s_channel_tune_rate(output,&cfg,&info)!=ESP_OK) {
        atomic_fetch_add(&rate_errors,1);rate_feedback.faulted=true;return false;
    }
    atomic_store(&rate_command_ppm,ppm);atomic_store(&rate_actual_hz,(unsigned)info.curr_mclk_hz);
    atomic_fetch_add(&rate_updates,1);return true;
#endif
}
static void rate_observe(const dma_observation_t *r)
{
    if(!atomic_load(&active) || !atomic_load(&output_started) || rate_feedback.faulted)return;
    if(!r->buffer || r->generation!=rate_feedback.generation || r->bytes!=960u ||
       r->ordinal!=rate_eof+1u || atomic_load(&trace_drops) || atomic_load(&drops) ||
       atomic_load(&underruns) || atomic_load(&write_failures)) {
        rate_feedback.faulted=true;atomic_store(&rate_fault,1);atomic_store(&rate_reason,7);return;
    }
    rate_eof=r->ordinal;
    if(!rate_measure_ordinal){rate_measure_ordinal=r->ordinal;rate_measure_time=r->local_us;}
    uint32_t measured_span=r->local_us-rate_measure_time;
    if(measured_span>=15000000u) {
        uint64_t nominal_span=(uint64_t)(r->ordinal-rate_measure_ordinal)*5000u;
        if(measured_span<=20000000u) {
            int64_t measured=((int64_t)nominal_span-measured_span)*1000000/(int64_t)measured_span;
            if(measured>=-1000 && measured<=1000){atomic_store(&rate_measured_ppm,(int32_t)measured);atomic_fetch_add(&rate_measured_windows,1);}
        }
        rate_measure_ordinal=r->ordinal;rate_measure_time=r->local_us;
    }
    uint64_t target,now=(uint64_t)esp_timer_get_time();int32_t error,command;uint32_t uncertainty;
    if(!c3_bis_rate_physical_target(&rate_reference,r->generation,rate_origin_sample,r->ordinal,&target) ||
       !c3_playout_candidate_error(&rate_clock,r->generation,target,r->local_us,now,&error,&uncertainty))return;
    uint32_t age=(uint32_t)now-r->local_us;
    if(now<age)return;
    atomic_store(&rate_last_error,error);
    atomic_fetch_add(&rate_samples,1);
    if(c3_bis_rate_feedback_sample(&rate_feedback,r->generation,now-age,error,uncertainty,true,&command))
        (void)rate_apply(command);
    atomic_store(&rate_center_windows,rate_feedback.center.windows);atomic_store(&rate_slope,rate_feedback.center.slope_ppm);
    atomic_store(&rate_windows,rate_feedback.windows);
    atomic_store(&rate_fault,rate_feedback.faulted);
    atomic_store(&rate_reason,rate_feedback.fault_reason);
}
#endif
/* Driver TX-complete observation only: no logging/allocation/clock changes.
 * 32-bit microseconds wrap; not a calibrated DAC presentation timestamp. */
static void IRAM_ATTR hw_sniff_eof(const i2s_event_data_t *event,uint32_t now)
{
    uint32_t prev=hw_eof_prev_us;
    hw_eof_prev_us=now?now:1u;
    if(prev) {
        uint32_t dt=now-prev;
        unsigned mn=atomic_load_explicit(&hw_eof_min_us,memory_order_relaxed);
        if(dt<mn)atomic_store_explicit(&hw_eof_min_us,dt,memory_order_relaxed);
        unsigned mx=atomic_load_explicit(&hw_eof_max_us,memory_order_relaxed);
        if(dt>mx)atomic_store_explicit(&hw_eof_max_us,dt,memory_order_relaxed);
        if(dt<3000u || dt>7000u)
            atomic_fetch_add_explicit(&hw_eof_late,1u,memory_order_relaxed);
    }
    if(event && event->dma_buf && event->size>=4u) {
        const int16_t *s=(const int16_t *)event->dma_buf;
        unsigned n=(unsigned)(event->size/4u);
        uint32_t nz0=0u,nz1=0u;
        for(unsigned i=0u;i<n;++i) {
            nz0|=(uint16_t)s[2u*i];
            nz1|=(uint16_t)s[2u*i+1u];
        }
        uint32_t nz[2]={nz0,nz1};
        for(unsigned ch=0u;ch<2u;++ch) {
            uint8_t cur=(nz[ch]!=0u)?1u:0u;
            if(hw_prev_nonzero[ch] && !cur)
                atomic_fetch_add_explicit(&hw_zero_drop[ch],1u,memory_order_relaxed);
            hw_prev_nonzero[ch]=cur;
        }
    }
}
static bool IRAM_ATTR sent(i2s_chan_handle_t channel,i2s_event_data_t *event,void *context)
{
    (void)channel;(void)context;
    uint32_t now=(uint32_t)esp_timer_get_time();
#if C3_CIS_RE_I2S_PRESENTATION_START
    atomic_store_explicit(&hw_last_eof_us,now,memory_order_relaxed);
#endif
    hw_sniff_eof(event,now);
    if(!OBSERVE_DMA)return false;
    unsigned ordinal=atomic_fetch_add_explicit(&dma_blocks,1,memory_order_relaxed)+1u;
    if(ordinal==1u)
        atomic_store_explicit(&dma_first_us,now,memory_order_relaxed);
    atomic_fetch_add_explicit(&dma_bytes,(unsigned)event->size,memory_order_relaxed);
    atomic_store_explicit(&dma_last_us,now,memory_order_relaxed);
#if C3_CIS_RE_I2S_WRITE_TRACE
    c3_bis_i2s_observer_eof(event->dma_buf,event->size,now);
#endif

    unsigned h=atomic_load_explicit(&trace_head,memory_order_relaxed);
    unsigned t=atomic_load_explicit(&trace_tail,memory_order_acquire);
    if(h-t<TRACE_SLOTS) {
        dma_trace[h%TRACE_SLOTS]=(dma_observation_t){.buffer=(uintptr_t)event->dma_buf,
            .bytes=(uint32_t)event->size,.local_us=now,.generation=atomic_load(&session_generation)
#if C3_CIS_RE_I2S_AUTO_RATE
            ,.ordinal=ordinal
#endif
        };
        atomic_store_explicit(&trace_head,h+1,memory_order_release);
    } else atomic_fetch_add_explicit(&trace_drops,1,memory_order_relaxed);
    return false;
}
static bool IRAM_ATTR send_q_ovf(i2s_chan_handle_t channel,i2s_event_data_t *event,void *context)
{
    (void)channel;(void)event;(void)context;
    atomic_fetch_add_explicit(&dma_ovf,1u,memory_order_relaxed);
    return false;
}
#if C3_CIS_RE_I2S_PRESENTATION_START
#ifdef ESP_PLATFORM
/* One-shot IRAM gptimer ISR: triggers I2S TX start at exact presentation
 * target without task preemption and below BLE/Flat-RT ISR priority (prio 3). */
static bool IRAM_ATTR presentation_start_alarm_cb(gptimer_handle_t timer,
    const gptimer_alarm_event_data_t *edata,void *user_ctx)
{
    (void)timer;(void)edata;(void)user_ctx;
    uint64_t t0=(uint64_t)esp_timer_get_time();
    I2S_LL_GET_HW(I2S_NUM_0)->tx_conf.tx_start=1;
    uint64_t t1=(uint64_t)esp_timer_get_time();
    start_isr_before_us=t0;
    start_isr_after_us=t1;
    atomic_store_explicit(&start_isr_fired,true,memory_order_release);
    BaseType_t woken=pdFALSE;
    if(task)vTaskNotifyGiveFromISR(task,&woken);
    return woken==pdTRUE;
}
static bool presentation_start_hw_timed(uint64_t target,uint64_t *out_before,uint64_t *out_after)
{
    gptimer_handle_t st=NULL;
    gptimer_config_t tcfg={
        .clk_src=GPTIMER_CLK_SRC_DEFAULT,
        .direction=GPTIMER_COUNT_UP,
        .resolution_hz=1000000u,
        .intr_priority=2,
    };
    if(gptimer_new_timer(&tcfg,&st)!=ESP_OK)return false;
    const gptimer_event_callbacks_t cbs={.on_alarm=presentation_start_alarm_cb};
    if(gptimer_register_event_callbacks(st,&cbs,NULL)!=ESP_OK ||
       gptimer_enable(st)!=ESP_OK || gptimer_start(st)!=ESP_OK) {
        (void)gptimer_disable(st);
        (void)gptimer_del_timer(st);
        return false;
    }
    /* Pre-stage I2S + GDMA via stock public i2s_channel_enable() while
     * tx_slave_mod=1 holds BCLK/WS idle so zero samples leak before target.
     * Then pause tx_start=0 and latch master mode so ISR only sets tx_start=1. */
    i2s_dev_t *hw=I2S_LL_GET_HW(I2S_NUM_0);
    atomic_store_explicit(&start_isr_fired,false,memory_order_release);
    hw->tx_conf.tx_slave_mod=1;
    esp_err_t rc=i2s_channel_enable(output);
    if(rc!=ESP_OK) {
        hw->tx_conf.tx_slave_mod=0;
        i2s_ll_tx_update(hw);
        (void)gptimer_stop(st);
        (void)gptimer_disable(st);
        (void)gptimer_del_timer(st);
        reanchor_failed=true;atomic_fetch_add(&errors,1);
        return false;
    }
    hw->tx_conf.tx_start=0;
    hw->tx_conf.tx_slave_mod=0;
    i2s_ll_tx_update(hw);
    /* Bracket esp_timer and gptimer count to compute exact alarm tick. */
    uint64_t t0=(uint64_t)esp_timer_get_time();
    uint64_t cnt=0u;
    esp_err_t crc=gptimer_get_raw_count(st,&cnt);
    uint64_t t1=(uint64_t)esp_timer_get_time();
    uint64_t now_us=t0+(t1-t0)/2u;
    if(crc==ESP_OK && target>now_us+20u) {
        gptimer_alarm_config_t acfg={.alarm_count=cnt+(target-now_us)};
        if(gptimer_set_alarm_action(st,&acfg)==ESP_OK) {
            while(atomic_load_explicit(&active,memory_order_acquire) &&
                  !atomic_load_explicit(&start_isr_fired,memory_order_acquire)) {
                (void)ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1));
            }
        }
    }
    (void)gptimer_set_alarm_action(st,NULL);
    (void)gptimer_stop(st);
    (void)gptimer_disable(st);
    (void)gptimer_del_timer(st);
    if(atomic_load_explicit(&start_isr_fired,memory_order_acquire)) {
        *out_before=start_isr_before_us;
        *out_after=start_isr_after_us;
        return true;
    }
    if(!atomic_load_explicit(&active,memory_order_acquire)) {
        /* Stream stopped while waiting for target; restore driver READY state. */
        (void)i2s_channel_disable(output);
        reanchor_failed=true;
        return false;
    }
    /* Target was already imminent (<= 20 us away) or alarm arm failed: start now. */
    uint64_t b=(uint64_t)esp_timer_get_time();
    hw->tx_conf.tx_start=1;
    uint64_t a=(uint64_t)esp_timer_get_time();
    *out_before=b;
    *out_after=a;
    return true;
}
#endif
/* Output task only. READY-state full-ring preload makes the first frame owned
 * before DMA starts. No active clock/divider writes or private driver access. */
static bool presentation_start(unsigned t,const int16_t *pcm,size_t bytes)
{
    /* A two-frame prerequisite can consume all startup lead at low BASE delay.
     * One full DMA ring may start with the 4.0ms producer runway (beating the
     * 8ms refill grace on Frame 1); consecutive lookahead permits 2.0ms. */
    unsigned available=atomic_load_explicit(&head,memory_order_acquire)-t;
    bool buffered=available>=2u;
    const c3_bis_pcm_tag_t *next=&pcm_tags[(t+1u)%SLOTS];
    if(buffered && (next->generation!=pcm_tags[t%SLOTS].generation ||
       next->first_sample!=pcm_tags[t%SLOTS].first_sample+FRAMES)) {
        atomic_fetch_add(&start_skipped,1);atomic_store_explicit(&tail,t+1u,memory_order_release);return true;
    }
    uint64_t target=(uint64_t)esp_timer_get_time();
    if(pcm_tags[t%SLOTS].timed) {
        uint64_t before=(uint64_t)esp_timer_get_time();
        uint32_t c,f;c3_bt_probe_time_read(&c,&f);
        uint64_t after=(uint64_t)esp_timer_get_time();
        bool valid=!pcm_tags[t%SLOTS].plc && c<0x10000000u && f<625u;
        uint64_t raw=(uint64_t)c*625u+f;
        bool ready=valid && (buffered?c3_playout_start_target_buffered(
            pcm_tags[t%SLOTS].presentation_hus,raw,625ULL<<28,before,after,&target):
            c3_playout_start_target(pcm_tags[t%SLOTS].presentation_hus,raw,
                625ULL<<28,before,after,&target));
        if(!ready) {
            uint64_t lead=(pcm_tags[t%SLOTS].presentation_hus+(625ULL<<28)-raw)%(625ULL<<28);
            if(valid && !buffered && lead>=4000u && lead<=70000u) {
                /* A second frame can still admit the shorter buffered path. */
                vTaskDelay(pdMS_TO_TICKS(1));return true;
            }
            atomic_fetch_add(&start_skipped,1);
            atomic_store_explicit(&tail,t+1,memory_order_release);return true;
        }
    } else atomic_fetch_add(&start_untimed,1);
    size_t loaded=0;
    esp_err_t rc=i2s_channel_preload_data(output,pcm,bytes,&loaded);
    if(rc!=ESP_OK || loaded!=bytes) {
        reanchor_failed=true;atomic_fetch_add(&errors,1);return false;
    }
    start_preloaded=true;
    silence_debt=0u;
    atomic_store(&start_target_us32,(uint32_t)target);
    atomic_store(&start_counter,pcm_tags[t%SLOTS].counter);
#if C3_CIS_RE_I2S_AUTO_RATE
    rate_origin_sample=pcm_tags[t%SLOTS].first_sample;rate_reference=pcm_tags[t%SLOTS];rate_eof=0;
#endif
    atomic_fetch_add(&consumed,1);
    atomic_store_explicit(&tail,t+1,memory_order_release);
    uint64_t before=0u,after=0u;
#ifdef ESP_PLATFORM
    if(!presentation_start_hw_timed(target,&before,&after)) {
        if(reanchor_failed)return false;
        while(atomic_load_explicit(&active,memory_order_acquire) &&
              (before=(uint64_t)esp_timer_get_time())<target) {
            uint64_t remain=target-before;
            if(remain>2500u)vTaskDelay(pdMS_TO_TICKS(1));
            else esp_rom_delay_us((uint32_t)(remain>100u?100u:remain));
        }
        if(!atomic_load(&active)) { reanchor_failed=true;return false; }
        before=(uint64_t)esp_timer_get_time();
        rc=i2s_channel_enable(output);
        after=(uint64_t)esp_timer_get_time();
        if(rc!=ESP_OK) { reanchor_failed=true;atomic_fetch_add(&errors,1);return false; }
    }
#else
    while(atomic_load_explicit(&active,memory_order_acquire) &&
          (before=(uint64_t)esp_timer_get_time())<target) {
        uint64_t remain=target-before;
        if(remain>2500u)vTaskDelay(pdMS_TO_TICKS(1));
        else esp_rom_delay_us((uint32_t)(remain>100u?100u:remain));
    }
    if(!atomic_load(&active)) { reanchor_failed=true;return false; }
    before=(uint64_t)esp_timer_get_time();
    rc=i2s_channel_enable(output);
    after=(uint64_t)esp_timer_get_time();
    if(rc!=ESP_OK) { reanchor_failed=true;atomic_fetch_add(&errors,1);return false; }
#endif
    atomic_store(&output_started,true);
    /* The full10ms ring is preloaded. At startup a single-frame producer can
     * legitimately supply lookahead after4ms; allow8ms before admitting silence,
     * still leaving2ms before this ring's first descriptor is needed again. */
    refill_wait_until=after+REFILL_GRACE_US;
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
    start_log_target=target;
    start_log_before=before;
    start_log_after=after;
    start_log_skip=atomic_load(&start_skipped);
    atomic_store_explicit(&start_log_pending,true,memory_order_release);
#else
    ESP_LOGI("bis_i2s","presentation_start target_us=%llu enable_before_us=%llu enable_after_us=%llu skipped=%u untimed=%u (not DAC phase)",
        (unsigned long long)target,(unsigned long long)before,(unsigned long long)after,
        atomic_load(&start_skipped),atomic_load(&start_untimed));
#endif
    return true;
}
#endif
static void writer(void *unused)
{
    (void)unused;
    for (;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        for (;;) {
            observe_drain();
            unsigned t=atomic_load_explicit(&tail,memory_order_relaxed);
            unsigned h=atomic_load_explicit(&head,memory_order_acquire);
            bool running=atomic_load_explicit(&active,memory_order_acquire);
            if(atomic_load_explicit(&discard_for_reanchor,memory_order_acquire)) {
                atomic_store_explicit(&tail,h,memory_order_release);
                break;
            }
            if (!running && t==h) break;
#if !C3_CIS_RE_I2S_PRESENTATION_START
            if(running && t==h && atomic_load(&consumed)>0u) {
                for(unsigned w=0u;w<16u && atomic_load_explicit(&active,memory_order_acquire) &&
                    !atomic_load_explicit(&discard_for_reanchor,memory_order_acquire);++w) {
                    vTaskDelay(pdMS_TO_TICKS(1));
                    h=atomic_load_explicit(&head,memory_order_acquire);
                    if(t!=h)break;
                }
                running=atomic_load_explicit(&active,memory_order_acquire);
                if(atomic_load_explicit(&discard_for_reanchor,memory_order_acquire)) {
                    atomic_store_explicit(&tail,h,memory_order_release);
                    break;
                }
                if(!running && t==h)break;
            }
#endif
            const int16_t *pcm=t!=h ? ring[t%SLOTS] : silence;
#if C3_CIS_RE_I2S_PRESENTATION_START
            if(!atomic_load(&output_started)) {
                if(!running || t==h)break;
                if(!presentation_start(t,pcm,frames*4u)) {
                    atomic_store(&active,false);break;
                }
                continue;
            }
            if(running && silence_debt>0u && t!=h) {
                while(silence_debt>0u && t!=h) {
                    atomic_fetch_add(&consumed,1);
                    atomic_store_explicit(&tail,++t,memory_order_release);
                    atomic_fetch_add(&phase_drops,1);
                    --silence_debt;
                }
                if(t==h)continue;
                pcm=ring[t%SLOTS];
            }
            /* A full10ms frame is already in DMA after each successful write.
             * Yield up to8ms, retaining2ms before the next ring reuse. A4ms
             * cutoff inserted silence while DMA still held6ms of real audio. */
            if(running && t==h && (uint64_t)esp_timer_get_time()<refill_wait_until) {
                vTaskDelay(pdMS_TO_TICKS(1));continue;
            }
            refill_wait_until=0;
#endif
            if (t==h && atomic_fetch_add(&underruns,1)==0u) {
                atomic_store(&first_silence_us,(uint32_t)esp_timer_get_time());
                atomic_store(&first_silence_blocks,atomic_load(&dma_blocks));
                atomic_store(&first_silence_consumed,atomic_load(&consumed));
            }
#if C3_CIS_RE_I2S_PRESENTATION_START
            if(t==h)++silence_debt;
#endif
            if(t!=h) {
#if C3_CIS_RE_I2S_AUTO_RATE
                rate_reference=pcm_tags[t%SLOTS];
#endif
                uint32_t wait=(uint32_t)esp_timer_get_time()-pcm_tags[t%SLOTS].enqueue_us;
                if(wait>atomic_load(&queue_wait_max_us))atomic_store(&queue_wait_max_us,wait);
            }
            size_t written=0,bytes=frames*4u;
#if C3_CIS_RE_I2S_WRITE_TRACE
            c3_bis_pcm_tag_t unknown={0};
            c3_bis_i2s_observer_write(pcm,bytes,t!=h?&pcm_tags[t%SLOTS]:&unknown);
#endif
            esp_err_t rc=i2s_channel_write(output,pcm,bytes,&written,30);
#if C3_CIS_RE_I2S_WRITE_TRACE
            c3_bis_i2s_observer_write_end();
#endif
            if (rc!=ESP_OK || written!=bytes) { atomic_fetch_add(&errors,1);atomic_fetch_add(&write_failures,1); }
#if C3_CIS_RE_I2S_PRESENTATION_START
            else {
                refill_wait_until=(uint64_t)esp_timer_get_time()+REFILL_GRACE_US;
                if(t!=h && pcm_tags[t%SLOTS].timed) {
                    uint32_t tb=(uint32_t)esp_timer_get_time();
                    uint32_t pc=0u,pf=0u;c3_bt_probe_time_read(&pc,&pf);
                    uint32_t ta=(uint32_t)esp_timer_get_time();
                    uint32_t eof_us=atomic_load_explicit(&hw_last_eof_us,memory_order_relaxed);
                    if(pc<0x10000000u && pf<625u) {
                        uint64_t now_hus=(uint64_t)pc*625u+pf;
                        uint64_t wrap=625ULL<<28;
                        /* Subtract ISR->task wakeup + memcpy delay and add the
                         * deterministic 52 us TX FIFO/serializer pipeline lead
                         * so err_us reflects DOUT presentation phase directly. */
                        uint32_t t_mid=tb+(ta-tb)/2u;
                        uint32_t wake_us=t_mid-eof_us;
                        if(eof_us!=0u && (ta-tb)<=50u && wake_us<2000u) {
                            now_hus=(now_hus+wrap-2u*(uint64_t)wake_us+2u*(uint64_t)C3_I2S_TX_EOF_FIFO_LEAD_US)%wrap;
                        }
                        uint64_t target_hus=pcm_tags[t%SLOTS].presentation_hus;
                        uint64_t diff_hus=(now_hus+wrap-target_hus)%wrap;
                        int32_t err_us=(diff_hus<wrap/2u)
                            ?(int32_t)(diff_hus/2u)
                            :-(int32_t)((wrap-diff_hus)/2u);
                        atomic_store_explicit(&phase_last_us,err_us,memory_order_relaxed);
                        int prev_min=atomic_load_explicit(&phase_min_us,memory_order_relaxed);
                        if(err_us<prev_min)atomic_store_explicit(&phase_min_us,err_us,memory_order_relaxed);
                        int prev_max=atomic_load_explicit(&phase_max_us,memory_order_relaxed);
                        if(err_us>prev_max)atomic_store_explicit(&phase_max_us,err_us,memory_order_relaxed);
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
                        c3_playout_phase_servo_set_ff(&stream_phase_servo,
                            atomic_load_explicit(&stream_ff_ppm,memory_order_acquire));
                        int32_t servo_ppm=0;
                        if(c3_playout_phase_servo_observe(&stream_phase_servo,err_us,&servo_ppm)) {
                            (void)apply_stream_frac_ppm(servo_ppm);
                        }
#endif
                    }
                }
            }
#endif
#if C3_CIS_RE_I2S_AUTO_RATE && C3_CIS_RE_I2S_FRACTIONAL && defined(ESP_PLATFORM)
            if(rc==ESP_OK && written==bytes)fraction_step_mode(true);
#elif C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
            if(rc==ESP_OK && written==bytes)fraction_step_mode(false);
#endif
            if (t!=h) {
                atomic_fetch_add(&consumed,1);
                atomic_store_explicit(&tail,t+1,memory_order_release);
            }
        }
        atomic_store_explicit(&parked,true,memory_order_release);
    }
}
esp_err_t c3_bis_pcm_output_begin(unsigned rate,unsigned count)
{
    if ((rate!=24000u && rate!=48000u && rate!=16000u && rate!=32000u) ||
        (count!=1u && count!=2u) || reanchor_failed || !atomic_load(&parked) || atomic_load(&active))
        return ESP_ERR_INVALID_STATE;
#if C3_CIS_RE_I2S_PRESENTATION_START
    if(rate!=48000u)return ESP_ERR_INVALID_STATE;
#endif
    esp_err_t rc;
    if (!output) {
        /* MAX98357A I2S gain selection: GAIN_SLOT tied to GND = +12dB.
         * Set the output latch before enabling the GPIO driver. */
        rc=gpio_set_level(GPIO_NUM_4,0);if(rc!=ESP_OK)return rc;
        gpio_config_t gain={.pin_bit_mask=1ULL<<4,.mode=GPIO_MODE_OUTPUT};
        rc=gpio_config(&gain);if(rc!=ESP_OK)return rc;
        i2s_chan_config_t cfg=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
        cfg.dma_desc_num=C3_CIS_RE_I2S_DMA_BUFFERS;cfg.dma_frame_num=240;cfg.auto_clear=true;
#if C3_CIS_RE_IRQ_PRIORITY_SHAPING
        cfg.intr_priority=1;
#endif
        rc=i2s_new_channel(&cfg,&output,NULL);if(rc!=ESP_OK)return rc;
        i2s_std_config_t std={.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(rate),
            .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
            .gpio_cfg={.mclk=I2S_GPIO_UNUSED,.bclk=2,.ws=1,.dout=3,.din=I2S_GPIO_UNUSED}};
        rc=i2s_channel_init_std_mode(output,&std);if(rc!=ESP_OK)return rc;
        i2s_event_callbacks_t callbacks={.on_sent=sent,.on_send_q_ovf=send_q_ovf};
        rc=i2s_channel_register_event_callback(output,&callbacks,NULL);if(rc!=ESP_OK)return rc;
#ifdef ESP_PLATFORM
#define C3_BIS_I2S_TASK_PRIO (configMAX_PRIORITIES - 3)
#else
#define C3_BIS_I2S_TASK_PRIO 7
#endif
        task=xTaskCreateStatic(writer,"bis_i2s",2048,NULL,C3_BIS_I2S_TASK_PRIO,stack,&tcb);
        if(!task)return ESP_ERR_NO_MEM;
    } else {
        i2s_std_clk_config_t clock=I2S_STD_CLK_DEFAULT_CONFIG(rate);
        rc=i2s_channel_reconfig_std_clock(output,&clock);if(rc!=ESP_OK)return rc;
    }
#if C3_CIS_RE_I2S_START_RATE_PPM != 0
    /* Channel is still READY: use only the public API, never a live divider
     * write. Fixed measured calibration, not an adaptive clock-recovery loop. */
    i2s_chan_info_t clock_info={0};
    rc=i2s_channel_get_info(output,&clock_info);
    if(rc!=ESP_OK || !clock_info.mclk_hz || clock_info.mclk_hz>50000000u)return ESP_ERR_INVALID_STATE;
    int64_t scaled=(int64_t)clock_info.mclk_hz*C3_CIS_RE_I2S_START_RATE_PPM;
    int32_t delta=(int32_t)((scaled+(scaled>=0?500000:-500000))/1000000);
    int32_t bound=(int32_t)((clock_info.mclk_hz+9999u)/10000u);
    i2s_tuning_config_t tune={.tune_mode=I2S_TUNING_MODE_SET,
        .tune_mclk_val=clock_info.mclk_hz+delta,.min_delta_mclk=-bound,.max_delta_mclk=bound};
    i2s_tuning_info_t tuned={0};
    rc=i2s_channel_tune_rate(output,&tune,&tuned);
    if(rc!=ESP_OK) { reanchor_failed=true;return rc; }
    ESP_LOGI("bis_i2s","rate_start requested_ppm=%d origin_mclk_hz=%u actual_mclk_hz=%d delta_hz=%d READY_only=1 adaptive=0",
        C3_CIS_RE_I2S_START_RATE_PPM,(unsigned)clock_info.mclk_hz,
        (int)tuned.curr_mclk_hz,(int)tuned.delta_mclk_hz);
#endif
    channels=count;frames=rate/100u;
    uint32_t generation=atomic_load(&session_generation)+1u;if(!generation)generation=1u;
    atomic_store(&session_generation,generation);
#if C3_CIS_RE_I2S_AUTO_RATE
    i2s_chan_info_t rate_info={0};c3_i2s_rate_plan_t rate_plan;
    rc=i2s_channel_get_info(output,&rate_info);
    if(rc!=ESP_OK || !c3_i2s_rate_plan(rate_info.sclk_hz,rate_info.mclk_hz,100,&rate_plan))return ESP_ERR_INVALID_STATE;
    rate_source_hz=rate_info.sclk_hz;rate_origin_hz=rate_info.mclk_hz;rate_eof=0;rate_origin_sample=0;rate_reference=(c3_bis_pcm_tag_t){0};
    (void)c3_bis_rate_feedback_init(&rate_feedback,generation);
    atomic_store(&rate_windows,0);atomic_store(&rate_samples,0);atomic_store(&rate_errors,0);
    atomic_store(&rate_reason,0);atomic_store(&rate_last_error,0);atomic_store(&rate_fault,0);atomic_store(&rate_command_ppm,0);atomic_store(&rate_updates,0);
    atomic_store(&rate_center_windows,0);atomic_store(&rate_slope,0);
    rate_measure_ordinal=rate_measure_time=0;atomic_store(&rate_measured_windows,0);atomic_store(&rate_measured_ppm,0);
    atomic_store(&rate_noops,0);atomic_store(&rate_actual_hz,rate_origin_hz);
#ifdef ESP_PLATFORM
    c3_i2s_fractional_observation_t audit=fraction_observe();
    bool fractional_ok=c3_i2s_fractional_init(&fractional,rate_source_hz,rate_origin_hz,&audit);
    ESP_LOGI("bis_i2s","fractional audit valid=%u source=%u N=%u control=%08x format=%08x fraction=%08x rx=%u mclk_rx=%u active_mode=%u",
        fractional_ok,(unsigned)audit.source_select,(unsigned)audit.integer,
        (unsigned)audit.control,(unsigned)audit.format,(unsigned)audit.fraction,
        audit.rx_running,audit.rx_mclk,(unsigned)C3_CIS_RE_I2S_FRACTIONAL);
#if C3_CIS_RE_I2S_FRACTIONAL
    if(!fractional_ok)return ESP_ERR_INVALID_STATE;
    atomic_store(&fractional_steps,0);atomic_store(&fractional_writes,0);
    atomic_store(&fractional_plan_max_us,0);atomic_store(&fractional_critical_max_us,0);
#endif
#endif
#endif
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
    i2s_chan_info_t stream_rate_info={0};
    if(i2s_channel_get_info(output,&stream_rate_info)!=ESP_OK)return ESP_ERR_INVALID_STATE;
    c3_i2s_fractional_observation_t stream_audit=fraction_observe();
    bool stream_frac_ok=c3_i2s_fractional_init(&fractional,stream_rate_info.sclk_hz,stream_rate_info.mclk_hz,&stream_audit);
    ESP_LOGI("bis_i2s","stream_fractional audit valid=%u source_hz=%u mclk_hz=%u N=%u frac=%08x",
        stream_frac_ok,(unsigned)stream_rate_info.sclk_hz,(unsigned)stream_rate_info.mclk_hz,
        (unsigned)stream_audit.integer,(unsigned)stream_audit.fraction);
    if(!stream_frac_ok)return ESP_ERR_INVALID_STATE;
    atomic_store(&fractional_steps,0);atomic_store(&fractional_writes,0);
    atomic_store(&fractional_critical_max_us,0);
    atomic_store(&stream_frac_ppm,0);atomic_store(&stream_frac_updates,0);atomic_store(&stream_frac_fault,0);
#endif
    timeline=(c3_bis_pcm_timeline_t){.generation=generation};
    atomic_store(&trace_head,0);atomic_store(&trace_tail,0);atomic_store(&trace_drops,0);
    atomic_store(&timed_frames,0);atomic_store(&plc_frames,0);atomic_store(&tag_rejects,0);
    atomic_store(&write_failures,0);atomic_store(&observed_eofs,0);atomic_store(&unknown_eofs,0);
    atomic_store(&queue_wait_max_us,0);observed_buffer_count=0;
    atomic_store(&cycle_min_us,UINT32_MAX);atomic_store(&cycle_max_us,0);
    atomic_store(&candidate_eofs,0);atomic_store(&observer_fault,0);
    for(unsigned i=0;i<2;++i) {
        atomic_store(&pcm_peak_lr[i],0);atomic_store(&pcm_clipped_lr[i],0);atomic_store(&pcm_nonzero_lr[i],0);
    }
#if C3_CIS_RE_I2S_WRITE_TRACE
    output_rate=rate;clock_last_observation_us=0;
    (void)c3_playout_clock_init(&output_clock,generation,C3_BIS_SDU_CLOCK_WRAP);
    output_shadow=(c3_playout_shadow_t){0};
    atomic_store(&map_accepted,0);atomic_store(&map_rejected,0);
    atomic_store(&phase_candidates,0);atomic_store(&phase_rejected,0);atomic_store(&shadow_updates,0);
    atomic_store(&candidate_min_us,INT32_MAX);atomic_store(&candidate_max_us,INT32_MIN);
    atomic_store(&shadow_ppm,0);atomic_store(&map_rate_ppm,0);
    c3_bis_i2s_observer_init(output,generation,C3_CIS_RE_I2S_DMA_BUFFERS,240);
    c3_bis_i2s_observer_bind(candidate_completion,NULL);
    i2s_chan_info_t info={0};
    if(i2s_channel_get_info(output,&info)==ESP_OK) {
        c3_i2s_rate_plan_t planned;
        bool rate_supported=c3_i2s_rate_plan(info.sclk_hz,info.mclk_hz,0,&planned);
        ESP_LOGI("bis_i2s","rate_plan read_only source_hz=%u nominal_mclk_hz=%u supported=%u integer=%u zero_ppb_bracket=%d/%d actuator=OFF",
            (unsigned)info.sclk_hz,(unsigned)info.mclk_hz,rate_supported,
            rate_supported?planned.low.integer:0u,rate_supported?planned.low.actual_ppb:0,
            rate_supported?planned.high.actual_ppb:0);
    }
#endif
    atomic_store(&head,0);atomic_store(&tail,0);
    atomic_store(&drops,0);atomic_store(&errors,0);atomic_store(&underruns,0);atomic_store(&dma_ovf,0);
    atomic_store(&hw_eof_min_us,UINT32_MAX);atomic_store(&hw_eof_max_us,0);atomic_store(&hw_eof_late,0);
    atomic_store(&hw_zero_drop[0],0);atomic_store(&hw_zero_drop[1],0);
    hw_eof_prev_us=0;hw_prev_nonzero[0]=hw_prev_nonzero[1]=0;
    health_underruns=health_dma_ovf=health_eof_late=health_zero_drop[0]=health_zero_drop[1]=health_drops=health_errors=health_obs_fault=health_rate_fault=0;
    atomic_store(&pushed,0);atomic_store(&consumed,0);
    atomic_store(&depth_sum,0);atomic_store(&depth_samples,0);atomic_store(&depth_max,0);
    atomic_store(&dma_blocks,0);atomic_store(&dma_bytes,0);
    atomic_store(&dma_first_us,0);atomic_store(&dma_last_us,0);
    atomic_store(&first_silence_us,0);atomic_store(&first_silence_blocks,0);atomic_store(&first_silence_consumed,0);
    if(reanchor_pending && !C3_CIS_RE_I2S_PRESENTATION_START) {
        /* disable() resets the pinned driver's preload cursor. Fill every
         * descriptor through its public READY-state API; never touch layouts. */
        for(unsigned i=0;i<C3_CIS_RE_I2S_DMA_BUFFERS;i++) {
            size_t loaded=0;
            rc=i2s_channel_preload_data(output,silence,240u*4u,&loaded);
            if(rc!=ESP_OK) { reanchor_failed=true;return rc; }
            if(loaded!=240u*4u) { reanchor_failed=true;return ESP_FAIL; }
        }
    }
#if C3_CIS_RE_I2S_PRESENTATION_START
    atomic_store(&output_started,false);start_preloaded=false;refill_wait_until=0;
    atomic_store(&start_skipped,0);atomic_store(&start_untimed,0);
    atomic_store(&start_target_us32,0);atomic_store(&start_counter,0);
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
    atomic_store(&start_log_pending,false);start_log_target=0;start_log_before=0;start_log_after=0;start_log_skip=0;
#endif
    silence_debt=0u;atomic_store(&phase_drops,0);
    atomic_store(&phase_last_us,0);atomic_store(&phase_min_us,INT32_MAX);atomic_store(&phase_max_us,INT32_MIN);
    atomic_store(&hw_last_eof_us,0u);
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
    c3_playout_phase_servo_init(&stream_phase_servo);
    atomic_store(&stream_ff_ppm,0);
#endif
#else
    rc=i2s_channel_enable(output);
    if(rc!=ESP_OK) { if(reanchor_pending)reanchor_failed=true;return rc; }
#endif
    reanchor_pending=false;
    atomic_store(&discard_for_reanchor,false);
    atomic_store(&active,true);
    /* Startup prebuffer only; steady-state writer drains the fixed PCM ring. */
    ESP_LOGI("bis_i2s","ready rate=%u channels=%u pins WS1 BCLK2 DATA3 gain4 LOW amp_gain_db=12 pcm_scale=unity",rate,count);
    ESP_LOGI("bis_i2s","buffering prebuffer_frames=%u dma_buffers=%u dma_frame_samples=240",
        (unsigned)C3_CIS_RE_PCM_PREBUFFER_FRAMES,(unsigned)C3_CIS_RE_I2S_DMA_BUFFERS);
    return ESP_OK;
}
static bool push(const int16_t *pcm,size_t bytes,bool timed,uint16_t counter,
                 uint64_t target,bool plc)
{
    if(!pcm || !atomic_load(&active) || bytes!=frames*channels*2u)return false;
    unsigned h=atomic_load_explicit(&head,memory_order_relaxed);
    unsigned t=atomic_load_explicit(&tail,memory_order_acquire);
    if(h-t>=SLOTS){atomic_fetch_add(&drops,1);return false;}
    c3_bis_pcm_tag_t tag;
    if(!c3_bis_pcm_tag_next(&timeline,frames,(uint32_t)esp_timer_get_time(),timed,counter,target,plc,&tag)) {
        atomic_fetch_add(&tag_rejects,1);
        /* Metadata faults must not drop audio in observation-only mode. */
        if(!c3_bis_pcm_tag_next(&timeline,frames,(uint32_t)esp_timer_get_time(),false,0,0,plc,&tag))return false;
    }
    pcm_tags[h%SLOTS]=tag;
    if(timed)atomic_fetch_add(&timed_frames,1);
    if(plc)atomic_fetch_add(&plc_frames,1);
#if C3_CIS_RE_LEAN_BUILD
    if (channels == 2u) {
        memcpy(ring[h%SLOTS], pcm, bytes);
    } else {
        for (unsigned i=0; i<frames; ++i) {
            ring[h%SLOTS][2*i] = pcm[i];
            ring[h%SLOTS][2*i+1] = pcm[i];
        }
    }
#else
    unsigned peaks[2]={0},clipped[2]={0},nonzero[2]={0};
    for(unsigned i=0;i<frames;i++) {
        /* Unity PCM scale; preserve L/R, mono duplicated. */
        ring[h%SLOTS][2*i]=pcm[i*channels];
        ring[h%SLOTS][2*i+1]=pcm[i*channels+(channels==2u)];
        for(unsigned c=0;c<2;++c) {
            int value=ring[h%SLOTS][2*i+c];unsigned magnitude=(unsigned)(value<0?-value:value);
            if(magnitude>peaks[c])peaks[c]=magnitude;
            clipped[c]+=value==32767 || value== -32768;
            nonzero[c]+=value!=0;
        }
    }
    for(unsigned c=0;c<2;++c) {
        if(peaks[c]>atomic_load(&pcm_peak_lr[c]))atomic_store(&pcm_peak_lr[c],peaks[c]);
        atomic_fetch_add(&pcm_clipped_lr[c],clipped[c]);atomic_fetch_add(&pcm_nonzero_lr[c],nonzero[c]);
    }
#endif
    unsigned depth=h+1-t;
    atomic_fetch_add(&pushed,1);
    atomic_fetch_add(&depth_sum,depth);atomic_fetch_add(&depth_samples,1);
    /* Only the producer updates the maximum. Snapshot is advisory. */
    if(depth>atomic_load(&depth_max))atomic_store(&depth_max,depth);
    atomic_store_explicit(&head,h+1,memory_order_release);
    if(atomic_load(&parked) && h+1-t>=C3_CIS_RE_PCM_PREBUFFER_FRAMES) {
        atomic_store(&parked,false);xTaskNotifyGive(task);
    }
    return true;
}
bool c3_bis_pcm_output_push(const int16_t *pcm,size_t bytes)
{ return push(pcm,bytes,false,0,0,false); }
bool c3_bis_pcm_output_push_timed(const int16_t *pcm,size_t bytes,uint16_t counter,uint64_t target,bool plc)
{ return push(pcm,bytes,true,counter,target,plc); }
static esp_err_t finish(bool discard)
{
    if(!output || !atomic_load(&active))return ESP_ERR_INVALID_STATE;
    if(discard) {
        reanchor_pending=true;
        atomic_store_explicit(&discard_for_reanchor,true,memory_order_release);
    }
    atomic_store(&active,false);
    if(atomic_load(&parked) && atomic_load(&head)!=atomic_load(&tail)) {
        atomic_store(&parked,false);xTaskNotifyGive(task);
    }
    for(unsigned i=0;i<100 && !atomic_load(&parked);i++)vTaskDelay(pdMS_TO_TICKS(10));
    if(!atomic_load(&parked)) { if(discard)reanchor_failed=true;return ESP_ERR_TIMEOUT; }
    if(discard)atomic_store(&tail,atomic_load(&head));
    esp_err_t rc;
#if C3_CIS_RE_I2S_PRESENTATION_START
    if(atomic_load(&output_started))rc=i2s_channel_disable(output);
    else rc=start_preloaded?ESP_ERR_INVALID_STATE:ESP_OK;
#else
    rc=i2s_channel_disable(output);
#endif
    if(discard && rc!=ESP_OK)reanchor_failed=true;
    observe_drain();
    ESP_LOGI("bis_i2s","stopped drops=%u underruns=%u errors=%u",atomic_load(&drops),atomic_load(&underruns),atomic_load(&errors));
    ESP_LOGI("bis_i2s","DMA observed blocks=%u bytes=%u span_us=%u",
        atomic_load(&dma_blocks),atomic_load(&dma_bytes),
        atomic_load(&dma_last_us)-atomic_load(&dma_first_us));
    unsigned samples=atomic_load(&depth_samples);
    ESP_LOGI("bis_i2s","queue pushed=%u consumed=%u depth_max=%u depth_mean_milli=%u",
        atomic_load(&pushed),atomic_load(&consumed),atomic_load(&depth_max),
        samples ? (unsigned)((uint64_t)atomic_load(&depth_sum)*1000u/samples) : 0u);
    return rc;
}

esp_err_t c3_bis_pcm_output_end(void) { return finish(false); }
esp_err_t c3_bis_pcm_output_abort_for_reanchor(void) { return finish(true); }

static void log_metrics(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !output) return;
#if C3_CIS_RE_I2S_WRITE_TRACE
    ESP_LOGI("bis_i2s","clock_map accepted=%u rejected=%u local_fit_ppm=%d candidate_errors=%u rejected=%u range_us=%d/%d shadow_updates=%u shadow_command_ppm=%d DAC_phase_valid=0 auto_rate_mode=%u",
        atomic_load(&map_accepted),atomic_load(&map_rejected),atomic_load(&map_rate_ppm),
        atomic_load(&phase_candidates),atomic_load(&phase_rejected),
        atomic_load(&candidate_min_us)==INT32_MAX?0:atomic_load(&candidate_min_us),
        atomic_load(&candidate_max_us)==INT32_MIN?0:atomic_load(&candidate_max_us),
        atomic_load(&shadow_updates),atomic_load(&shadow_ppm),(unsigned)C3_CIS_RE_I2S_AUTO_RATE);
#endif
    ESP_LOGI("bis_i2s","write_trace=%u candidate_timed_eofs=%u observer_fault=%u (DMA prefetch/read-start guard unqualified)",
        (unsigned)C3_CIS_RE_I2S_WRITE_TRACE,atomic_load(&candidate_eofs),atomic_load(&observer_fault));
    ESP_LOGI("bis_i2s","DMA descriptor_cycle_us min=%u max=%u (IRQ observation, not DAC phase)",
        atomic_load(&cycle_min_us)==UINT32_MAX?0:atomic_load(&cycle_min_us),atomic_load(&cycle_max_us));
    ESP_LOGI("bis_i2s","tracking generation=%u timed=%u plc=%u tag_rejects=%u queue_wait_max_us=%u raw_eofs=%u trace_drops=%u unknown_eofs=%u partial_writes=%u phase_valid=0",
        atomic_load(&session_generation),atomic_load(&timed_frames),atomic_load(&plc_frames),
        atomic_load(&tag_rejects),atomic_load(&queue_wait_max_us),atomic_load(&observed_eofs),
        atomic_load(&trace_drops),atomic_load(&unknown_eofs),atomic_load(&write_failures));
    ESP_LOGI("bis_i2s","progress pushed=%u consumed=%u drops=%u underruns=%u errors=%u dma_blocks=%u depth_max=%u",
        atomic_load(&pushed),atomic_load(&consumed),atomic_load(&drops),
        atomic_load(&underruns),atomic_load(&errors),atomic_load(&dma_blocks),
        atomic_load(&depth_max));
    if(atomic_load(&underruns))
        ESP_LOGI("bis_i2s","first_silence local_us32=%u dma_blocks=%u consumed=%u",
            atomic_load(&first_silence_us),atomic_load(&first_silence_blocks),atomic_load(&first_silence_consumed));
    ESP_LOGI("bis_i2s","PCM peak_lr=%u/%u rail_samples_lr=%u/%u nonzero_lr=%u/%u (before DAC)",
        atomic_load(&pcm_peak_lr[0]),atomic_load(&pcm_peak_lr[1]),
        atomic_load(&pcm_clipped_lr[0]),atomic_load(&pcm_clipped_lr[1]),
        atomic_load(&pcm_nonzero_lr[0]),atomic_load(&pcm_nonzero_lr[1]));
#if C3_CIS_RE_I2S_AUTO_RATE
    ESP_LOGI("bis_i2s","auto_rate windows=%u samples=%u command_ppm=%d clock_hz=%u clock_is_mean_target=%u updates=%u noop_skipped=%u center_windows=%u slope_ppm=%d measured_windows=%u measured_dma_ppm=%d errors=%u fault=%u reason=%u last_error_us=%d writer_free_stack=%u",
        atomic_load(&rate_windows),atomic_load(&rate_samples),atomic_load(&rate_command_ppm),
        atomic_load(&rate_actual_hz),(unsigned)C3_CIS_RE_I2S_FRACTIONAL,atomic_load(&rate_updates),atomic_load(&rate_noops),atomic_load(&rate_center_windows),atomic_load(&rate_slope),atomic_load(&rate_measured_windows),atomic_load(&rate_measured_ppm),atomic_load(&rate_errors),atomic_load(&rate_fault),atomic_load(&rate_reason),atomic_load(&rate_last_error),
        (unsigned)uxTaskGetStackHighWaterMark(task));
#endif
#if C3_CIS_RE_I2S_FRACTIONAL && defined(ESP_PLATFORM)
    ESP_LOGI("bis_i2s","fractional steps=%u writes=%u mean_ppm=%d mean_target_hz=%u plan_max_us=%u critical_max_us=%u (not driver frequency)",
        atomic_load(&fractional_steps),atomic_load(&fractional_writes),atomic_load(&rate_command_ppm),atomic_load(&rate_actual_hz),atomic_load(&fractional_plan_max_us),atomic_load(&fractional_critical_max_us));
#elif C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
    ESP_LOGI("bis_i2s","stream_fractional steps=%u writes=%u target_ppm=%d updates=%u fault=%u critical_max_us=%u",
        atomic_load(&fractional_steps),atomic_load(&fractional_writes),atomic_load(&stream_frac_ppm),
        atomic_load(&stream_frac_updates),atomic_load(&stream_frac_fault),atomic_load(&fractional_critical_max_us));
#endif
#if C3_CIS_RE_I2S_PRESENTATION_START
    ESP_LOGI("bis_i2s","presentation_start running=%u skipped=%u untimed=%u",
        atomic_load(&output_started),atomic_load(&start_skipped),atomic_load(&start_untimed));
    if(atomic_load(&output_started) && atomic_load(&dma_blocks)) {
        uint32_t first=atomic_load(&dma_first_us),target=atomic_load(&start_target_us32);
        ESP_LOGI("bis_i2s","startup_epoch counter=%u target_us32=%u first_eof_us32=%u first_eof_from_target_us=%d expected_block_us=5000 (not acoustic phase)",
            atomic_load(&start_counter),target,first,(int32_t)(first-target));
    }
#endif
}

void c3_bis_pcm_output_log_progress(void)
{
    if(!atomic_load(&active)) return;
    log_metrics();
}

void c3_bis_pcm_output_log_summary(void)
{
    log_metrics();
}

void c3_bis_pcm_output_check_health(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !output) return;
#if C3_CIS_RE_I2S_PRESENTATION_START && C3_CIS_RE_ACL_STREAM_SECONDS == 0
    if(atomic_exchange_explicit(&start_log_pending,false,memory_order_acq_rel)) {
        ESP_LOGW("bis_i2s","presentation_start target=%llu before=%llu after=%llu skip=%u",
            (unsigned long long)start_log_target,(unsigned long long)start_log_before,
            (unsigned long long)start_log_after,start_log_skip);
    }
#endif
    unsigned u=atomic_load(&underruns),hu=atomic_load(&dma_ovf),d=atomic_load(&drops),e=atomic_load(&errors);
    unsigned el=atomic_load(&hw_eof_late),zd0=atomic_load(&hw_zero_drop[0]),zd1=atomic_load(&hw_zero_drop[1]);
    unsigned obs=atomic_load(&observer_fault);
#if C3_CIS_RE_I2S_AUTO_RATE
    unsigned rf=atomic_load(&rate_fault),rr=atomic_load(&rate_reason);
    int rerr=atomic_load(&rate_last_error);
#elif C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
    unsigned rf=atomic_load(&stream_frac_fault),rr=0u;
    int rerr=0;
#else
    unsigned rf=0u,rr=0u;int rerr=0;
#endif
    if(u!=health_underruns || hu!=health_dma_ovf || el!=health_eof_late ||
       d!=health_drops ||
       e!=health_errors || obs!=health_obs_fault || rf!=health_rate_fault) {
        health_underruns=u;health_dma_ovf=hu;health_eof_late=el;
        health_zero_drop[0]=zd0;health_zero_drop[1]=zd1;
        health_drops=d;health_errors=e;
        health_obs_fault=obs;health_rate_fault=rf;
        unsigned now_ms=(unsigned)(esp_timer_get_time()/1000);
#if C3_CIS_RE_I2S_PRESENTATION_START
        ESP_LOGW("bis_i2s","HEALTH t=%ums underruns=%u hw_u=%u eof_late=%u zdrop=%u/%u drops=%u pdrop=%u errors=%u obs_fault=%u rate_fault=%u reason=%u last_err_us=%d",
            now_ms,u,hu,el,zd0,zd1,d,atomic_load(&phase_drops),e,obs,rf,rr,rerr);
#else
        ESP_LOGW("bis_i2s","HEALTH t=%ums underruns=%u hw_u=%u eof_late=%u zdrop=%u/%u drops=%u errors=%u obs_fault=%u rate_fault=%u reason=%u last_err_us=%d",
            now_ms,u,hu,el,zd0,zd1,d,e,obs,rf,rr,rerr);
#endif
    }
}

bool c3_bis_pcm_output_can_push(void)
{
    return atomic_load_explicit(&active,memory_order_acquire) &&
        atomic_load_explicit(&head,memory_order_relaxed)-atomic_load_explicit(&tail,memory_order_acquire)<SLOTS;
}

#if C3_CIS_RE_I2S_STREAM_FRACTIONAL
bool c3_bis_pcm_output_set_rate_ppm(int32_t ppm)
{
    if(xPortInIsrContext() || !atomic_load_explicit(&active,memory_order_acquire) ||
       ppm< -100 || ppm>100)return false;
#if defined(ESP_PLATFORM)
#if C3_CIS_RE_I2S_PRESENTATION_START
    atomic_store_explicit(&stream_ff_ppm,ppm,memory_order_release);
    return true;
#else
    return apply_stream_frac_ppm(ppm);
#endif
#else
    return true;
#endif
}
#endif

void c3_bis_pcm_output_get_health(uint32_t *out_underruns,uint32_t *out_drops,
                                  int32_t *out_ppm,uint32_t *out_frac_writes)
{
    if(out_underruns)*out_underruns=(uint32_t)atomic_load(&underruns);
    if(out_drops)*out_drops=(uint32_t)atomic_load(&drops);
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL && defined(ESP_PLATFORM)
    if(out_ppm)*out_ppm=(int32_t)atomic_load(&stream_frac_ppm);
    if(out_frac_writes)*out_frac_writes=(uint32_t)atomic_load(&fractional_writes);
#else
    if(out_ppm)*out_ppm=0;
    if(out_frac_writes)*out_frac_writes=0u;
#endif
}

void c3_bis_pcm_output_get_phase(int32_t *out_last_us,int32_t *out_min_us,
                                 int32_t *out_max_us,uint32_t *out_phase_drops)
{
#if C3_CIS_RE_I2S_PRESENTATION_START
    int32_t mn=(int32_t)atomic_load_explicit(&phase_min_us,memory_order_relaxed);
    int32_t mx=(int32_t)atomic_load_explicit(&phase_max_us,memory_order_relaxed);
    if(out_last_us)*out_last_us=(int32_t)atomic_load_explicit(&phase_last_us,memory_order_relaxed);
    if(out_min_us)*out_min_us=(mn==INT32_MAX)?0:mn;
    if(out_max_us)*out_max_us=(mx==INT32_MIN)?0:mx;
    if(out_phase_drops)*out_phase_drops=(uint32_t)atomic_load_explicit(&phase_drops,memory_order_relaxed);
#else
    if(out_last_us)*out_last_us=0;
    if(out_min_us)*out_min_us=0;
    if(out_max_us)*out_max_us=0;
    if(out_phase_drops)*out_phase_drops=0u;
#endif
}

uint32_t c3_bis_pcm_output_get_hw_underruns(void)
{
    return (uint32_t)atomic_load_explicit(&dma_ovf,memory_order_relaxed);
}

void c3_bis_pcm_output_get_hw_diag(uint32_t *out_eof_min_us,uint32_t *out_eof_max_us,
                                   uint32_t *out_eof_late,uint32_t out_zero_drop[2])
{
    uint32_t mn=(uint32_t)atomic_load_explicit(&hw_eof_min_us,memory_order_relaxed);
    if(out_eof_min_us)*out_eof_min_us=(mn==UINT32_MAX)?0u:mn;
    if(out_eof_max_us)*out_eof_max_us=(uint32_t)atomic_load_explicit(&hw_eof_max_us,memory_order_relaxed);
    if(out_eof_late)*out_eof_late=(uint32_t)atomic_load_explicit(&hw_eof_late,memory_order_relaxed);
    if(out_zero_drop) {
        out_zero_drop[0]=(uint32_t)atomic_load_explicit(&hw_zero_drop[0],memory_order_relaxed);
        out_zero_drop[1]=(uint32_t)atomic_load_explicit(&hw_zero_drop[1],memory_order_relaxed);
    }
}
