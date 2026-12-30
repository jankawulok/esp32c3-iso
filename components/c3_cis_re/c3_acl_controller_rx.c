#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "c3_sched_program_guard.h"
#include "c3_sched_remove_native.h"
#endif
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#if C3_CIS_RE_SCHED_ROUTE_SNAPSHOT
#include "c3_sched_routes.h"
static c3_sched_routes_t route_snapshot;
static bool route_snapshot_logged;
#endif
#if C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE
#include "c3_acl_boundary_trace.h"
#endif
#include "c3_bt_probe.h"
#include "c3_rx_deadline.h"
#include "c3_queue_retirement.h"
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
#include "c3_sched_bridge.h"
extern uint8_t rwip_prog_delay;
static c3_sched_bridge_t rx_replay_scratch,rx_replay_workspace;
#endif
#include "c3_bis_clock.h"
#include "c3_bis_crypto.h"
#include "esp_timer.h"
#if C3_CIS_RE_ACL_CONTROLLER_BIS
#include "c3_backing_observation.h"
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
#include "c3_bis_isr_rearm.h"
#endif
#if C3_CIS_RE_IRQ_PRIORITY_SHAPING
#include "c3_intr_priority.h"
#endif
#if C3_CIS_RE_RMT_SEQUENCER
#include "c3_rmt_sequencer.h"
#endif
#if C3_CIS_RE_RMT_RADIO_PROF
#include "c3_rmt_radio_prof.h"
#endif
#if C3_CIS_RE_RMT_WATCHDOG
#include "c3_rmt_watchdog.h"
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
#include "c3_rmt_copy_recovery.h"
#endif
#include "driver/gptimer.h"
#include "esp_attr.h"
#if C3_CIS_RE_RMT_SEQUENCER && !C3_CIS_RE_RMT_COPY_RECOVERY
static DRAM_ATTR c3_rmt_seq_program_t rmt_seq_prog;
#endif
#if C3_CIS_RE_RMT_SEQUENCER
static void rmt_seq_hop_cb(unsigned hop_index, const c3_rmt_seq_hop_t *hop,
                           unsigned loop_iter, void *ctx);
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
#include "esp_cpu.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <inttypes.h>
/* Same eight-word descriptor and queue offsets as c3_acl_bis_single.
 * This is not a new native structure declaration. */
extern uint8_t sch_arb_env[],sch_prog_env[];
extern uintptr_t __real_r_sch_prog_push(uintptr_t);
#define TOKEN 0x531101u
#ifndef C3_BIS_RX_PRE_START_HUS
#define C3_BIS_RX_PRE_START_HUS 300u
#endif
#define C3_BIS_RX_PRE_START_US (C3_BIS_RX_PRE_START_HUS / 2u)
#ifndef C3_BIS_RX_PUSH_MIN_LEAD_HUS
#define C3_BIS_RX_PUSH_MIN_LEAD_HUS 360u
#endif
#if C3_CIS_RE_STANDALONE_STREAM
#define RX_BACKING_ACTIVITY 8u
#else
#define RX_BACKING_ACTIVITY 2u
#endif
#define BUDGET_US (C3_CIS_RE_ACL_CONTROLLER_BIS?((C3_CIS_RE_RMT_COPY_RECOVERY && C3_CIS_RE_ACL_STREAM_EARLY_END)?620u:(C3_CIS_RE_ACL_STREAM_ISR_CHAIN?750u:1100u)):900u)
#define Q8(n) (*(volatile uint8_t *)(sch_prog_env+(n)))
/* Component-owned records, not a recovered controller ABI. The physical
 * activity and deadline timer remain serial. Switch records only after the
 * exact programmer retirement check; preserve the first record for the pair. */
typedef struct {
    uint32_t descriptor[8];
    uintptr_t object;
    uint64_t deadline_alarm_count;
    atomic_bool published,eof,retired;
    unsigned pop_slot,pop_count,pop_producer,pop_valid;
    uint32_t removal,frames,alarms,stops,last_status,packet_ends;
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    c3_iso_shadow_rx_receipt_t receipt;
    uint8_t receipt_mask;
#endif
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    c3_bis_plan_t plan;
    uint8_t data[200];
    uint16_t words[10];
    unsigned copied,packets,bad;
    uint8_t selected_copy,selected_channel;
#endif
} rx_event_record_t;
static DRAM_ATTR rx_event_record_t event_storage[2]={
    {.removal=UINT32_MAX}, {.removal=UINT32_MAX}
};
static DRAM_ATTR unsigned event_storage_index;
#define RX_CURRENT (event_storage[event_storage_index])
#define program (RX_CURRENT.descriptor)
#if C3_CIS_RE_ACL_CONTROLLER_BIS
#define controller_plan (event_storage[event_storage_index].plan)
#define payload (event_storage[event_storage_index].data)
#define packet_words (event_storage[event_storage_index].words)
#endif
static DRAM_ATTR atomic_bool fault;
static gptimer_handle_t timer;
static DRAM_ATTR portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
/* Sticky one-session evidence. Capture refusal before fail-closed return;
 * task drain only. These are component records, not a native ABI. */
static DRAM_ATTR uint32_t stop_refused,stop_head,stop_arbiter,stop_expected,stop_queue;
static atomic_bool logged;
bool c3_acl_controller_rx_faulted(void){return atomic_load_explicit(&fault,memory_order_acquire);}

static uint32_t attempt;
#if C3_CIS_RE_ACL_CONTROLLER_BIS
static c3_biginfo_t source_info;
static c3_bis_plan_t source_plan,owner_plan;
static atomic_bool source_ready;
static uint8_t source_bis_count=2u;
static DRAM_ATTR atomic_uint expected_frame_bytes=100u;
static int64_t source_us;
static bool have_previous[2];
static uint64_t previous_payload[2];
static uint8_t next_bis;

#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
static DRAM_ATTR c3_coex_channel_switch_t pair_channel;
static DRAM_ATTR uint32_t pair_first_packets,pair_first_alarms,pair_first_stops,pair_first_suppressed;
static DRAM_ATTR bool pair_first_retired,pair_skip_tail,pair_has_tail;
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
static DRAM_ATTR uintptr_t deferred_tail;
static DRAM_ATTR uint32_t tail_deferred,tail_skipped,tail_resumed,tail_late;
#endif
bool IRAM_ATTR c3_acl_controller_rx_pair_skip_tail(void){return pair_skip_tail;}
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
static DRAM_ATTR c3_bis_isr_rearm_t isr_chain_rearm;
static DRAM_ATTR bool isr_chain_active,isr_chain_first_retired,isr_chain_second_skipped_late;
static DRAM_ATTR uintptr_t isr_chain_deferred;
static DRAM_ATTR uint32_t isr_chain_switches,isr_chain_deferred_count,isr_chain_resumed,isr_chain_late;
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
static DRAM_ATTR c3_rmt_copy_recovery_plan_t rmt_rec_plan[2];
static DRAM_ATTR c3_rmt_copy_recovery_state_t rmt_rec_state[2];
static DRAM_ATTR c3_rmt_seq_program_t rmt_shot_prog;
static DRAM_ATTR c3_coex_bis_recovery_rearm_t rmt_rec_em[2];
static DRAM_ATTR c3_bis_isr_rearm_t rmt_rec_chain_em[3];
static DRAM_ATTR c3_rmt_ilv_state_t rmt_rec_ilv;
static DRAM_ATTR c3_bis_isr_rearm_t rmt_rec_ilv_em[C3_RMT_ILV_EM_STEPS];
static DRAM_ATTR bool rmt_rec_ilv_cancel_pending;
static DRAM_ATTR uint8_t rmt_rec_ilv_cancel_bis;
static DRAM_ATTR unsigned rmt_rec_multi_count[2];
static DRAM_ATTR uintptr_t rmt_rec_deferred;
static DRAM_ATTR uint8_t rmt_rec_deferred_copy;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED
#define F3_ET_TOKEN_BASE     0x53f300u
#define F3_ET_END_TICKET     0x80u
#define F3_ET_TIMGEN_ADDR    0x600310e0u
/* Verified on ESP32-C3 v0.4: PREFETCH=240 hus (120us), PREFETCHABORT=270 hus (135us),
 * ET start shifted +16 hus (+8us) relative to nominal packet start sh.
 * On T_MSS=150us (e.g. 120B @ 674us spacing, 524us air + ~5us demod EOF, RW_TX_ON @ +563.4us):
 * ET[k+1] preempts ET[k] at sh + 674 + 8 - 135 = sh + 547us (+18us past demod EOF, 16.4us
 * before RW_TX_ON so TX=0), while phase_clock tracks unshifted sh for zero-phase I2S lock. */
#define F3_ET_TIMGEN_TIGHT   ((270u << 16) | 240u)
#define F3_ET_SHIFT_HUS      16u
#define F3_ET_PRE_LEAD_HUS   200u
typedef struct {
    uint32_t coarse, fine;
    uint32_t ref_coarse, ref_fine;
    uint32_t aa, crc_init;
    uint16_t rxwinsz;
    uint8_t ch, act_id, bis_idx, copy_idx;
} f3_et_slot_cfg_t;
static DRAM_ATTR struct {
    uint8_t slot_ids[7];
    uint8_t slot_count;
    bool cs_saved_valid;
    uint16_t cs_saved[7][45];
    volatile uint16_t *cs_ptr[7];
    f3_et_slot_cfg_t slots[7];
    uint32_t prog[7][8];
    uintptr_t node;
    uint32_t token_base, seq, saved_timgen, removal;
    uint8_t total, real_count, done_count, pushing_idx;
    bool bound, active, all_eof, retired;
    bool slot_done[7];
    bool bis_good[2];
    bool bis_empty[2];
    bool logged_mode;
} f3_et;
#endif
#endif
extern uintptr_t *r_plf_funcs_p;
extern uint8_t *p_lld_env;
extern uintptr_t __real_r_lld_rxdesc_check_hack(uintptr_t);
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
extern uint16_t lld_exp_sync_pos_tab[];
static c3_bis_clock_t phase_clock;
static uint32_t controller_applied;
static int32_t last_phase_error;
static bool shifted_source(c3_bis_plan_t *plan,uint8_t bis)
{
    *plan=source_plan;
    if(!c3_bis_plan_reselect(&source_info,plan,bis))return false;
    plan->anchor_hus=(plan->anchor_hus+C3_BT_CLOCK_WRAP_HUS+
        (int64_t)(int32_t)phase_clock.correction_hus)%C3_BT_CLOCK_WRAP_HUS;
    for(unsigned i=0;i<plan->count;++i)
        plan->start_hus[i]=(plan->anchor_hus+2u*(uint64_t)i*source_info.sub_interval_us)%C3_BT_CLOCK_WRAP_HUS;
    return true;
}
static bool observe_phase_for(unsigned idx,bool allow_empty)
{
    const rx_event_record_t *rec=&event_storage[idx];
    if((!rec->copied && !allow_empty) || (rec->words[5]&0xf000u) || (rec->words[6]&1023u)>=625u ||
       (rec->words[3]>>14)!=1u)return false;
    uint32_t c=rec->words[4]|((uint32_t)rec->words[5]<<16);
    int32_t f=624-(rec->words[6]&1023u)-2*(int32_t)lld_exp_sync_pos_tab[1];
    if(f<0){f+=625;c=(c-1u)&0x0fffffffu;}
    uint64_t stamp=(uint64_t)c*625u+(uint32_t)f;
    uint64_t anchor=(uint64_t)rec->descriptor[1]*625u+rec->descriptor[2];
    uint64_t d=(stamp+C3_BT_CLOCK_WRAP_HUS-anchor)%C3_BT_CLOCK_WRAP_HUS;
    int64_t error=d<C3_BT_CLOCK_WRAP_HUS/2u?(int64_t)d:(int64_t)d-(int64_t)C3_BT_CLOCK_WRAP_HUS;
    if(error<INT32_MIN || error>INT32_MAX)return false;
    last_phase_error=(int32_t)error;
    if(!phase_clock.initialized)return c3_bis_clock_acquire(&phase_clock,
        rec->plan.event_counter,last_phase_error,controller_applied,(int32_t)C3_BIS_RX_PRE_START_HUS);
    return c3_bis_clock_observe_sparse(&phase_clock,rec->plan.event_counter,
        last_phase_error,controller_applied);
}
static bool observe_phase(void)
{ return observe_phase_for(event_storage_index,false); }
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
static c3_acl_stream_sink_t stream_sink;
static void *stream_context;
static atomic_bool stream_stop,stream_done,stream_clean;
#if C3_CIS_RE_ACL_STREAM_SECONDS != 0
static int64_t stream_until;
#endif
static atomic_uint last_good_tick;
static atomic_bool have_good_tick;
static atomic_uint stream_packets[2],stream_missing[2],stream_events,stream_packet_ends;
static atomic_uint stream_copy_good[3],stream_copy_miss[3];
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
static atomic_uint pair_groups,pair_singles,pair_skipped,pair_recovered,pair_failed;
#endif
static struct {uint64_t first,last;uint8_t bis,copy;} stream_gaps[16];
static unsigned stream_gap_count,stream_gap_dropped;
static bool stream_gap_logged;
static atomic_bool stream_ppm_valid;
static atomic_int stream_ppm_value;
static bool ppm_base_valid;
static uint16_t ppm_base_counter;
static uint32_t ppm_base_corr_hus;
static c3_bis_crypto_t stream_crypto[2];
static DRAM_ATTR atomic_bool stream_crypto_enabled;
static atomic_uint stream_crypto_failures;

static IRAM_ATTR unsigned expected_wire_bytes(void)
{
    unsigned frame_bytes=atomic_load_explicit(&expected_frame_bytes,memory_order_acquire);
    return frame_bytes+(atomic_load_explicit(&stream_crypto_enabled,memory_order_acquire)?4u:0u);
}

static void update_clock_ppm_locked(void)
{
    if(!phase_clock.initialized)return;
    if(!ppm_base_valid) {
        ppm_base_valid=true;
        ppm_base_counter=phase_clock.counter;
        ppm_base_corr_hus=phase_clock.correction_hus;
        return;
    }
    uint16_t elapsed=(uint16_t)(phase_clock.counter-ppm_base_counter);
    if(elapsed<200u || elapsed>=0x8000u)return;
    int32_t est=0;
    if(c3_bis_clock_estimate_ppm(ppm_base_counter,ppm_base_corr_hus,
        phase_clock.counter,phase_clock.correction_hus,source_info.iso_interval,&est)) {
        atomic_store_explicit(&stream_ppm_value,est,memory_order_relaxed);
        atomic_store_explicit(&stream_ppm_valid,true,memory_order_release);
    }
    ppm_base_counter=phase_clock.counter;
    ppm_base_corr_hus=phase_clock.correction_hus;
}

bool c3_acl_controller_rx_clock_ppm(int32_t *out_ppm)
{
#if C3_CIS_RE_RMT_RADIO_PROF
    if(out_ppm && c3_rmt_radio_prof_get_ppm(out_ppm))return true;
#endif
    if(!out_ppm || !atomic_load_explicit(&stream_ppm_valid,memory_order_acquire))return false;
    *out_ppm=(int32_t)atomic_load_explicit(&stream_ppm_value,memory_order_relaxed);
    return true;
}

void c3_acl_controller_rx_get_diag(uint32_t out[6])
{
    if(!out)return;
    out[0]=(uint32_t)atomic_load_explicit(&fault,memory_order_acquire);
    out[1]=(uint32_t)event_storage_index |
        ((uint32_t)atomic_load_explicit(&event_storage[0].retired,memory_order_acquire)<<8) |
        ((uint32_t)atomic_load_explicit(&event_storage[1].retired,memory_order_acquire)<<16)
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        | ((uint32_t)isr_chain_first_retired<<24)
#endif
        ;
#if C3_CIS_RE_RMT_COPY_RECOVERY
    out[2]=rmt_rec_state[0].skips_late;
    out[3]=rmt_rec_state[1].skips_late;
    out[4]=rmt_rec_state[0].all_missed;
    out[5]=rmt_rec_state[1].all_missed;
#else
    out[2]=out[3]=out[4]=out[5]=0u;
#endif
}

void c3_acl_controller_rx_get_rmt_rec_stats(uint32_t b0[6],uint32_t b1[6])
{
    uint32_t *dst[2]={b0,b1};
    for(unsigned i=0u;i<2u;++i) {
        if(!dst[i])continue;
#if C3_CIS_RE_RMT_COPY_RECOVERY
        dst[i][0]=rmt_rec_state[i].started;
        dst[i][1]=rmt_rec_state[i].copy1_good;
        dst[i][2]=rmt_rec_state[i].copy2_recovered;
        dst[i][3]=rmt_rec_state[i].copy3_recovered;
        dst[i][4]=rmt_rec_state[i].all_missed;
        dst[i][5]=rmt_rec_state[i].skips_late;
#else
        for(unsigned k=0u;k<6u;++k)dst[i][k]=0u;
#endif
    }
}

uint32_t c3_acl_controller_rx_get_isr_chain_late(void)
{
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    return isr_chain_late;
#else
    return 0u;
#endif
}

void c3_acl_controller_rx_get_rmt_diag(c3_acl_rmt_diag_t *out)
{
    if(!out)return;
    memset(out,0,sizeof(*out));
#if C3_CIS_RE_RMT_RADIO_PROF
    c3_rmt_radio_prof_stats_t prof_st;
    c3_rmt_drift_t drift_st;
    c3_rmt_radio_prof_get_stats(&prof_st,&drift_st);
    out->rx_on_high_max_us=prof_st.high_max_ns/1000u;
    out->rx_on_low_min_us=prof_st.low_min_ns/1000u;
    out->rx_on_bursts=prof_st.bursts;
    out->drift_ppm=drift_st.last_ppm;
    out->drift_rejected=drift_st.rejected_gaps;
    out->drift_valid=drift_st.ppm_valid;
#endif
#if C3_CIS_RE_RMT_SEQUENCER
    c3_rmt_seq_stats_t seq_st;
    c3_rmt_seq_get_stats(&seq_st);
    out->seq_hops=seq_st.hops_fired;
#endif
#if C3_CIS_RE_RMT_WATCHDOG
    c3_rmt_wdog_stats_t wdog_st;
    c3_rmt_wdog_get_stats(&wdog_st);
    out->wdog_pets=wdog_st.pets;
    out->wdog_timeouts=wdog_st.timeouts;
    out->wdog_max_gap_us=wdog_st.max_gap_us;
    out->wdog_timed_out=wdog_st.timed_out;
#endif
}

void c3_acl_controller_rx_get_stats(uint32_t *events,uint32_t good[2],
    uint32_t missing[2],uint32_t copy_good[3])
{
    if(events)*events=atomic_load_explicit(&stream_events,memory_order_relaxed);
    if(good){
        good[0]=atomic_load_explicit(&stream_packets[0],memory_order_relaxed);
        good[1]=atomic_load_explicit(&stream_packets[1],memory_order_relaxed);
    }
    if(missing){
        missing[0]=atomic_load_explicit(&stream_missing[0],memory_order_relaxed);
        missing[1]=atomic_load_explicit(&stream_missing[1],memory_order_relaxed);
    }
    if(copy_good){
        for(unsigned i=0u;i<3u;++i)
            copy_good[i]=atomic_load_explicit(&stream_copy_good[i],memory_order_relaxed);
    }
}

bool c3_acl_controller_rx_anchor_hus(uint64_t payload_count,uint64_t *out_anchor_hus)
{
    if(!out_anchor_hus || payload_count>=(UINT64_C(1)<<39))return false;
    bool ok=false;
    portENTER_CRITICAL(&mux);
    if(atomic_load_explicit(&source_ready,memory_order_acquire) && source_info.iso_interval>=4u) {
        uint64_t delta=(payload_count+(UINT64_C(1)<<39)-source_plan.payload_count)&((UINT64_C(1)<<39)-1u);
        if(delta<(UINT64_C(1)<<38)) {
            uint64_t anchor=source_plan.anchor_hus;
            if(source_plan.bis_index>1u) {
                uint64_t off=2u*(uint64_t)(source_plan.bis_index-1u)*source_info.bis_spacing_us;
                anchor=anchor>=off?anchor-off:C3_BT_CLOCK_WRAP_HUS-(off-anchor);
            }
            uint64_t step=delta*(uint64_t)source_info.iso_interval*2500u;
            anchor=(anchor+step+C3_BT_CLOCK_WRAP_HUS+(int64_t)(int32_t)phase_clock.correction_hus)%C3_BT_CLOCK_WRAP_HUS;
            *out_anchor_hus=anchor;
            ok=true;
        }
    }
    portEXIT_CRITICAL(&mux);
    return ok;
}

bool c3_acl_controller_stream_bind(c3_acl_stream_sink_t sink,void *context)
{
    if(atomic_load(&source_ready) || stream_sink || !sink)return false;
    stream_sink=sink;stream_context=context;return true;
}
bool c3_acl_controller_stream_stopping(void)
{
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
    return atomic_load(&stream_stop);
#else
    if(!stream_until)stream_until=esp_timer_get_time()+(int64_t)C3_CIS_RE_ACL_STREAM_SECONDS*1000000;
    return atomic_load(&stream_stop) || esp_timer_get_time()>=stream_until;
#endif
}
void c3_acl_controller_stream_request_stop(void)
{ atomic_store_explicit(&stream_stop,true,memory_order_release); }
void c3_acl_controller_stream_finish(bool clean)
{ atomic_store(&stream_clean,clean);atomic_store_explicit(&stream_done,true,memory_order_release); }
bool c3_acl_controller_stream_done(bool *clean)
{
    if(!clean || !atomic_load_explicit(&stream_done,memory_order_acquire))return false;
    *clean=atomic_load(&stream_clean);return true;
}
void c3_acl_controller_rx_clear_crypto(void)
{
    atomic_store_explicit(&stream_crypto_enabled,false,memory_order_release);
    c3_bis_crypto_clear(&stream_crypto[0]);
    c3_bis_crypto_clear(&stream_crypto[1]);
    atomic_store_explicit(&stream_crypto_failures,0u,memory_order_release);
}
bool c3_acl_controller_rx_set_crypto(const uint8_t bcode[16],
                                     const c3_biginfo_security_t *sec,
                                     const uint32_t bis_aa[2])
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       atomic_load_explicit(&source_ready,memory_order_acquire) ||
       !bcode || !sec || !sec->encrypted || !bis_aa || (!bis_aa[0] && !bis_aa[1]))return false;
    c3_acl_controller_rx_clear_crypto();
    if(bis_aa[0] && !c3_bis_crypto_init(&stream_crypto[0],bcode,sec,bis_aa[0])) {
        c3_acl_controller_rx_clear_crypto();return false;
    }
    if(bis_aa[1] && !c3_bis_crypto_init(&stream_crypto[1],bcode,sec,bis_aa[1])) {
        c3_acl_controller_rx_clear_crypto();return false;
    }
    atomic_store_explicit(&stream_crypto_failures,0u,memory_order_release);
    atomic_store_explicit(&stream_crypto_enabled,true,memory_order_release);
    return true;
}
uint32_t c3_acl_controller_rx_crypto_failures(void)
{ return (uint32_t)atomic_load_explicit(&stream_crypto_failures,memory_order_relaxed); }
#if C3_CIS_RE_ACL_STREAM_PROFILE
#if defined(ESP_PLATFORM)
static DRAM_ATTR struct {
    uint32_t cyc[7];
    uint64_t pkt_hus;
    bool armed;
    uint32_t count,alarms_total,partial_drops;
    uint32_t min_us[7],max_us[7],sum_us[7];
    uint32_t total_hus_min,total_hus_max,total_hus_sum;
} bis_prof;
void IRAM_ATTR c3_acl_controller_rx_prof_owner(bool done)
{
    bis_prof.cyc[done?6u:5u]=esp_cpu_get_cycle_count();
}
void IRAM_ATTR c3_acl_controller_rx_prof_poll(uint64_t now_hus)
{
    if(!bis_prof.armed)return;
    bis_prof.armed=false;
    for(unsigned i=1u;i<7u;++i) {
        if(!bis_prof.cyc[i]){++bis_prof.partial_drops;return;}
    }
    uint32_t cyc_poll=esp_cpu_get_cycle_count();
    uint32_t d[7];
    for(unsigned i=0u;i<6u;++i)
        d[i]=(uint32_t)(bis_prof.cyc[i+1u]-bis_prof.cyc[i])/160u;
    d[6]=(uint32_t)(cyc_poll-bis_prof.cyc[6])/160u;
    uint64_t th=(now_hus+C3_BT_CLOCK_WRAP_HUS-bis_prof.pkt_hus)%C3_BT_CLOCK_WRAP_HUS;
    uint32_t th32=th>UINT32_MAX?UINT32_MAX:(uint32_t)th;
    if(!bis_prof.count) {
        for(unsigned i=0u;i<7u;++i)bis_prof.min_us[i]=bis_prof.max_us[i]=d[i];
        bis_prof.total_hus_min=bis_prof.total_hus_max=th32;
    } else {
        for(unsigned i=0u;i<7u;++i) {
            if(d[i]<bis_prof.min_us[i])bis_prof.min_us[i]=d[i];
            if(d[i]>bis_prof.max_us[i])bis_prof.max_us[i]=d[i];
        }
        if(th32<bis_prof.total_hus_min)bis_prof.total_hus_min=th32;
        if(th32>bis_prof.total_hus_max)bis_prof.total_hus_max=th32;
    }
    for(unsigned i=0u;i<7u;++i)bis_prof.sum_us[i]+=d[i];
    bis_prof.total_hus_sum+=th32;
    ++bis_prof.count;
}
#else
void c3_acl_controller_rx_prof_owner(bool done){(void)done;}
void c3_acl_controller_rx_prof_poll(uint64_t now_hus){(void)now_hus;}
#endif
#endif
#endif
static uintptr_t IRAM_ATTR call1(uintptr_t fn,uintptr_t arg)
{
    register uintptr_t a0 __asm__("a0")=arg;
    __asm__ volatile("jalr ra,%1,0":"+r"(a0):"r"(fn):
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    return a0;
}
static bool IRAM_ATTR drain_rx(void)
{
    for(unsigned n=0;n<10u;++n) {
        if(!__real_r_lld_rxdesc_check_hack(RX_BACKING_ACTIVITY))return true;
        uintptr_t env=(uintptr_t)p_lld_env;
        if(env<0x3fc80000u || env>0x3fce0000u-217u)return false;
        unsigned cursor=*(volatile uint8_t *)(env+216u);if(cursor>=10u)return false;
        uintptr_t base=call1(r_plf_funcs_p[47],0x1000u);
        if(base<0x3fc80000u || base>0x3fce0000u-200u)return false;
        volatile uint16_t *d=(volatile uint16_t *)(base+20u*cursor);
        if((d[6]>>11)!=RX_BACKING_ACTIVITY)return false;
        ++RX_CURRENT.packets;unsigned len=d[2]>>8;
        if(!(d[1]&15u) && len && len<=sizeof payload) {
            uintptr_t p=call1(r_plf_funcs_p[47],d[9]);
            if(p<0x3fc80000u || p>0x3fce0000u-len)return false;
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
            if(RX_CURRENT.selected_copy==0u && pair_has_tail && C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST) {
                ++pair_first_suppressed; /* Intentional payload loss, radio still runs. */
            } else
#endif
            if(!RX_CURRENT.copied) {
                for(unsigned i=0;i<10u;++i)packet_words[i]=d[i];
                for(unsigned i=0;i<len;++i)payload[i]=((volatile uint8_t *)p)[i];
                RX_CURRENT.copied=len;
            }
        } else ++RX_CURRENT.bad;
        /* Activity tag/range checked above: same qualified zero-argument free
         * boundary as c3_acl_bis_single. Never consume a foreign descriptor. */
#if C3_CIS_RE_LEAN_BUILD
        __asm__ volatile("call r_lld_rxdesc_free":::
            "ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
#else
        __asm__ volatile("call __real_r_lld_rxdesc_free":::
            "ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
#endif
    }
    return false;
}
bool c3_acl_controller_rx_set_frame_bytes(unsigned frame_bytes)
{
    if(atomic_load_explicit(&source_ready,memory_order_acquire) ||
       frame_bytes<20u || frame_bytes>sizeof payload)return false;
    atomic_store_explicit(&expected_frame_bytes,frame_bytes,memory_order_release);
    return true;
}
bool c3_acl_controller_rx_source_set_count(const c3_biginfo_t *info,const c3_bis_plan_t *plan,uint8_t bis_count)
{
    if(!info || !plan || atomic_load(&source_ready) || !info->max_pdu ||
       !info->max_sdu || info->max_sdu>251u || info->max_pdu>251u || !plan->count || plan->count>3u ||
       !info->num_bis || info->num_bis>2u || !bis_count || bis_count>info->num_bis ||
       !plan->bis_index || plan->bis_index>info->num_bis)return false;
    /* Native pool272 supports declared PDU capacity251. The compact copy
     * buffer remains200; larger owned packets are counted/dropped, never copied. */
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(expected_wire_bytes()>sizeof payload)return false;
#endif
    source_bis_count=bis_count;
    source_info=*info;source_plan=*plan;next_bis=plan->bis_index;source_us=esp_timer_get_time();
#if C3_CIS_RE_RMT_RADIO_PROF
    c3_rmt_radio_config_t rcfg=c3_rmt_radio_default_config((uint32_t)info->iso_interval*1250u);
    (void)c3_rmt_radio_prof_start(&rcfg);
#endif
#if C3_CIS_RE_RMT_WATCHDOG
    uint32_t wdog_us=(uint32_t)info->iso_interval*1250u*5u;
    if(wdog_us<50000u)wdog_us=50000u;
    if(wdog_us>500000u)wdog_us=500000u;
    (void)c3_rmt_wdog_start(wdog_us);
#endif
    atomic_store_explicit(&source_ready,true,memory_order_release);return true;
}
bool c3_acl_controller_rx_source_set(const c3_biginfo_t *info,const c3_bis_plan_t *plan)
{
    uint8_t count=0u;
    if(info) {
#if C3_CIS_RE_ACL_CONTROLLER_STEREO
        count=info->num_bis>=2u?2u:0u;
#else
        count=info->num_bis>=2u?2u:info->num_bis;
#endif
    }
    return c3_acl_controller_rx_source_set_count(info,plan,count);
}
bool c3_acl_controller_rx_source_ready(void)
{
    if(!atomic_load_explicit(&source_ready,memory_order_acquire))return false;
    int64_t now=esp_timer_get_time();
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(atomic_load_explicit(&have_good_tick,memory_order_acquire)) {
        unsigned tick=atomic_load_explicit(&last_good_tick,memory_order_acquire);
        if((uint32_t)(xTaskGetTickCount()-tick)<pdMS_TO_TICKS(C3_CIS_RE_ACL_STREAM_SECONDS==0?3000u:1000u))return true;
    }
#endif
    return now-source_us<15000000;
}
bool c3_acl_controller_rx_request(uint64_t now,c3_iso_sched_request_t *out)
{
    if(!out || !c3_acl_controller_rx_source_ready())return false;
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE && !C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    /* First opportunity is deliberately no-radio; the third is configured
     * before either node is inserted. One batch only, no runtime retarget. */
    if(!shifted_source(&owner_plan,C3_CIS_RE_ACL_STREAM_PAIR_BIS) || owner_plan.count!=3u ||
       !c3_bis_plan_advance(&owner_plan,&source_info,now,5500u))return false;
    *out=(c3_iso_sched_request_t){
        .start_hus=(owner_plan.start_hus[0]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS,
        .duration_hus=C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST?3000u:625u,.token=1,.bis=owner_plan.bis_index,.copy=0,
        .payload_count=owner_plan.payload_count};return true;
#elif C3_CIS_RE_ACL_STREAM_RECOVERY
    c3_bis_plan_t candidates[2];uint8_t copy;
    uint32_t rec_lead=C3_CIS_RE_ACL_STREAM_PAIR_REPEAT?C3_CIS_RE_ACL_STREAM_PAIR_LEAD_HUS:
        (C3_CIS_RE_RMT_COPY_RECOVERY?(C3_CIS_RE_RT_SCHED?3500u:6500u):
            (C3_CIS_RE_ACL_STREAM_EARLY_END?5000u:6000u));
#if C3_CIS_RE_RMT_COPY_RECOVERY && C3_CIS_RE_ACL_STREAM_EARLY_END
    uint32_t rec_dur=C3_RMT_REC_COPY_DURATION_HUS;
#else
    uint32_t rec_dur=3000u;
#endif
    unsigned cand_count=1u;
    if(!shifted_source(&candidates[0],next_bis))return false;
    if(source_bis_count==2u) {
        if(!shifted_source(&candidates[1],next_bis==1u?2u:1u))return false;
        cand_count=2u;
    }
    bool picked=false;
#if C3_CIS_RE_RMT_COPY_RECOVERY && C3_CIS_RE_RT_SCHED && !C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
    if(cand_count==2u && c3_bis_plan_select_receive(&source_info,candidates,2u,now,
           3400u,have_previous,previous_payload,&owner_plan,&copy) &&
       (owner_plan.bis_index==2u || copy>0u)) {
        picked=true;
    }
#endif
    if(!picked && !c3_bis_plan_select_receive(&source_info,candidates,cand_count,now,
           rec_lead,have_previous,previous_payload,&owner_plan,&copy))return false;
    *out=(c3_iso_sched_request_t){
        .start_hus=(owner_plan.start_hus[copy]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS,
        .duration_hus=rec_dur,.token=1,.bis=owner_plan.bis_index,.copy=copy,
        .payload_count=owner_plan.payload_count};
    return true;
#elif C3_CIS_RE_ACL_CONTROLLER_REPEAT
    if(!shifted_source(&owner_plan,next_bis))return false;
#else
    owner_plan=source_plan;
#endif
#if !C3_CIS_RE_ACL_STREAM_RECOVERY
    uint32_t adv_lead=C3_CIS_RE_RMT_COPY_RECOVERY?(C3_CIS_RE_RT_SCHED?3800u:7000u):
        (C3_CIS_RE_ACL_STREAM_EARLY_END?5500u:6500u);
    uint32_t min_lead=C3_CIS_RE_RMT_COPY_RECOVERY?(C3_CIS_RE_RT_SCHED?3400u:6500u):
        (C3_CIS_RE_ACL_STREAM_EARLY_END?5000u:6000u);
#if C3_CIS_RE_RMT_COPY_RECOVERY && C3_CIS_RE_ACL_STREAM_EARLY_END
    uint32_t req_dur=C3_RMT_REC_COPY_DURATION_HUS;
#else
    uint32_t req_dur=3000u;
#endif
    if(!c3_bis_plan_advance_remaining(&owner_plan,&source_info,now,adv_lead,have_previous[next_bis-1u],previous_payload[next_bis-1u]))return false;
    for(unsigned i=0;i<owner_plan.count;++i) {
        uint64_t target=(owner_plan.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
        uint64_t lead=(target+C3_BT_CLOCK_WRAP_HUS-now)%C3_BT_CLOCK_WRAP_HUS;
        if(lead<min_lead || lead>=C3_BT_CLOCK_WRAP_HUS/2u)continue;
        *out=(c3_iso_sched_request_t){.start_hus=target,.duration_hus=req_dur,.token=1,
            .bis=owner_plan.bis_index,.copy=i,.payload_count=owner_plan.payload_count};return true;
    }
    return false;
#endif
}
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
bool c3_acl_controller_rx_pair_tail(const c3_iso_sched_request_t *first,c3_iso_sched_request_t *tail)
{
    if(!first || !tail || first->copy || first->token!=1u || owner_plan.count!=3u ||
       first->bis!=owner_plan.bis_index || first->payload_count!=owner_plan.payload_count ||
       (first->start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS!=owner_plan.start_hus[0])return false;
    *tail=*first;tail->token=2u;tail->copy=2u;tail->duration_hus=3000u;
    tail->start_hus=(owner_plan.start_hus[2]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
    return true;
}
#endif
bool c3_acl_controller_rx_bind(uint16_t handle,const c3_iso_sched_request_t *request,bool has_tail)
{
    (void)has_tail;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    f3_et.bound=false;
#endif
    if(!request || !c3_acl_controller_rx_source_ready())return false;
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
    if(!shifted_source(&controller_plan,request->bis))return false;
    controller_applied=phase_clock.correction_hus;
#else
    controller_plan=source_plan;
#endif
    uint64_t packet=(request->start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
    if(!c3_bis_plan_advance_remaining(&controller_plan,&source_info,packet,0,false,0) ||
       controller_plan.payload_count!=request->payload_count || request->copy>=controller_plan.count ||
       controller_plan.bis_index!=request->bis || controller_plan.start_hus[request->copy]!=packet)return false;
    bool ok=c3_coex_backing_select(handle,controller_plan.access_address,controller_plan.crc_init,
        controller_plan.channel[request->copy]);
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
    pair_channel.ready=false;pair_has_tail=has_tail;
    if(ok && has_tail && request->copy==0u)ok=controller_plan.count==3u &&
        c3_coex_channel_switch_prepare(handle,controller_plan.channel[2],&pair_channel);
    else if(ok && !C3_CIS_RE_ACL_STREAM_PAIR_REPEAT)ok=false;
#endif
    if(ok){
        RX_CURRENT.selected_copy=request->copy;RX_CURRENT.selected_channel=controller_plan.channel[request->copy];
        /* Prepare the fallback plan without mutating the first event's plan. */
        if(has_tail){
            event_storage[1].plan=controller_plan;
            event_storage[1].selected_copy=2u;
            event_storage[1].selected_channel=controller_plan.channel[2];
        }
#if C3_CIS_RE_RMT_SEQUENCER && !C3_CIS_RE_RMT_COPY_RECOVERY
        if(!c3_rmt_seq_build_bis_subevents(C3_BIS_RX_PRE_START_HUS,&controller_plan,NULL,0u,1u,&rmt_seq_prog))
            rmt_seq_prog.valid=false;
#endif
    }
    return ok;
}
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY
static void IRAM_ATTR clear_rx_record(unsigned idx)
{
    rx_event_record_t *rec=&event_storage[idx];
    rec->object=0;
    for(unsigned i=0;i<8u;++i)rec->descriptor[i]=0;
    rec->removal=UINT32_MAX;
    rec->frames=rec->alarms=rec->stops=rec->last_status=rec->packet_ends=0;
    rec->copied=rec->packets=rec->bad=0;
    atomic_store(&rec->published,false);
    atomic_store(&rec->eof,false);
    atomic_store(&rec->retired,false);
}
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
bool c3_acl_controller_rx_chain_partner(const c3_iso_sched_request_t *first,c3_iso_sched_request_t *second)
{
    if(!first || !second || first->token!=1u || first->bis!=1u || first->copy>=3u ||
       source_bis_count<2u || !c3_acl_controller_rx_source_ready())return false;
    c3_bis_plan_t partner;
    if(!shifted_source(&partner,2u))return false;
    uint64_t packet=(first->start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
    if(!c3_bis_plan_advance_remaining(&partner,&source_info,packet,0,false,0) ||
       partner.bis_index!=2u || partner.payload_count!=first->payload_count)return false;
    if(have_previous[1] && previous_payload[1]==partner.payload_count)return false;
#if C3_CIS_RE_RMT_COPY_RECOVERY && C3_CIS_RE_ACL_STREAM_EARLY_END
    uint32_t partner_dur=C3_RMT_REC_COPY_DURATION_HUS;
#else
    uint32_t partner_dur=3000u;
#endif
    uint32_t min_dist=(first->duration_hus<=1900u && partner_dur<=1900u)?first->duration_hus:3000u;
    for(unsigned i=0;i<partner.count && i<3u;++i) {
        uint64_t target=(partner.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
        uint64_t distance=target>=first->start_hus?target-first->start_hus:
            C3_BT_CLOCK_WRAP_HUS-(first->start_hus-target);
        if(distance>=min_dist && distance<=17000u) {
            *second=(c3_iso_sched_request_t){
                .start_hus=target,.duration_hus=partner_dur,
                .payload_count=partner.payload_count,.token=2u,.bis=2u,.copy=(uint8_t)i
            };
            return true;
        }
    }
    return false;
}
bool c3_acl_controller_rx_bind_chain(uint16_t handle,
    const c3_iso_sched_request_t *first,const c3_iso_sched_request_t *second)
{
    isr_chain_rearm.ready=false;
    isr_chain_active=isr_chain_first_retired=isr_chain_second_skipped_late=false;
    isr_chain_deferred=0u;
    if(!second)return c3_acl_controller_rx_bind(handle,first,false);
    if(!first || first->bis!=1u || second->bis!=2u ||
       first->payload_count!=second->payload_count || second->copy>=3u)return false;
    if(!c3_acl_controller_rx_bind(handle,first,false))return false;
    c3_bis_plan_t plan2;
    if(!shifted_source(&plan2,2u))return false;
    uint64_t packet2=(second->start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
    if(!c3_bis_plan_advance_remaining(&plan2,&source_info,packet2,0,false,0) ||
       plan2.payload_count!=second->payload_count || second->copy>=plan2.count ||
       plan2.bis_index!=2u || plan2.start_hus[second->copy]!=packet2)return false;
    clear_rx_record(1u);
    event_storage[1].plan=plan2;
    event_storage[1].selected_copy=second->copy;
    event_storage[1].selected_channel=plan2.channel[second->copy];
    if(!c3_coex_bis_rearm_prepare(handle,plan2.access_address,plan2.crc_init,
        event_storage[1].selected_channel,&isr_chain_rearm))return false;
#if C3_CIS_RE_RMT_SEQUENCER && !C3_CIS_RE_RMT_COPY_RECOVERY
    if(!c3_rmt_seq_build_bis_subevents(C3_BIS_RX_PRE_START_HUS,&event_storage[0].plan,&event_storage[1].plan,
        0u,1u,&rmt_seq_prog))rmt_seq_prog.valid=false;
#endif
    isr_chain_active=true;
    return true;
}
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
static bool is_interleaved_dual(void)
{
    return source_bis_count==2u && source_info.num_bis==2u && source_info.nse>1u &&
        (uint64_t)source_info.bis_spacing_us<(uint64_t)source_info.nse*source_info.sub_interval_us &&
        (uint64_t)source_info.sub_interval_us>=2u*(uint64_t)source_info.bis_spacing_us;
}
static bool IRAM_ATTR apply_rmt_em_step(unsigned bi,uint8_t from_idx,uint8_t to_idx)
{
    if(bi>=2u)return false;
    if(from_idx==0u && to_idx==1u)return c3_coex_bis_rearm_apply(&rmt_rec_em[bi].step_0_1);
    if(from_idx==1u && to_idx==2u)return c3_coex_bis_rearm_apply(&rmt_rec_em[bi].step_1_2);
    if(from_idx==0u && to_idx==2u)return c3_coex_bis_rearm_apply(&rmt_rec_em[bi].step_0_2);
    return false;
}
static bool build_strided_dual_batch(const c3_bis_plan_t *p1,const c3_bis_plan_t *p2,
    const uint8_t sbis[3],const uint8_t scopy[3],c3_iso_sched_request_t out[6])
{
    for(unsigned i=0u;i<3u;++i) {
        const c3_bis_plan_t *bp=(sbis[i]==1u)?p1:p2;
        if(scopy[i]>=bp->count)return false;
        uint64_t t=(bp->start_hus[scopy[i]]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
        out[i]=(c3_iso_sched_request_t){
            .start_hus=t,.duration_hus=C3_RMT_REC_COPY_DURATION_HUS,
            .payload_count=bp->payload_count,.token=(uint32_t)(i+1u),
            .bis=sbis[i],.copy=scopy[i]
        };
        if(i>0u) {
            uint64_t dist=out[i].start_hus>=out[i-1u].start_hus?
                (out[i].start_hus-out[i-1u].start_hus):
                (C3_BT_CLOCK_WRAP_HUS-(out[i-1u].start_hus-out[i].start_hus));
            if(dist<C3_RMT_REC_MIN_SLOT_DIST_HUS || dist>10000u)return false;
        }
    }
    uint64_t span=out[2].start_hus>=out[0].start_hus?
        (out[2].start_hus-out[0].start_hus):
        (C3_BT_CLOCK_WRAP_HUS-(out[0].start_hus-out[2].start_hus));
    return span<=20000u;
}
bool c3_acl_controller_rx_rmt_recovery_batch(const c3_iso_sched_request_t *first,
    c3_iso_sched_request_t out[6],unsigned *out_count,bool with_bis2,bool bis2_three_copy)
{
    if(!first || !out || !out_count || first->token!=1u || first->copy!=0u ||
       first->bis<1u || first->bis>2u || !c3_acl_controller_rx_source_ready())return false;
    c3_bis_plan_t p1;
    if(!shifted_source(&p1,first->bis))return false;
    uint64_t pkt0=(first->start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
    if(!c3_bis_plan_advance_remaining(&p1,&source_info,pkt0,0u,false,0u) ||
       p1.count!=3u || p1.bis_index!=first->bis ||
       p1.payload_count!=first->payload_count || p1.start_hus[0]!=pkt0)return false;
    if(with_bis2 && first->bis==1u && is_interleaved_dual()) {
        const unsigned pairs=bis2_three_copy?3u:2u;
        const unsigned total=2u*pairs;
        c3_bis_plan_t p2;
        if(!shifted_source(&p2,2u) ||
           !c3_bis_plan_advance_remaining(&p2,&source_info,pkt0,0u,false,0u) ||
           p2.count<pairs || p2.bis_index!=2u || p2.payload_count!=first->payload_count ||
           (have_previous[1] && previous_payload[1]==p2.payload_count))return false;
        for(unsigned k=0u;k<pairs;++k) {
            uint64_t t1=(p1.start_hus[k]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
            uint64_t t2=(p2.start_hus[k]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
            out[2u*k]=(c3_iso_sched_request_t){
                .start_hus=t1,.duration_hus=C3_RMT_REC_COPY_DURATION_HUS,
                .payload_count=p1.payload_count,.token=(uint32_t)(2u*k+1u),
                .bis=1u,.copy=(uint8_t)k
            };
            out[2u*k+1u]=(c3_iso_sched_request_t){
                .start_hus=t2,.duration_hus=C3_RMT_REC_COPY_DURATION_HUS,
                .payload_count=p2.payload_count,.token=(uint32_t)(2u*k+2u),
                .bis=2u,.copy=(uint8_t)k
            };
        }
        bool spacing_ok=true;
        for(unsigned i=1u;i<total;++i) {
            uint64_t dist=out[i].start_hus>=out[i-1u].start_hus?
                (out[i].start_hus-out[i-1u].start_hus):
                (C3_BT_CLOCK_WRAP_HUS-(out[i-1u].start_hus-out[i].start_hus));
            if(dist<C3_RMT_REC_MIN_SLOT_DIST_HUS || dist>10000u){spacing_ok=false;break;}
        }
        uint64_t span=out[total-1u].start_hus>=out[0].start_hus?
            (out[total-1u].start_hus-out[0].start_hus):
            (C3_BT_CLOCK_WRAP_HUS-(out[0].start_hus-out[total-1u].start_hus));
        if(spacing_ok && span<=20000u) {
            *out_count=total;
            return true;
        }
        /* Tight commercial Max_PDU==SDU Interleaved fallback: adaptive strided
         * 3-slot dual-BIS batch ([B1c0,B1c1,B2c2] or [B1c0,B2c1,B2c2]) where
         * every consecutive slot clears >= 2*bis_spacing >= 1750 hus. */
        static const uint8_t ilv_strided_bis[2][3]={{1u,1u,2u},{1u,2u,2u}};
        static const uint8_t ilv_strided_copy[2][3]={{0u,1u,2u},{0u,1u,2u}};
        for(unsigned m=0u;m<2u;++m) {
            if(build_strided_dual_batch(&p1,&p2,ilv_strided_bis[m],ilv_strided_copy[m],out)) {
                *out_count=3u;
                return true;
            }
        }
        return false;
    }
    uint64_t max_step=(with_bis2 && first->bis==1u && source_bis_count==2u)?6000u:10000u;
    bool seq_ok=true;
    for(unsigned i=0u;i<3u;++i) {
        uint64_t tgt=(p1.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
        out[i]=(c3_iso_sched_request_t){
            .start_hus=tgt,.duration_hus=C3_RMT_REC_COPY_DURATION_HUS,
            .payload_count=p1.payload_count,.token=(uint32_t)(i+1u),
            .bis=p1.bis_index,.copy=(uint8_t)i
        };
        if(i>0u) {
            uint64_t dist=out[i].start_hus>=out[i-1u].start_hus?
                (out[i].start_hus-out[i-1u].start_hus):
                (C3_BT_CLOCK_WRAP_HUS-(out[i-1u].start_hus-out[i].start_hus));
            if(dist<C3_RMT_REC_MIN_SLOT_DIST_HUS || dist>max_step){seq_ok=false;break;}
        }
    }
    uint64_t span3=seq_ok?(out[2].start_hus>=out[0].start_hus?
        (out[2].start_hus-out[0].start_hus):
        (C3_BT_CLOCK_WRAP_HUS-(out[0].start_hus-out[2].start_hus))):20001u;
    if(!seq_ok || span3>20000u) {
        if(with_bis2 && first->bis==1u && source_bis_count==2u) {
            c3_bis_plan_t p2;
            if(shifted_source(&p2,2u) &&
               c3_bis_plan_advance_remaining(&p2,&source_info,pkt0,0u,false,0u) &&
               p2.bis_index==2u && p2.payload_count==first->payload_count &&
               !(have_previous[1] && previous_payload[1]==p2.payload_count)) {
                /* Tight commercial Max_PDU==SDU Sequential fallback: strided 3-slot
                 * dual-BIS batch ([B1c0,B1c2,B2c1], [B1c0,B1c2,B2c2], or [B1c0,B2c0,B2c2]). */
                static const uint8_t seq_strided_bis[3][3]={{1u,1u,2u},{1u,1u,2u},{1u,2u,2u}};
                static const uint8_t seq_strided_copy[3][3]={{0u,2u,1u},{0u,2u,2u},{0u,0u,2u}};
                for(unsigned m=0u;m<3u;++m) {
                    if(build_strided_dual_batch(&p1,&p2,seq_strided_bis[m],seq_strided_copy[m],out)) {
                        *out_count=3u;
                        return true;
                    }
                }
            }
        }
        return false;
    }
    unsigned cnt=3u;
    if(with_bis2 && first->bis==1u && source_bis_count==2u) {
        c3_bis_plan_t p2;
        if(!shifted_source(&p2,2u) ||
           !c3_bis_plan_advance_remaining(&p2,&source_info,pkt0,0u,false,0u) ||
           p2.bis_index!=2u || p2.payload_count!=first->payload_count ||
           (have_previous[1] && previous_payload[1]==p2.payload_count))return false;
        if(bis2_three_copy) {
            if(p2.count!=3u)return false;
            for(unsigned i=0u;i<3u;++i) {
                uint64_t tgt2=(p2.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
                out[3u+i]=(c3_iso_sched_request_t){
                    .start_hus=tgt2,.duration_hus=C3_RMT_REC_COPY_DURATION_HUS,
                    .payload_count=p2.payload_count,.token=(uint32_t)(4u+i),
                    .bis=2u,.copy=(uint8_t)i
                };
                uint64_t dist=out[3u+i].start_hus>=out[2u+i].start_hus?
                    (out[3u+i].start_hus-out[2u+i].start_hus):
                    (C3_BT_CLOCK_WRAP_HUS-(out[2u+i].start_hus-out[3u+i].start_hus));
                if(i==0u?(dist<C3_RMT_REC_MIN_SLOT_DIST_HUS || dist>=C3_BT_CLOCK_WRAP_HUS/2u)
                        :(dist<C3_RMT_REC_MIN_SLOT_DIST_HUS || dist>6000u))return false;
            }
            uint64_t span=out[5].start_hus>=out[0].start_hus?
                (out[5].start_hus-out[0].start_hus):
                (C3_BT_CLOCK_WRAP_HUS-(out[0].start_hus-out[5].start_hus));
            if(span>20000u)return false;
            cnt=6u;
        } else {
            bool found=false;
            uint32_t bis2_dur=C3_CIS_RE_ACL_STREAM_EARLY_END?C3_RMT_REC_COPY_DURATION_HUS:3000u;
            for(unsigned i=0u;i<p2.count && i<3u;++i) {
                uint64_t tgt2=(p2.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
                uint64_t dist32=tgt2>=out[2].start_hus?(tgt2-out[2].start_hus):
                    (C3_BT_CLOCK_WRAP_HUS-(out[2].start_hus-tgt2));
                uint64_t dist30=tgt2>=out[0].start_hus?(tgt2-out[0].start_hus):
                    (C3_BT_CLOCK_WRAP_HUS-(out[0].start_hus-tgt2));
                if(dist32>=C3_RMT_REC_MIN_SLOT_DIST_HUS && dist30<=20000u) {
                    out[3]=(c3_iso_sched_request_t){
                        .start_hus=tgt2,.duration_hus=bis2_dur,
                        .payload_count=p2.payload_count,.token=4u,.bis=2u,.copy=(uint8_t)i
                    };
                    cnt=4u;found=true;break;
                }
            }
            if(!found)return false;
        }
    }
    *out_count=cnt;
    return true;
}
bool c3_acl_controller_rx_bind_rmt_recovery(uint16_t handle,
    const c3_iso_sched_entry_t *entries,unsigned count)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED
    f3_et.bound=false;
#endif
    for(unsigned bi=0u;bi<2u;++bi) {
        rmt_rec_multi_count[bi]=0u;
        rmt_rec_plan[bi].valid=false;
        rmt_rec_state[bi].last_em_idx=0u;
        rmt_rec_state[bi].active=rmt_rec_state[bi].recovered=rmt_rec_state[bi].finished=false;
    }
    rmt_rec_ilv=(c3_rmt_ilv_state_t){0};
    rmt_rec_ilv_cancel_pending=false;
    rmt_rec_ilv_cancel_bis=0u;
    rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
    if(!entries || count<1u || count==5u || count>6u)return false;
    if(count<=2u) {
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        return c3_acl_controller_rx_bind_chain(handle,&entries[0].request,
            count==2u?&entries[1].request:NULL);
#else
        if(count!=1u)return false;
        return c3_acl_controller_rx_bind(handle,&entries[0].request,false);
#endif
    }
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    isr_chain_rearm.ready=false;
    isr_chain_active=isr_chain_first_retired=isr_chain_second_skipped_late=false;
    isr_chain_deferred=0u;
#endif
    bool is_ilv_or_strided=((count==4u || count==6u) &&
        entries[0].request.bis==1u && entries[1].request.bis==2u) ||
        (count==3u && entries[0].request.bis==1u &&
         (entries[1].request.bis==2u || entries[2].request.bis==2u));
    if(is_ilv_or_strided) {
        int first_bis2=-1;
        for(unsigned i=0u;i<count;++i) {
            uint8_t b=entries[i].request.bis,c=entries[i].request.copy;
            if(b<1u || b>2u || c>=3u ||
               entries[i].request.payload_count!=entries[0].request.payload_count)return false;
            if(count!=3u && (b!=(uint8_t)((i&1u)+1u) || c!=(uint8_t)(i>>1)))return false;
            if(b==2u && first_bis2<0)first_bis2=(int)i;
        }
        if(first_bis2<0)return false;
        if(!c3_acl_controller_rx_bind(handle,&entries[0].request,false))return false;
        if(controller_plan.bis_index!=1u)return false;
        c3_bis_plan_t plan2;
        if(!shifted_source(&plan2,2u))return false;
        uint8_t b2_copy=entries[first_bis2].request.copy;
        uint64_t packet2=(entries[first_bis2].request.start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
        if(!c3_bis_plan_advance_remaining(&plan2,&source_info,packet2,0u,false,0u) ||
           plan2.bis_index!=2u || plan2.payload_count!=controller_plan.payload_count ||
           b2_copy>=plan2.count || plan2.start_hus[b2_copy]!=packet2)return false;
        for(unsigned i=0u;i<count;++i) {
            unsigned bi=entries[i].request.bis-1u;
            uint8_t ci=entries[i].request.copy;
            const c3_bis_plan_t *bp=(bi==0u)?&controller_plan:&plan2;
            uint64_t expected_pkt=(entries[i].request.start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
            if(ci>=bp->count || bp->start_hus[ci]!=expected_pkt)return false;
        }
        clear_rx_record(1u);
        event_storage[1].plan=plan2;
        event_storage[1].selected_copy=b2_copy;
        event_storage[1].selected_channel=plan2.channel[b2_copy];
        uint32_t aa[6]={0},crc[6]={0};
        uint8_t ch[6]={0},slot_bis[6]={0},slot_copy[6]={0};
        for(unsigned i=0u;i<count;++i) {
            unsigned bi=entries[i].request.bis-1u;
            uint8_t ci=entries[i].request.copy;
            const c3_bis_plan_t *bp=(bi==0u)?&event_storage[0].plan:&event_storage[1].plan;
            aa[i]=bp->access_address;
            crc[i]=bp->crc_init;
            ch[i]=bp->channel[ci];
            slot_bis[i]=(uint8_t)bi;
            slot_copy[i]=ci;
        }
        if(!c3_coex_bis_seq_rearm_prepare(handle,aa,crc,ch,count,rmt_rec_ilv_em))return false;
        if(!c3_rmt_ilv_init(&rmt_rec_ilv,slot_bis,slot_copy,(uint8_t)count))return false;
        return true;
    }
    if(!c3_acl_controller_rx_bind(handle,&entries[0].request,false))return false;
    if(!c3_coex_bis_recovery_prepare(handle,controller_plan.access_address,
        controller_plan.crc_init,controller_plan.channel,controller_plan.count,&rmt_rec_em[0]))
        return false;
    rmt_rec_multi_count[0]=3u;
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    if(count==4u || count==6u) {
        const c3_iso_sched_request_t *bis2=&entries[3].request;
        if(controller_plan.bis_index!=1u || bis2->bis!=2u ||
           bis2->payload_count!=controller_plan.payload_count || bis2->copy>=3u)return false;
        if(count==6u && (bis2->copy!=0u ||
           entries[4].request.bis!=2u || entries[4].request.copy!=1u ||
           entries[5].request.bis!=2u || entries[5].request.copy!=2u))return false;
        c3_bis_plan_t plan2;
        if(!shifted_source(&plan2,2u))return false;
        uint64_t packet2=(bis2->start_hus+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
        if(!c3_bis_plan_advance_remaining(&plan2,&source_info,packet2,0u,false,0u) ||
           plan2.payload_count!=bis2->payload_count || bis2->copy>=plan2.count ||
           plan2.bis_index!=2u || plan2.start_hus[bis2->copy]!=packet2)return false;
        if(count==6u && plan2.count!=3u)return false;
        clear_rx_record(1u);
        event_storage[1].plan=plan2;
        event_storage[1].selected_copy=bis2->copy;
        event_storage[1].selected_channel=plan2.channel[bis2->copy];
        if(!c3_coex_bis_chain_from_recovery_prepare(handle,
            controller_plan.access_address,controller_plan.crc_init,controller_plan.channel,3u,
            plan2.access_address,plan2.crc_init,event_storage[1].selected_channel,
            rmt_rec_chain_em))return false;
        if(count==6u) {
            if(!c3_coex_bis_recovery_prepare(handle,plan2.access_address,
                plan2.crc_init,plan2.channel,plan2.count,&rmt_rec_em[1]))return false;
            rmt_rec_multi_count[1]=3u;
        }
        isr_chain_active=true;
    }
#else
    if(count>3u)return false;
#endif
    return true;
}
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED
static uint32_t word(const uint8_t *p,unsigned n);
static void f3_et_frame(uintptr_t coarse, uintptr_t token, uintptr_t status);

void c3_acl_controller_rx_set_f3_et_slots(const uint8_t slots[7], unsigned count)
{
    portENTER_CRITICAL(&mux);
    f3_et.slot_count = 0u;
    f3_et.cs_saved_valid = false;
    if (slots && count >= 7u) {
        for (unsigned i = 0u; i < 7u; ++i) f3_et.slot_ids[i] = slots[i];
        f3_et.slot_count = 7u;
    }
    portEXIT_CRITICAL(&mux);
}

bool IRAM_ATTR c3_acl_controller_rx_f3_et_active(void)
{
    return f3_et.active;
}

void IRAM_ATTR c3_acl_controller_rx_f3_et_unbind(void)
{
    if (!f3_et.active) f3_et.bound = false;
}

void c3_acl_controller_rx_f3_et_restore_cs(void)
{
    if (!f3_et.cs_saved_valid) return;
    portENTER_CRITICAL(&mux);
    if (f3_et.cs_saved_valid && !f3_et.active) {
        for (unsigned i = 0u; i < 7u; ++i) {
            volatile uint16_t *cs = f3_et.cs_ptr[i];
            if (!cs) continue;
            for (unsigned k = 0u; k < 45u; ++k) cs[k] = f3_et.cs_saved[i][k];
        }
        f3_et.cs_saved_valid = false;
    }
    portEXIT_CRITICAL(&mux);
}

bool c3_acl_controller_rx_f3_et_eligible(const c3_iso_sched_request_t *first)
{
    if (!first || f3_et.slot_count < 7u || first->token != 1u || first->copy != 0u ||
        first->bis != 1u || source_bis_count != 2u || !c3_acl_controller_rx_source_ready() ||
        source_info.num_bis != 2u || source_info.nse != 3u || source_info.phy != 1u) {
        return false;
    }
    uint32_t step_us = is_interleaved_dual()
        ? source_info.bis_spacing_us
        : source_info.sub_interval_us;
    uint32_t real_air_us = 4u * (11u + expected_wire_bytes());
    /* FORMAT=3 stays silent (TOTAL_TX=0) only when ET[k+1]'s PREFETCHABORT
     * (step_us + 8 - 135 us) cuts ET[k] off after EOF and before RW_TX_ON
     * (real_air_us + 39.4 us), i.e. dead_air_us in [135, 166] us. Padded
     * Max_PDU > real_pkt streams stay on passive FORMAT=29 (0 TX). */
    if (step_us < 314u || step_us < real_air_us + 135u) {
        return false;
    }
    uint32_t dead_air_us = step_us - real_air_us;
    return dead_air_us <= 166u;
}

bool c3_acl_controller_rx_f3_et_batch(const c3_iso_sched_request_t *first, unsigned pairs,
    c3_iso_sched_request_t *out_req)
{
    if (!out_req || pairs < 1u || pairs > 3u || !c3_acl_controller_rx_f3_et_eligible(first)) {
        return false;
    }
    c3_bis_plan_t p1, p2;
    if (!shifted_source(&p1, 1u) || !shifted_source(&p2, 2u)) return false;
    uint64_t pkt0 = (first->start_hus + C3_BIS_RX_PRE_START_HUS) % C3_BT_CLOCK_WRAP_HUS;
    if (!c3_bis_plan_advance_remaining(&p1, &source_info, pkt0, 0u, false, 0u) ||
        !c3_bis_plan_advance_remaining(&p2, &source_info, pkt0, 0u, false, 0u) ||
        p1.count < pairs || p2.count < pairs ||
        p1.payload_count != first->payload_count || p2.payload_count != first->payload_count ||
        (have_previous[1] && previous_payload[1] == p2.payload_count) ||
        p1.start_hus[0] != pkt0) {
        return false;
    }
    uint64_t last_start = p2.start_hus[pairs - 1u];
    uint64_t span_hus = (last_start + C3_BT_CLOCK_WRAP_HUS - pkt0) % C3_BT_CLOCK_WRAP_HUS;
    uint32_t pkt_air_us = 4u * (11u + expected_wire_bytes());
    uint32_t tail_off_us = pkt_air_us + 150u;
    uint32_t tail_win_us = 250u;
    uint64_t dur_hus = span_hus + F3_ET_PRE_LEAD_HUS + 2u * (uint64_t)(tail_off_us + tail_win_us);
    if (dur_hus < 625u || dur_hus > 19000u) return false;
    *out_req = (c3_iso_sched_request_t){
        .start_hus = (pkt0 + C3_BT_CLOCK_WRAP_HUS - F3_ET_PRE_LEAD_HUS) % C3_BT_CLOCK_WRAP_HUS,
        .duration_hus = (uint32_t)dur_hus,
        .payload_count = p1.payload_count,
        .token = 1u,
        .bis = 1u,
        .copy = 0u,
    };
    return true;
}

bool c3_acl_controller_rx_bind_f3_et(const c3_iso_sched_request_t *req, unsigned pairs)
{
    if (!req || pairs < 1u || pairs > 3u || f3_et.slot_count < 7u || f3_et.active ||
        !c3_acl_controller_rx_source_ready()) {
        return false;
    }
    c3_bis_plan_t p1, p2;
    if (!shifted_source(&p1, 1u) || !shifted_source(&p2, 2u)) return false;
    controller_applied = phase_clock.correction_hus;
    uint64_t pkt0 = (req->start_hus + F3_ET_PRE_LEAD_HUS) % C3_BT_CLOCK_WRAP_HUS;
    if (!c3_bis_plan_advance_remaining(&p1, &source_info, pkt0, 0u, false, 0u) ||
        !c3_bis_plan_advance_remaining(&p2, &source_info, pkt0, 0u, false, 0u) ||
        p1.count < pairs || p2.count < pairs ||
        p1.payload_count != req->payload_count || p2.payload_count != req->payload_count ||
        p1.start_hus[0] != pkt0) {
        return false;
    }
    if (!f3_et.cs_saved_valid) {
        uintptr_t mapper = r_plf_funcs_p ? r_plf_funcs_p[47] : 0u;
        if (!mapper) return false;
        for (unsigned i = 0u; i < 7u; ++i) {
            uintptr_t addr = call1(mapper, (uintptr_t)(0x0400u + 90u * (unsigned)f3_et.slot_ids[i]));
            if (addr < 0x3fc80000u || addr > 0x3fce0000u - 90u || (addr & 1u)) return false;
            f3_et.cs_ptr[i] = (volatile uint16_t *)addr;
            for (unsigned k = 0u; k < 45u; ++k) f3_et.cs_saved[i][k] = f3_et.cs_ptr[i][k];
        }
        f3_et.cs_saved_valid = true;
    }
    /* Clear legacy RMT/chain state so only f3_et runs. */
    for (unsigned bi = 0u; bi < 2u; ++bi) {
        rmt_rec_multi_count[bi] = 0u;
        rmt_rec_plan[bi].valid = false;
        rmt_rec_state[bi].active = rmt_rec_state[bi].recovered = rmt_rec_state[bi].finished = false;
    }
    rmt_rec_ilv = (c3_rmt_ilv_state_t){0};
    rmt_rec_ilv_cancel_pending = false;
    rmt_rec_deferred = 0u;
    rmt_rec_deferred_copy = 0u;
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    isr_chain_rearm.ready = false;
    isr_chain_active = isr_chain_first_retired = isr_chain_second_skipped_late = false;
    isr_chain_deferred = 0u;
#endif
    clear_rx_record(0u);
    clear_rx_record(1u);
    event_storage_index = 0u;
    event_storage[0].plan = p1;
    event_storage[0].selected_copy = 0u;
    event_storage[0].selected_channel = p1.channel[0];
    event_storage[1].plan = p2;
    event_storage[1].selected_copy = 0u;
    event_storage[1].selected_channel = p2.channel[0];

    bool ilv = is_interleaved_dual();
    uint16_t win_first = phase_clock.initialized ? 55u : 250u;
    uint16_t win_next = phase_clock.initialized ? 55u : 150u;
    unsigned n = 0u;
    /* Slot IDs: slot_ids[1..6] = {2..7} for BIS slots 0..5, slot_ids[0] = 8 for dummy tail. */
    if (ilv) {
        for (unsigned k = 0u; k < pairs; ++k) {
            const c3_bis_plan_t *bp[2] = {&p1, &p2};
            for (unsigned bi = 0u; bi < 2u; ++bi) {
                uint64_t sh = bp[bi]->start_hus[k];
                uint64_t et_sh = (sh + F3_ET_SHIFT_HUS) % C3_BT_CLOCK_WRAP_HUS;
                uint64_t ref = (sh + C3_BT_CLOCK_WRAP_HUS - C3_BIS_RX_PRE_START_HUS) % C3_BT_CLOCK_WRAP_HUS;
                f3_et.slots[n] = (f3_et_slot_cfg_t){
                    .coarse = (uint32_t)((et_sh / 625u) & 0x0fffffffu),
                    .fine = (uint32_t)(et_sh % 625u),
                    .ref_coarse = (uint32_t)((ref / 625u) & 0x0fffffffu),
                    .ref_fine = (uint32_t)(ref % 625u),
                    .aa = bp[bi]->access_address,
                    .crc_init = bp[bi]->crc_init,
                    .rxwinsz = (n == 0u) ? win_first : win_next,
                    .ch = bp[bi]->channel[k],
                    .act_id = f3_et.slot_ids[1u + n],
                    .bis_idx = (uint8_t)bi,
                    .copy_idx = (uint8_t)k,
                };
                ++n;
            }
        }
    } else {
        const c3_bis_plan_t *bp[2] = {&p1, &p2};
        for (unsigned bi = 0u; bi < 2u; ++bi) {
            for (unsigned k = 0u; k < pairs; ++k) {
                uint64_t sh = bp[bi]->start_hus[k];
                uint64_t et_sh = (sh + F3_ET_SHIFT_HUS) % C3_BT_CLOCK_WRAP_HUS;
                uint64_t ref = (sh + C3_BT_CLOCK_WRAP_HUS - C3_BIS_RX_PRE_START_HUS) % C3_BT_CLOCK_WRAP_HUS;
                f3_et.slots[n] = (f3_et_slot_cfg_t){
                    .coarse = (uint32_t)((et_sh / 625u) & 0x0fffffffu),
                    .fine = (uint32_t)(et_sh % 625u),
                    .ref_coarse = (uint32_t)((ref / 625u) & 0x0fffffffu),
                    .ref_fine = (uint32_t)(ref % 625u),
                    .aa = bp[bi]->access_address,
                    .crc_init = bp[bi]->crc_init,
                    .rxwinsz = (n == 0u) ? win_first : win_next,
                    .ch = bp[bi]->channel[k],
                    .act_id = f3_et.slot_ids[1u + n],
                    .bis_idx = (uint8_t)bi,
                    .copy_idx = (uint8_t)k,
                };
                ++n;
            }
        }
    }
    uint32_t tail_off_us = 4u * (11u + expected_wire_bytes()) + 150u;
    uint64_t last_sh = p2.start_hus[pairs - 1u];
    uint64_t tail_sh = (last_sh + 2u * (uint64_t)tail_off_us + F3_ET_SHIFT_HUS) % C3_BT_CLOCK_WRAP_HUS;
    f3_et.slots[n] = (f3_et_slot_cfg_t){
        .coarse = (uint32_t)((tail_sh / 625u) & 0x0fffffffu),
        .fine = (uint32_t)(tail_sh % 625u),
        .aa = 0x12345678u,
        .crc_init = 0x555555u,
        .rxwinsz = 25u,
        .ch = (uint8_t)((f3_et.slots[n - 1u].ch + 5u) % 37u),
        .act_id = f3_et.slot_ids[0],
        .bis_idx = 0xffu,
        .copy_idx = 0xffu,
    };
    f3_et.real_count = (uint8_t)n;
    f3_et.total = (uint8_t)(n + 1u);
    f3_et.seq = (f3_et.seq + 1u) & 0x1ffffu;
    f3_et.token_base = F3_ET_TOKEN_BASE + (f3_et.seq << 3);
    for (unsigned i = 0u; i < f3_et.total; ++i) {
        for (unsigned w = 0u; w < 8u; ++w) f3_et.prog[i][w] = 0u;
        f3_et.prog[i][0] = (uint32_t)(uintptr_t)f3_et_frame;
        f3_et.prog[i][1] = f3_et.slots[i].coarse;
        f3_et.prog[i][2] = f3_et.slots[i].fine;
        f3_et.prog[i][3] = 200u;
        f3_et.prog[i][4] = f3_et.token_base + i;
        uint8_t *pb = (uint8_t *)f3_et.prog[i];
        pb[20] = 5u;
        pb[23] = 15u;
        pb[24] = f3_et.slots[i].act_id;
        pb[26] = 1u;
    }
    f3_et.bound = true;
    if (!f3_et.logged_mode) {
        f3_et.logged_mode = true;
        ESP_LOGW("c3_acl_ctrl_rx",
            "FORMAT=3 multi-CS upfront ET mode active: bis_sp=%" PRIu32 "us sub=%" PRIu32 "us wire=%uB slots=%u+1",
            source_info.bis_spacing_us, source_info.sub_interval_us, expected_wire_bytes(), n);
    }
    return true;
}

static bool IRAM_ATTR f3_et_drain_rx(unsigned idx, bool want_copy)
{
    uint8_t act_id = f3_et.slots[idx].act_id;
    unsigned bi = f3_et.slots[idx].bis_idx;
    unsigned wire = expected_wire_bytes();
    for (unsigned n = 0u; n < 10u; ++n) {
        if (!__real_r_lld_rxdesc_check_hack(act_id)) return true;
        uintptr_t env = (uintptr_t)p_lld_env;
        if (env < 0x3fc80000u || env > 0x3fce0000u - 217u) return false;
        unsigned cursor = *(volatile uint8_t *)(env + 216u);
        if (cursor >= 10u) return false;
        uintptr_t base = call1(r_plf_funcs_p[47], 0x1000u);
        if (base < 0x3fc80000u || base > 0x3fce0000u - 200u) return false;
        volatile uint16_t *d = (volatile uint16_t *)(base + 20u * cursor);
        if ((d[6] >> 11) != act_id) return false;
        if (want_copy && bi < 2u && !f3_et.bis_good[bi]) {
            rx_event_record_t *rec = &event_storage[bi];
            ++rec->packets;
            unsigned len = d[2] >> 8;
            if (!(d[1] & 15u) && len == wire && len <= sizeof(rec->data)) {
                uintptr_t p = call1(r_plf_funcs_p[47], d[9]);
                if (p < 0x3fc80000u || p > 0x3fce0000u - len) return false;
                for (unsigned i = 0u; i < 10u; ++i) rec->words[i] = d[i];
                for (unsigned i = 0u; i < len; ++i) rec->data[i] = ((volatile uint8_t *)p)[i];
                rec->copied = len;
                rec->bad = 0u;
                rec->selected_copy = f3_et.slots[idx].copy_idx;
                rec->selected_channel = f3_et.slots[idx].ch;
                rec->descriptor[1] = f3_et.slots[idx].ref_coarse;
                rec->descriptor[2] = f3_et.slots[idx].ref_fine;
                f3_et.bis_good[bi] = true;
                f3_et.bis_empty[bi] = false;
            } else if (!(d[1] & 15u) && len == 0u && !f3_et.bis_empty[bi]) {
                /* Valid CRC-OK 0B empty BIS PDU (silence/pause): capture hardware
                 * timestamp for phase_clock lock while keeping copied=0 for audio. */
                for (unsigned i = 0u; i < 10u; ++i) rec->words[i] = d[i];
                rec->copied = 0u;
                rec->bad = 0u;
                rec->selected_copy = f3_et.slots[idx].copy_idx;
                rec->selected_channel = f3_et.slots[idx].ch;
                rec->descriptor[1] = f3_et.slots[idx].ref_coarse;
                rec->descriptor[2] = f3_et.slots[idx].ref_fine;
                f3_et.bis_empty[bi] = true;
            } else {
                ++rec->bad;
            }
        }
#if C3_CIS_RE_LEAN_BUILD
        __asm__ volatile("call r_lld_rxdesc_free":::
            "ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
#else
        __asm__ volatile("call __real_r_lld_rxdesc_free":::
            "ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
#endif
    }
    return false;
}

static void IRAM_ATTR f3_et_frame(uintptr_t coarse, uintptr_t token, uintptr_t status)
{
    (void)coarse;
    if (status == 2u || status == 3u) return;
    portENTER_CRITICAL_SAFE(&mux);
    unsigned idx = (unsigned)(token & 7u);
    if (!f3_et.active || (token & ~7u) != f3_et.token_base || idx >= f3_et.total ||
        f3_et.slot_done[idx] || (status > 1u && status != 4u)) {
        atomic_store(&fault, true);
        portEXIT_CRITICAL_SAFE(&mux);
        return;
    }
    if (status <= 1u) {
        bool is_real = (idx < f3_et.real_count);
        if (!f3_et_drain_rx(idx, is_real)) {
            atomic_store(&fault, true);
        }
    }
    f3_et.slot_done[idx] = true;
    ++f3_et.done_count;
    if (f3_et.done_count == f3_et.total) {
        *(volatile uint32_t *)F3_ET_TIMGEN_ADDR = f3_et.saved_timgen;
        for (unsigned bi = 0u; bi < 2u; ++bi) {
            ++rmt_rec_state[bi].started;
            if (f3_et.bis_good[bi]) {
                uint8_t c = event_storage[bi].selected_copy;
                if (c == 0u) ++rmt_rec_state[bi].copy1_good;
                else if (c == 1u) ++rmt_rec_state[bi].copy2_recovered;
                else ++rmt_rec_state[bi].copy3_recovered;
            } else {
                ++rmt_rec_state[bi].all_missed;
            }
        }
#if C3_CIS_RE_RMT_WATCHDOG
        if (f3_et.bis_good[0] || f3_et.bis_good[1] ||
            f3_et.bis_empty[0] || f3_et.bis_empty[1]) c3_rmt_wdog_pet();
#endif
        if (word(sch_arb_env, 8) == f3_et.node) {
            c3_acl_epoch_transition_begin();
            f3_et.removal = c3_rt_sched_remove(f3_et.node, 1u);
            c3_acl_epoch_transition_end();
        } else {
            f3_et.removal = 0u;
        }
        if (f3_et.removal || word(sch_arb_env, 8) == f3_et.node) {
            atomic_store(&fault, true);
        }
        event_storage[0].removal = f3_et.removal;
        event_storage[1].removal = f3_et.removal;
        atomic_store_explicit(&event_storage[0].eof, true, memory_order_release);
        atomic_store_explicit(&event_storage[1].eof, true, memory_order_release);
        f3_et.all_eof = true;
        if (status == 4u) {
            bool clean = !atomic_load(&fault) && !f3_et.removal && word(sch_arb_env, 8) != f3_et.node;
            atomic_store_explicit(&event_storage[0].retired, clean, memory_order_release);
            atomic_store_explicit(&event_storage[1].retired, clean, memory_order_release);
            f3_et.retired = clean;
            c3_acl_controller_noop_rx_retired(f3_et.node, clean);
        }
    }
    portEXIT_CRITICAL_SAFE(&mux);
}

static bool IRAM_ATTR f3_et_start_locked(uintptr_t node)
{
    if (!f3_et.bound || f3_et.active || !f3_et.cs_saved_valid || !node ||
        word(sch_arb_env, 8) != node || Q8(258) || Q8(256) != Q8(257)) {
        return false;
    }
    f3_et.saved_timgen = *(volatile uint32_t *)F3_ET_TIMGEN_ADDR;
    uint32_t tight = (f3_et.saved_timgen & ~((0x3ffu << 16) | 0x1ffu)) | F3_ET_TIMGEN_TIGHT;
    *(volatile uint32_t *)F3_ET_TIMGEN_ADDR = tight;
    *(volatile uint32_t *)0x60031000u &= ~(1u << 14);
    *(volatile uint32_t *)0x600310d0u = 0u;

    f3_et.node = node;
    f3_et.active = true;
    f3_et.all_eof = false;
    f3_et.retired = false;
    f3_et.done_count = 0u;
    f3_et.removal = UINT32_MAX;
    f3_et.bis_good[0] = false;
    f3_et.bis_good[1] = false;
    f3_et.bis_empty[0] = false;
    f3_et.bis_empty[1] = false;
    event_storage[0].object = node;
    event_storage[1].object = node;

    for (unsigned i = 0u; i < f3_et.total; ++i) {
        f3_et.slot_done[i] = false;
        unsigned cs_slot_idx = (i < f3_et.real_count) ? (1u + i) : 0u;
        volatile uint16_t *cs = f3_et.cs_ptr[cs_slot_idx];
        for (unsigned k = 0u; k < 45u; ++k) cs[k] = 0u;
        const f3_et_slot_cfg_t *sc = &f3_et.slots[i];
        cs[0] = 3u; /* FORMAT=3 (Slave ACL) */
        cs[1] = sc->act_id;
        cs[2] = 0x0005u; /* 2M TX & RX PHY */
        cs[6] = (uint16_t)(sc->aa & 0xffffu);
        cs[7] = (uint16_t)(sc->aa >> 16);
        cs[8] = (uint16_t)(sc->crc_init & 0xffffu);
        cs[9] = (uint16_t)((sc->crc_init >> 16) & 0xffu);
        cs[11] = sc->ch;
        cs[12] = 0x4000u; /* LAST_EMPTY */
        cs[13] = sc->rxwinsz;
        cs[16] = 1u; /* MAXEVTIME=1 */
        cs[20] = (uint16_t)expected_wire_bytes();

        f3_et.pushing_idx = (uint8_t)i;
        c3_acl_epoch_transition_begin();
        bool pushed = c3_rt_sched_prog_push(f3_et.prog[i]);
        c3_acl_epoch_transition_end();
        if (!pushed) {
            f3_et.pushing_idx = 0xffu;
            if (i == 0u) {
                *(volatile uint32_t *)F3_ET_TIMGEN_ADDR = f3_et.saved_timgen;
                f3_et.active = false;
            } else {
                f3_et.total = (uint8_t)i;
            }
            atomic_store(&fault, true);
            return false;
        }
    }
    f3_et.pushing_idx = 0xffu;
    atomic_store_explicit(&event_storage[0].published, true, memory_order_release);
    atomic_store_explicit(&event_storage[1].published, true, memory_order_release);
    return true;
}
#endif
#endif
#endif
static uint32_t IRAM_ATTR word(const uint8_t *p,unsigned n)
{ return *(volatile const uint32_t *)(p+n); }
static bool IRAM_ATTR owned(void)
{
    unsigned i=Q8(256),n=Q8(258);
    return atomic_load(&RX_CURRENT.published) && i<16u && n && n<=16u && Q8(16u*i+12u) &&
        word(sch_prog_env+16u*i,4)==program[0] && word(sch_prog_env+16u*i,8)==program[4];
}
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER || C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY
static bool IRAM_ATTR release_held_node(uintptr_t held,uintptr_t *deferred_slot)
{
    if(!held || word(sch_arb_env,8)!=held || Q8(258) || Q8(256)!=Q8(257) ||
       (*(volatile uint32_t *)0x60031000u&0x04000000u))return false;
    c3_acl_epoch_transition_begin();
#if C3_CIS_RE_RT_SCHED
    uint32_t remove_rc=c3_rt_sched_remove(held,1u);
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    uint32_t remove_rc=c3_sched_remove_native_dispatch((uint32_t)held,1u);
#else
    register uintptr_t a0 __asm__("a0")=held;
    register uintptr_t a1 __asm__("a1")=1u;
    __asm__ volatile("call __real_r_sch_arb_remove":"+r"(a0),"+r"(a1)::
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    uint32_t remove_rc=(uint32_t)a0; /* Save before any C call clobbers a0. */
#endif
    c3_acl_epoch_transition_end();
    bool clean=!remove_rc && word(sch_arb_env,8)==0u && !Q8(258);
    if(!clean)atomic_store(&fault,true);
    c3_acl_controller_noop_rx_retired(held,clean);
    if(clean && deferred_slot)*deferred_slot=0u;
    return clean;
}
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
static bool IRAM_ATTR release_held_tail(uintptr_t held)
{ return release_held_node(held,&deferred_tail); }
bool IRAM_ATTR c3_acl_controller_rx_pair_defer(uintptr_t tail)
{
    /* Caller established exact component node1 identity and CALLBACK state.
     * Keep first context immutable until the native end handler pops its head. */
    if(!tail || tail==RX_CURRENT.object || deferred_tail || !pair_has_tail || RX_CURRENT.selected_copy ||
       atomic_load(&fault) || atomic_load(&RX_CURRENT.retired) || !owned() || Q8(258)!=1u ||
       word(sch_arb_env,8)!=tail)return false;
    deferred_tail=tail;++tail_deferred;return true;
}
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
bool IRAM_ATTR c3_acl_controller_rx_chain_ready(void)
{
    return isr_chain_active && isr_chain_first_retired &&
        event_storage_index==1u && !atomic_load(&fault);
}
bool IRAM_ATTR c3_acl_controller_rx_chain_defer(uintptr_t tail)
{
    if(!tail || tail==event_storage[0].object || isr_chain_deferred || !isr_chain_active ||
       isr_chain_first_retired || atomic_load(&fault) || word(sch_arb_env,8)!=tail)return false;
    isr_chain_deferred=tail;++isr_chain_deferred_count;return true;
}
#endif
static bool IRAM_ATTR deadline(gptimer_handle_t t,const gptimer_alarm_event_data_t *d,void *arg)
{
    (void)t;(void)d;(void)arg;portENTER_CRITICAL_SAFE(&mux);
    if(!RX_CURRENT.object || atomic_load(&RX_CURRENT.eof))goto out;
    ++RX_CURRENT.alarms;
    uintptr_t arb=word(sch_arb_env,8);
    bool active_ok=arb==RX_CURRENT.object || c3_acl_controller_noop_is_own_node(arb);
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
    active_ok=active_ok || (deferred_tail && arb==deferred_tail);
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    active_ok=active_ok || (isr_chain_deferred && arb==isr_chain_deferred);
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
    active_ok=active_ok || (rmt_rec_deferred && arb==rmt_rec_deferred);
#endif
    if(!owned() || !active_ok){
        if(!stop_refused) {
            stop_head=owned();stop_arbiter=arb;stop_expected=RX_CURRENT.object;
            stop_queue=Q8(256)|((uint32_t)Q8(257)<<8)|((uint32_t)Q8(258)<<16);
        }
        ++stop_refused;atomic_store(&fault,true);goto out;
    }
    volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
    if(!(*mode&0x04000000u)){*mode|=0x04000000u;++RX_CURRENT.stops;}
out:
    portEXIT_CRITICAL_SAFE(&mux);return false;
}
#if C3_CIS_RE_RMT_SEQUENCER
static void IRAM_ATTR rmt_seq_hop_cb(unsigned hop_index,const c3_rmt_seq_hop_t *hop,
                                     unsigned loop_iter,void *ctx)
{
    (void)hop_index;(void)loop_iter;(void)ctx;
#if C3_CIS_RE_RMT_COPY_RECOVERY
    if(!hop)return;
    portENTER_CRITICAL_SAFE(&mux);
    uintptr_t arb=word(sch_arb_env,8);
    bool active_ok=arb==RX_CURRENT.object || c3_acl_controller_noop_is_own_node(arb) || (rmt_rec_deferred && arb==rmt_rec_deferred);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    active_ok=active_ok || (isr_chain_deferred && arb==isr_chain_deferred);
#endif
    unsigned rmt_bi=event_storage_index;
    bool fire_abort=false;
    if(rmt_rec_ilv.active) {
        fire_abort=c3_rmt_ilv_on_hop(&rmt_rec_ilv,rmt_rec_state,hop->tag);
    } else if(rmt_bi<2u) {
        fire_abort=c3_rmt_rec_on_hop(&rmt_rec_state[rmt_bi],&rmt_rec_plan[rmt_bi],hop->tag)==C3_RMT_REC_ACT_ABORT_RX;
    }
    if(fire_abort && !atomic_load(&RX_CURRENT.eof) && owned() && active_ok) {
        volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
        if(!(*mode&0x04000000u)){*mode|=0x04000000u;++RX_CURRENT.stops;}
    }
    portEXIT_CRITICAL_SAFE(&mux);
#else
    (void)hop;
#endif
}
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
bool IRAM_ATTR c3_acl_controller_rx_rmt_copy_defer(unsigned bi,unsigned copy_idx,uintptr_t node)
{
    if(!node || bi>=2u || copy_idx==0u || copy_idx>=3u || rmt_rec_deferred ||
       event_storage_index!=bi || !rmt_rec_state[bi].active || rmt_rec_multi_count[bi]<3u ||
       atomic_load(&fault) || !owned() || Q8(258)!=1u ||
       word(sch_arb_env,8)!=node)return false;
    rmt_rec_deferred=node;rmt_rec_deferred_copy=(uint8_t)copy_idx;
    return true;
}
bool IRAM_ATTR c3_acl_controller_rx_rmt_copy_should_run(unsigned bi,unsigned copy_idx,uintptr_t node)
{
    if(!node || bi>=2u || copy_idx==0u || copy_idx>=3u || atomic_load(&fault))return false;
    uint32_t c,f;c3_bt_probe_time_read(&c,&f);
    uint64_t now=(uint64_t)c*625u+f;
    uint64_t target=(uint64_t)word((const uint8_t *)node,4)*625u+word((const uint8_t *)node,8);
    uint64_t lead=target>=now?(target-now):(C3_BT_CLOCK_WRAP_HUS-(now-target));
    bool lead_ok=lead>=C3_BIS_RX_PUSH_MIN_LEAD_HUS && lead<C3_BT_CLOCK_WRAP_HUS/2u;
    bool run=false;
    portENTER_CRITICAL_SAFE(&mux);
    if(rmt_rec_multi_count[bi]>=3u && rmt_rec_plan[bi].valid) {
        bool was_finished=rmt_rec_state[bi].finished;
        c3_rmt_rec_action_t act=c3_rmt_rec_on_slot_start(&rmt_rec_state[bi],&rmt_rec_plan[bi],(uint8_t)copy_idx,lead_ok);
        if(act==C3_RMT_REC_ACT_NONE) {
            if(event_storage_index==bi) {
                if(rmt_rec_state[bi].last_em_idx!=copy_idx) {
                    if(!apply_rmt_em_step(bi,rmt_rec_state[bi].last_em_idx,(uint8_t)copy_idx)) {
                        atomic_store(&fault,true);portEXIT_CRITICAL_SAFE(&mux);return false;
                    }
                    c3_rmt_rec_note_em_armed(&rmt_rec_state[bi],(uint8_t)copy_idx);
                }
                clear_rx_record(bi);
                event_storage[bi].selected_copy=rmt_rec_plan[bi].copy_indices[copy_idx];
                event_storage[bi].selected_channel=rmt_rec_plan[bi].channels[copy_idx];
                ++attempt;
                run=true;
            }
        } else if(!was_finished && rmt_rec_state[bi].finished) {
            c3_rmt_seq_stop();
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(bi==0u && isr_chain_active && !isr_chain_first_retired &&
               event_storage_index==0u && !atomic_load(&fault)) {
                bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==node;
                if(!quiet || gptimer_set_alarm_action(timer,NULL)!=ESP_OK ||
                   !c3_coex_bis_rearm_apply(&rmt_rec_chain_em[rmt_rec_state[0].last_em_idx])) {
                    atomic_store(&fault,true);
                } else {
                    isr_chain_first_retired=true;++isr_chain_switches;
                    event_storage_index=1u;++attempt;
                }
            } else if(timer && (bi==1u || !isr_chain_active)) {
                (void)gptimer_set_alarm_action(timer,NULL);
            }
#else
            if(timer)(void)gptimer_set_alarm_action(timer,NULL);
#endif
        }
    }
    portEXIT_CRITICAL_SAFE(&mux);
    return run;
}
bool IRAM_ATTR c3_acl_controller_rx_interleaved_defer(unsigned slot,uintptr_t node)
{
    if(!node || !rmt_rec_ilv.active || slot==0u || slot>=rmt_rec_ilv.slot_count ||
       rmt_rec_deferred || atomic_load(&fault) || !owned() || Q8(258)!=1u ||
       word(sch_arb_env,8)!=node)return false;
    rmt_rec_deferred=node;rmt_rec_deferred_copy=(uint8_t)slot;
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    ++isr_chain_deferred_count;
#endif
    return true;
}
void IRAM_ATTR c3_acl_controller_rx_interleaved_canceled(unsigned slot)
{
    portENTER_CRITICAL_SAFE(&mux);
    if(rmt_rec_ilv.active && slot<rmt_rec_ilv.slot_count) {
        c3_rmt_ilv_on_slot_cancel(&rmt_rec_ilv,rmt_rec_state,(uint8_t)slot);
    }
    portEXIT_CRITICAL_SAFE(&mux);
}
bool IRAM_ATTR c3_acl_controller_rx_interleaved_should_run(unsigned slot,uintptr_t node)
{
    if(!node || !rmt_rec_ilv.active || slot>=rmt_rec_ilv.slot_count ||
       atomic_load(&fault))return false;
    uint32_t c,f;c3_bt_probe_time_read(&c,&f);
    uint64_t now=(uint64_t)c*625u+f;
    uint64_t target=(uint64_t)word((const uint8_t *)node,4)*625u+word((const uint8_t *)node,8);
    uint64_t lead=target>=now?(target-now):(C3_BT_CLOCK_WRAP_HUS-(now-target));
    bool lead_ok=lead>=C3_BIS_RX_PUSH_MIN_LEAD_HUS && lead<C3_BT_CLOCK_WRAP_HUS/2u;
    bool run=false;
    portENTER_CRITICAL_SAFE(&mux);
    uint8_t from_em=0u;
    c3_rmt_rec_action_t act=c3_rmt_ilv_on_slot_start(&rmt_rec_ilv,rmt_rec_state,(uint8_t)slot,lead_ok,&from_em);
    if(act==C3_RMT_REC_ACT_NONE) {
        if(slot==0u && event_storage_index==0u) {
            rmt_rec_ilv.active_slot=0u;
            run=true;
        }
    } else if(act==C3_RMT_REC_ACT_REARM_NEXT) {
        bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==node;
        unsigned step_idx=c3_rmt_ilv_em_index(from_em,(uint8_t)slot);
        if(!quiet || step_idx>=C3_RMT_ILV_EM_STEPS ||
           !c3_coex_bis_rearm_apply(&rmt_rec_ilv_em[step_idx])) {
            atomic_store(&fault,true);portEXIT_CRITICAL_SAFE(&mux);return false;
        }
        unsigned bi=rmt_rec_ilv.slot_bis[slot];
        uint8_t ci=rmt_rec_ilv.slot_copy[slot];
        c3_rmt_ilv_note_em_armed(&rmt_rec_ilv,rmt_rec_state,(uint8_t)slot);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        if(event_storage_index!=bi)++isr_chain_switches;
#endif
        event_storage_index=bi;
        clear_rx_record(bi);
        event_storage[bi].selected_copy=ci;
        event_storage[bi].selected_channel=event_storage[bi].plan.channel[ci];
        rmt_rec_ilv.active_slot=(uint8_t)slot;
        ++attempt;
        run=true;
    }
    portEXIT_CRITICAL_SAFE(&mux);
    return run;
}
#endif
static void IRAM_ATTR frame(uintptr_t coarse,uintptr_t token,uintptr_t status)
{
    (void)coarse;portENTER_CRITICAL_SAFE(&mux);++RX_CURRENT.frames;RX_CURRENT.last_status=status;
    bool attributed=word(sch_arb_env,8)==RX_CURRENT.object ||
        c3_acl_controller_noop_is_own_node(word(sch_arb_env,8));
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
    attributed=attributed || (deferred_tail && word(sch_arb_env,8)==deferred_tail);
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    attributed=attributed || (isr_chain_deferred && word(sch_arb_env,8)==isr_chain_deferred);
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
    attributed=attributed || (rmt_rec_deferred && word(sch_arb_env,8)==rmt_rec_deferred);
#endif
    if(token!=program[4] || !owned() || !attributed
#if C3_CIS_RE_ACL_CONTROLLER_BIS
       || status>2u
#else
       || status>1u
#endif
    ) {
        /* Unexpected RX/error callbacks are retained for analysis, never freed
         * using an assumed descriptor owner. This unmatched-source test expects EOF. */
        atomic_store(&fault,true);goto out;
    }
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    if(!drain_rx()){atomic_store(&fault,true);goto out;}
    if(status==2u) {
#if C3_CIS_RE_ACL_STREAM_EARLY_END
        if(RX_CURRENT.copied && attributed) {
            /* owned() and active-object identity were checked above. Same
             * qualified bit26 stop as deadline; no descriptor or queue reset. */
            volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
            if(!(*mode&0x04000000u)){*mode|=0x04000000u;++RX_CURRENT.stops;++RX_CURRENT.packet_ends;}
        }
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
        bis_prof.cyc[1]=esp_cpu_get_cycle_count();
#endif
        goto out;
    }
#endif
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.remove_before=word(sch_arb_env,8);
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
    bis_prof.cyc[3]=esp_cpu_get_cycle_count();
#endif
    if(word(sch_arb_env,8)==RX_CURRENT.object) {
        c3_acl_epoch_transition_begin();
#if C3_CIS_RE_RT_SCHED
        RX_CURRENT.removal=c3_rt_sched_remove(RX_CURRENT.object,1u);
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
        RX_CURRENT.removal=c3_sched_remove_native_dispatch((uint32_t)RX_CURRENT.object,1u);
#else
        register uintptr_t a0 __asm__("a0")=RX_CURRENT.object;
        register uintptr_t a1 __asm__("a1")=1u;
        __asm__ volatile("call __real_r_sch_arb_remove":"+r"(a0),"+r"(a1)::
            "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
        RX_CURRENT.removal=a0;
#endif
        c3_acl_epoch_transition_end();
    } else {
        RX_CURRENT.removal=0u;
    }
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.remove_after=word(sch_arb_env,8);
    RX_CURRENT.receipt.remove_rc=RX_CURRENT.removal;
    RX_CURRENT.receipt_mask|=2u;
#endif
    if(RX_CURRENT.removal || word(sch_arb_env,8)==RX_CURRENT.object)atomic_store(&fault,true);
#if C3_CIS_RE_RMT_COPY_RECOVERY || C3_CIS_RE_RMT_WATCHDOG
    bool wdog_pkt_good=(RX_CURRENT.copied==atomic_load_explicit(&expected_frame_bytes,memory_order_acquire)) && !RX_CURRENT.bad;
#endif
#if C3_CIS_RE_RMT_WATCHDOG
    if(wdog_pkt_good)c3_rmt_wdog_pet();
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
    unsigned rmt_bi=event_storage_index;
    bool disarm_timer=true;
    if(rmt_rec_ilv.active) {
        c3_rmt_seq_stop();
        rmt_rec_ilv_cancel_pending=c3_rmt_ilv_on_eof(&rmt_rec_ilv,rmt_rec_state,
            wdog_pkt_good,&rmt_rec_ilv_cancel_bis);
    } else {
        if(rmt_bi<2u && rmt_rec_state[rmt_bi].active) {
            if(c3_rmt_rec_on_copy_eof(&rmt_rec_state[rmt_bi],&rmt_rec_plan[rmt_bi],wdog_pkt_good)==C3_RMT_REC_ACT_STOP_AND_DONE)
                c3_rmt_seq_stop();
        }
        disarm_timer = !(rmt_bi<2u && rmt_rec_state[rmt_bi].active && !rmt_rec_state[rmt_bi].finished);
    }
#else
    bool disarm_timer = true;
#endif
    if(disarm_timer && timer)(void)gptimer_set_alarm_action(timer,NULL);
    atomic_store_explicit(&RX_CURRENT.eof,true,memory_order_release);
out:
    portEXIT_CRITICAL_SAFE(&mux);
}
bool c3_acl_controller_rx_prepare(void)
{
    if(timer || RX_CURRENT.object)return false;
    gptimer_config_t cfg={.clk_src=GPTIMER_CLK_SRC_DEFAULT,.direction=GPTIMER_COUNT_UP,.resolution_hz=1000000};
#if C3_CIS_RE_IRQ_PRIORITY_SHAPING
    cfg.intr_priority=3;
#endif
    if(gptimer_new_timer(&cfg,&timer)!=ESP_OK)return false;
    const gptimer_event_callbacks_t cb={.on_alarm=deadline};
    bool ok=gptimer_register_event_callbacks(timer,&cb,NULL)==ESP_OK &&
        gptimer_enable(timer)==ESP_OK && gptimer_start(timer)==ESP_OK;
#if C3_CIS_RE_IRQ_PRIORITY_SHAPING
    if(ok)c3_intr_priority_log_snapshot();
#endif
#if C3_CIS_RE_RMT_SEQUENCER
    if(ok)(void)c3_rmt_seq_init(-1,rmt_seq_hop_cb,NULL);
#endif
#if C3_CIS_RE_RMT_WATCHDOG
    if(ok)(void)c3_rmt_wdog_init(-1,NULL,NULL);
#endif
    return ok;
}
#if C3_CIS_RE_RMT_COPY_RECOVERY
static uint32_t IRAM_ATTR rmt_rec_rx_deadline_us(void)
{
    uint32_t air = (11u + expected_wire_bytes()) * 4u + 86u;
    if (air < 250u) air = 250u;
    if (air > C3_RMT_REC_DEFAULT_RX_DEADLINE_US) air = C3_RMT_REC_DEFAULT_RX_DEADLINE_US;
    return air;
}
#endif
static bool IRAM_ATTR start_locked(uintptr_t node)
{
    if(!timer || RX_CURRENT.object || !node || word(sch_arb_env,8)!=node || Q8(258) || Q8(256)!=Q8(257))return false;
    RX_CURRENT.object=node;unsigned slot=Q8(257);if(slot>=16u)return false;
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt_mask=0;
    RX_CURRENT.receipt.object=node;
    RX_CURRENT.receipt.publication_slot=(uint8_t)slot;
    RX_CURRENT.receipt.publish_before=(c3_queue_retirement_t){Q8(256),Q8(257),Q8(258),Q8(slot*16u+12u)};
    RX_CURRENT.receipt.request.start_hus=(uint64_t)word((const uint8_t *)node,4)*625u+word((const uint8_t *)node,8);
    RX_CURRENT.receipt.request.duration_hus=word((const uint8_t *)node,16);
    RX_CURRENT.receipt.request.priority=(uint8_t)(word((const uint8_t *)node,20)>>16);
#endif
#if C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE
    c3_acl_boundary_bis(1u,node);
#endif
    program[0]=(uintptr_t)frame;program[1]=word((const uint8_t *)node,4);
    program[2]=word((const uint8_t *)node,8);program[3]=C3_CIS_RE_ACL_CONTROLLER_BIS?((C3_CIS_RE_RMT_COPY_RECOVERY && C3_CIS_RE_ACL_STREAM_EARLY_END)?2000u:2600u):2000u;program[4]=TOKEN+attempt;
    ((uint8_t *)program)[20]=5;((uint8_t *)program)[23]=15;
    ((uint8_t *)program)[24]=(uint8_t)RX_BACKING_ACTIVITY;((uint8_t *)program)[26]=1;
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.expected_callback=program[0];RX_CURRENT.receipt.expected_token=program[4];
#endif
    c3_acl_epoch_transition_begin();
#if C3_CIS_RE_RT_SCHED
    const bool pushed = c3_rt_sched_prog_push(program);
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    const bool pushed = c3_sched_program_guard_submit(program) == C3_SCHED_PUSH_CONFIRMED;
#else
    (void)__real_r_sch_prog_push((uintptr_t)program);
#endif
    c3_acl_epoch_transition_end();
#if C3_CIS_RE_RT_SCHED || C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    if (!pushed) {
        atomic_store(&fault,true);
        return false;
    }
#endif
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.publish_after=(c3_queue_retirement_t){Q8(256),Q8(257),Q8(258),Q8(slot*16u+12u)};
    RX_CURRENT.receipt.published_callback=word(sch_prog_env+slot*16u,4);
    RX_CURRENT.receipt.published_token=word(sch_prog_env+slot*16u,8);
    RX_CURRENT.receipt_mask|=1u;
#endif
    if(!Q8(slot*16u+12u) || word(sch_prog_env+slot*16u,4)!=program[0] ||
       word(sch_prog_env+slot*16u,8)!=program[4]){atomic_store(&fault,true);return false;}
    atomic_store_explicit(&RX_CURRENT.published,true,memory_order_release);
    uint32_t c,f,delay;uint64_t count;c3_bt_probe_time_read(&c,&f);
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.callback_coarse=c;RX_CURRENT.receipt.callback_fine=f;
    RX_CURRENT.receipt.prog_delay=rwip_prog_delay;RX_CURRENT.receipt_mask|=16u;
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
    if(gptimer_get_raw_count(timer,&count)!=ESP_OK){atomic_store(&fault,true);return false;}
    bool rmt_timer_armed=false;
    unsigned rmt_bi=event_storage_index;
    if(rmt_rec_ilv.active) {
        c3_rmt_ilv_on_rf_start(&rmt_rec_ilv,rmt_rec_state,rmt_rec_ilv.active_slot);
        uint32_t lead_pkt_us=0u;
        if(c3_rx_deadline_delay_us(c,f,program[1],program[2],C3_BIS_RX_PRE_START_US,&lead_pkt_us)) {
            uint32_t rx_deadline=rmt_rec_rx_deadline_us();
            RX_CURRENT.deadline_alarm_count=count+lead_pkt_us+rx_deadline+400u;
            gptimer_alarm_config_t alarm={.alarm_count=RX_CURRENT.deadline_alarm_count};
            if(gptimer_set_alarm_action(timer,&alarm)!=ESP_OK){atomic_store(&fault,true);return false;}
            const c3_rmt_seq_hop_t hop={
                .delay_us=lead_pkt_us+rx_deadline,
                .tag=(uint16_t)(C3_RMT_REC_TAG_DEADLINE_BASE|rmt_rec_ilv.active_slot),
                .bis=event_storage[rmt_bi].plan.bis_index,
                .copy=event_storage[rmt_bi].selected_copy,
                .channel=event_storage[rmt_bi].selected_channel,
            };
            if(!c3_rmt_seq_build_program(&hop,1u,1u,&rmt_shot_prog) ||
               !c3_rmt_seq_start(&rmt_shot_prog)){atomic_store(&fault,true);return false;}
            rmt_timer_armed=true;
        }
    } else if(rmt_bi<2u && rmt_rec_multi_count[rmt_bi]>=3u) {
        uint32_t lead_pkt_us=0u;
        if(c3_rx_deadline_delay_us(c,f,program[1],program[2],C3_BIS_RX_PRE_START_US,&lead_pkt_us)) {
            uint32_t rx_deadline=rmt_rec_rx_deadline_us();
            if(!rmt_rec_state[rmt_bi].active) {
                if(c3_rmt_copy_recovery_build(&event_storage[rmt_bi].plan,0u,lead_pkt_us,
                       rx_deadline,&rmt_rec_plan[rmt_bi])) {
                    c3_rmt_rec_begin(&rmt_rec_state[rmt_bi],&rmt_rec_plan[rmt_bi]);
                    RX_CURRENT.deadline_alarm_count=count+rmt_rec_plan[rmt_bi].safety_timeout_us;
                    gptimer_alarm_config_t alarm={.alarm_count=RX_CURRENT.deadline_alarm_count};
                    if(gptimer_set_alarm_action(timer,&alarm)!=ESP_OK){atomic_store(&fault,true);return false;}
                }
            }
            if(rmt_rec_state[rmt_bi].active) {
                const c3_rmt_seq_hop_t hop={
                    .delay_us=lead_pkt_us+rx_deadline,
                    .tag=(uint16_t)(C3_RMT_REC_TAG_DEADLINE_BASE|rmt_rec_state[rmt_bi].active_idx),
                    .bis=event_storage[rmt_bi].plan.bis_index,
                    .copy=rmt_rec_plan[rmt_bi].copy_indices[rmt_rec_state[rmt_bi].active_idx],
                    .channel=rmt_rec_plan[rmt_bi].channels[rmt_rec_state[rmt_bi].active_idx],
                };
                if(!c3_rmt_seq_build_program(&hop,1u,1u,&rmt_shot_prog) ||
                   !c3_rmt_seq_start(&rmt_shot_prog)){atomic_store(&fault,true);return false;}
                rmt_timer_armed=true;
            }
        }
    }
    if(!rmt_timer_armed) {
        if(!c3_rx_deadline_delay_us(c,f,program[1],program[2],BUDGET_US,&delay)){atomic_store(&fault,true);return false;}
        RX_CURRENT.deadline_alarm_count=count+delay;
        gptimer_alarm_config_t alarm={.alarm_count=RX_CURRENT.deadline_alarm_count};
        if(gptimer_set_alarm_action(timer,&alarm)!=ESP_OK){atomic_store(&fault,true);return false;}
    }
#else
    if(!c3_rx_deadline_delay_us(c,f,program[1],program[2],BUDGET_US,&delay) ||
       gptimer_get_raw_count(timer,&count)!=ESP_OK){atomic_store(&fault,true);return false;}
    RX_CURRENT.deadline_alarm_count=count+delay;
    gptimer_alarm_config_t alarm={.alarm_count=RX_CURRENT.deadline_alarm_count};
    if(gptimer_set_alarm_action(timer,&alarm)!=ESP_OK){atomic_store(&fault,true);return false;}
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
    bis_prof.pkt_hus=((uint64_t)program[1]*625u+program[2]+C3_BIS_RX_PRE_START_HUS)%C3_BT_CLOCK_WRAP_HUS;
    for(unsigned i=1u;i<7u;++i)bis_prof.cyc[i]=0u;
    bis_prof.cyc[0]=esp_cpu_get_cycle_count();
    bis_prof.armed=true;
#endif
#if C3_CIS_RE_RMT_SEQUENCER && !C3_CIS_RE_RMT_COPY_RECOVERY
    if(event_storage_index==0u && rmt_seq_prog.valid)(void)c3_rmt_seq_start(&rmt_seq_prog);
#endif
    return true;
}
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT || C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY || C3_CIS_RE_STANDALONE_STREAM
bool IRAM_ATTR c3_acl_controller_rx_unpublished(void)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if(f3_et.active)return false;
#endif
    if(!timer || RX_CURRENT.object || atomic_load(&RX_CURRENT.published) || atomic_load(&fault) ||
       Q8(258) || Q8(256)!=Q8(257))return false;
    for(unsigned i=0;i<16u;++i) {
        if(Q8(16u*i+12u)) {
            uint32_t cb=word(sch_prog_env+16u*i,4);
            if(cb==(uintptr_t)frame
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
               || cb==(uintptr_t)f3_et_frame
#endif
            )return false;
        }
    }
    return true;
}
#endif
bool IRAM_ATTR c3_acl_controller_rx_start(uintptr_t node)
{
    portENTER_CRITICAL_SAFE(&mux);
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    bool ok=f3_et.bound?f3_et_start_locked(node):start_locked(node);
#else
    bool ok=start_locked(node);
#endif
    portEXIT_CRITICAL_SAFE(&mux);return ok;
}
unsigned IRAM_ATTR c3_acl_controller_rx_end_before(void)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if(f3_et.active)return F3_ET_END_TICKET;
#endif
    if(!owned())return 0;
    RX_CURRENT.pop_slot=Q8(256);RX_CURRENT.pop_count=Q8(258);RX_CURRENT.pop_producer=Q8(257);
    RX_CURRENT.pop_valid=Q8(RX_CURRENT.pop_slot*16u+12u);
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.pop_slot=(uint8_t)RX_CURRENT.pop_slot;
    RX_CURRENT.receipt.pop_before=(c3_queue_retirement_t){RX_CURRENT.pop_slot,RX_CURRENT.pop_producer,RX_CURRENT.pop_count,RX_CURRENT.pop_valid};
    RX_CURRENT.receipt.pop_callback=word(sch_prog_env+RX_CURRENT.pop_slot*16u,4);
    RX_CURRENT.receipt.pop_token=word(sch_prog_env+RX_CURRENT.pop_slot*16u,8);
    RX_CURRENT.receipt_mask|=4u;
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
    bis_prof.cyc[2]=esp_cpu_get_cycle_count();
#endif
    return event_storage_index+1u;
}
void IRAM_ATTR c3_acl_controller_rx_end_after(unsigned ticket)
{
    if(!ticket)return;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if(ticket==F3_ET_END_TICKET) {
        if(!f3_et.active || !f3_et.all_eof)return;
        bool clean=!atomic_load(&fault) && !f3_et.removal &&
            Q8(258)==0u && word(sch_arb_env,8)!=f3_et.node;
        atomic_store_explicit(&event_storage[0].retired,clean,memory_order_release);
        atomic_store_explicit(&event_storage[1].retired,clean,memory_order_release);
        f3_et.retired=clean;
        if(!clean)atomic_store(&fault,true);
        c3_acl_controller_noop_rx_retired(f3_et.node,clean);
        return;
    }
#endif
    /* The wrapper's receipt belongs to this software record. A record switch
     * before the matching native-pop receipt must fail closed. */
    if(ticket!=event_storage_index+1u){atomic_store(&fault,true);return;}
    c3_queue_retirement_t before={RX_CURRENT.pop_slot,RX_CURRENT.pop_producer,RX_CURRENT.pop_count,RX_CURRENT.pop_valid};
    c3_queue_retirement_t after={Q8(256),Q8(257),Q8(258),Q8(RX_CURRENT.pop_slot*16u+12u)};
    bool clean=atomic_load(&RX_CURRENT.eof) && !atomic_load(&fault) && !RX_CURRENT.removal &&
        c3_queue_retirement_matches(before,after) && word(sch_arb_env,8)!=RX_CURRENT.object &&
        !(*(volatile uint32_t *)0x60031000u&0x04000000u);
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    RX_CURRENT.receipt.pop_after=after;RX_CURRENT.receipt_mask|=8u;
#endif
    atomic_store_explicit(&RX_CURRENT.retired,clean,memory_order_release);
#if C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE
    if(clean)c3_acl_boundary_bis(2u,RX_CURRENT.object);
#endif
    if(!clean)atomic_store(&fault,true);
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
    if(clean){bis_prof.cyc[4]=esp_cpu_get_cycle_count();bis_prof.alarms_total+=RX_CURRENT.alarms;}
#endif
    c3_acl_controller_noop_rx_retired(RX_CURRENT.object,clean);
#if C3_CIS_RE_RMT_COPY_RECOVERY
    if(clean && rmt_rec_ilv.active) {
        if(rmt_rec_ilv_cancel_pending) {
            rmt_rec_ilv_cancel_pending=false;
            unsigned canceled=0u;
            if(!c3_acl_controller_noop_cancel_pending_rmt_copies_for(rmt_rec_ilv_cancel_bis,&canceled)) {
                atomic_store(&fault,true);return;
            }
            if(canceled)c3_rmt_rec_note_canceled(&rmt_rec_state[rmt_rec_ilv_cancel_bis],canceled);
        }
        uintptr_t held_slot_node=rmt_rec_deferred;
        uint8_t held_slot=rmt_rec_deferred_copy;
        if(held_slot_node) {
            rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
            uint32_t c,f;c3_bt_probe_time_read(&c,&f);
            uint64_t now=(uint64_t)c*625u+f;
            uint64_t target=(uint64_t)word((const uint8_t *)held_slot_node,4)*625u+
                            word((const uint8_t *)held_slot_node,8);
            uint64_t lead=target>=now?(target-now):(C3_BT_CLOCK_WRAP_HUS-(now-target));
            bool lead_ok=lead>=C3_BIS_RX_PUSH_MIN_LEAD_HUS && lead<C3_BT_CLOCK_WRAP_HUS/2u;
            uint8_t from_em=0u;
            c3_rmt_rec_action_t slot_act=c3_rmt_ilv_on_slot_start(&rmt_rec_ilv,rmt_rec_state,
                held_slot,lead_ok,&from_em);
            if(slot_act==C3_RMT_REC_ACT_REARM_NEXT) {
                bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==held_slot_node;
                unsigned step_idx=c3_rmt_ilv_em_index(from_em,held_slot);
                if(!quiet || step_idx>=C3_RMT_ILV_EM_STEPS ||
                   !c3_coex_bis_rearm_apply(&rmt_rec_ilv_em[step_idx])) {
                    atomic_store(&fault,true);return;
                }
                unsigned hbi=rmt_rec_ilv.slot_bis[held_slot];
                uint8_t hci=rmt_rec_ilv.slot_copy[held_slot];
                c3_rmt_ilv_note_em_armed(&rmt_rec_ilv,rmt_rec_state,held_slot);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
                if(event_storage_index!=hbi)++isr_chain_switches;
                ++isr_chain_resumed;
#endif
                event_storage_index=hbi;
                clear_rx_record(hbi);
                event_storage[hbi].selected_copy=hci;
                event_storage[hbi].selected_channel=event_storage[hbi].plan.channel[hci];
                rmt_rec_ilv.active_slot=held_slot;
                ++attempt;
                if(!start_locked(held_slot_node))atomic_store(&fault,true);
                return;
            }
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            if(!lead_ok)++isr_chain_late;
#endif
            if(!release_held_node(held_slot_node,NULL))atomic_store(&fault,true);
        }
        return;
    }
    unsigned rmt_bi=event_storage_index;
    if(clean && rmt_bi<2u && rmt_rec_multi_count[rmt_bi]>=3u && rmt_rec_state[rmt_bi].active) {
        uintptr_t held_copy=rmt_rec_deferred;
        uint8_t held_idx=rmt_rec_deferred_copy;
        uint8_t next_idx=0u,from_em=0u;
        c3_rmt_rec_action_t act=c3_rmt_rec_on_copy_retired(&rmt_rec_state[rmt_bi],&rmt_rec_plan[rmt_bi],&next_idx,&from_em);
        if(act==C3_RMT_REC_ACT_REARM_NEXT) {
            bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==held_copy;
            if(!quiet || !apply_rmt_em_step(rmt_bi,from_em,next_idx)) {
                atomic_store(&fault,true);return;
            }
            c3_rmt_rec_note_em_armed(&rmt_rec_state[rmt_bi],next_idx);
            if(held_copy) {
                rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
                uint32_t c,f;c3_bt_probe_time_read(&c,&f);
                uint64_t now=(uint64_t)c*625u+f;
                uint64_t target=(uint64_t)word((const uint8_t *)held_copy,4)*625u+word((const uint8_t *)held_copy,8);
                uint64_t lead=target>=now?(target-now):(C3_BT_CLOCK_WRAP_HUS-(now-target));
                bool lead_ok=lead>=C3_BIS_RX_PUSH_MIN_LEAD_HUS && lead<C3_BT_CLOCK_WRAP_HUS/2u;
                c3_rmt_rec_action_t slot_act=c3_rmt_rec_on_slot_start(&rmt_rec_state[rmt_bi],&rmt_rec_plan[rmt_bi],held_idx,lead_ok);
                if(slot_act==C3_RMT_REC_ACT_NONE) {
                    clear_rx_record(rmt_bi);
                    event_storage[rmt_bi].selected_copy=rmt_rec_plan[rmt_bi].copy_indices[next_idx];
                    event_storage[rmt_bi].selected_channel=rmt_rec_plan[rmt_bi].channels[next_idx];
                    ++attempt;
                    if(!start_locked(held_copy))atomic_store(&fault,true);
                    return;
                }
                if(!release_held_node(held_copy,NULL)){atomic_store(&fault,true);return;}
                if(!rmt_rec_state[rmt_bi].finished)return;
                c3_rmt_seq_stop();
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
                if(timer && (rmt_bi==1u || !isr_chain_active))(void)gptimer_set_alarm_action(timer,NULL);
#else
                if(timer)(void)gptimer_set_alarm_action(timer,NULL);
#endif
            } else {
                return;
            }
        } else {
            if(held_copy) {
                (void)c3_rmt_rec_on_slot_start(&rmt_rec_state[rmt_bi],&rmt_rec_plan[rmt_bi],held_idx,true);
                rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
                if(!release_held_node(held_copy,NULL)){atomic_store(&fault,true);return;}
            }
            unsigned canceled=0u;
            if(!c3_acl_controller_noop_cancel_pending_rmt_copies_for(rmt_bi,&canceled)) {
                atomic_store(&fault,true);return;
            }
            if(canceled)c3_rmt_rec_note_canceled(&rmt_rec_state[rmt_bi],canceled);
        }
    }
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    if(clean && event_storage_index==0u && isr_chain_active) {
        uintptr_t held=isr_chain_deferred;
        bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==held;
#if C3_CIS_RE_RMT_COPY_RECOVERY
        c3_bis_isr_rearm_t *chain_plan=(rmt_rec_multi_count[0]>=3u)?
            &rmt_rec_chain_em[rmt_rec_state[0].last_em_idx]:&isr_chain_rearm;
#else
        c3_bis_isr_rearm_t *chain_plan=&isr_chain_rearm;
#endif
        if(!quiet || gptimer_set_alarm_action(timer,NULL)!=ESP_OK ||
           !c3_coex_bis_rearm_apply(chain_plan)) {
            atomic_store(&fault,true);return;
        }
        isr_chain_first_retired=true;++isr_chain_switches;
        event_storage_index=1u;++attempt;
        if(held) {
            uint32_t c,f;c3_bt_probe_time_read(&c,&f);
            uint64_t now=(uint64_t)c*625u+f;
            uint64_t target=(uint64_t)word((const uint8_t *)held,4)*625u+word((const uint8_t *)held,8);
            uint64_t lead=target>=now?(target-now):(C3_BT_CLOCK_WRAP_HUS-(now-target));
            isr_chain_deferred=0u;
            if(lead<500u || lead>=C3_BT_CLOCK_WRAP_HUS/2u) {
                ++isr_chain_late;
                isr_chain_second_skipped_late=true;
#if C3_CIS_RE_RMT_COPY_RECOVERY
                if(rmt_rec_multi_count[1]>=3u) {
                    unsigned canceled_bis2=0u;
                    if(!c3_acl_controller_noop_cancel_pending_rmt_copies_for(1u,&canceled_bis2)) {
                        atomic_store(&fault,true);return;
                    }
                    if(canceled_bis2)c3_rmt_rec_note_canceled(&rmt_rec_state[1],canceled_bis2);
                }
#endif
                if(!release_held_node(held,NULL))atomic_store(&fault,true);
                return;
            }
            if(start_locked(held))++isr_chain_resumed;
            else atomic_store(&fault,true);
        }
        return;
    }
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
    if(clean && RX_CURRENT.selected_copy==0u && pair_has_tail) {
        /* No task round trip or new insertion: tail node and channel switch
         * were prepared before either event. Exact native pop above is required. */
        uintptr_t held=0u;
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
        held=deferred_tail;
#endif
        bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==held;
        bool good=RX_CURRENT.copied==atomic_load_explicit(&expected_frame_bytes,memory_order_acquire) && !RX_CURRENT.bad;
        if(!quiet || (!good && (RX_CURRENT.alarms!=1u || RX_CURRENT.copied)) ||
           gptimer_set_alarm_action(timer,NULL)!=ESP_OK) {
            atomic_store(&fault,true);return;
        }
        pair_first_packets=RX_CURRENT.packets;pair_first_alarms=RX_CURRENT.alarms;pair_first_stops=RX_CURRENT.stops;
        pair_first_retired=true;
        if(good) {
            /* Keep the first immutable payload/receipt. Tail's already queued
             * callback will retire its reservation without programming RF. */
            pair_skip_tail=true;
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
            if(held) {
                /* Release only the exact already-dispatched held tail. No RF. */
                if(release_held_tail(held))++tail_skipped;
                else atomic_store(&fault,true);
            }
#endif
            return;
        }
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
        if(held) {
            uint32_t c,f;c3_bt_probe_time_read(&c,&f);
            uint64_t now=(uint64_t)c*625u+f;
            uint64_t target=(uint64_t)word((const uint8_t *)held,4)*625u+word((const uint8_t *)held,8);
            uint64_t lead=(target+C3_BT_CLOCK_WRAP_HUS-now)%C3_BT_CLOCK_WRAP_HUS;
            /* Native BLE push requires350HUS; retain additional150HUS here.
             * Missed lead retires only the unprogrammed held tail; never program stale RF. */
            if(lead<500u || lead>=C3_BT_CLOCK_WRAP_HUS/2u) {
                ++tail_late;
                /* First was exactly retired; tail has never been programmed.
                 * Drop this opportunity without RF, retain a missing receipt. */
                if(!release_held_tail(held))atomic_store(&fault,true);
                return;
            }
        }
#endif
        if(!c3_coex_channel_switch_apply(&pair_channel)){atomic_store(&fault,true);return;}
        /* First event is now exactly retired. Its descriptor and captured bytes
         * remain intact until pair retirement/reporting permits group reuse. */
        event_storage_index=1u;
        RX_CURRENT.selected_copy=2u;RX_CURRENT.selected_channel=controller_plan.channel[2];
        ++attempt;RX_CURRENT.object=0;
        for(unsigned i=0;i<8u;++i)program[i]=0;
        RX_CURRENT.removal=UINT32_MAX;RX_CURRENT.frames=RX_CURRENT.alarms=RX_CURRENT.stops=RX_CURRENT.last_status=RX_CURRENT.packet_ends=0;
        RX_CURRENT.copied=RX_CURRENT.packets=RX_CURRENT.bad=0;
        atomic_store(&RX_CURRENT.published,false);atomic_store(&RX_CURRENT.eof,false);atomic_store(&RX_CURRENT.retired,false);
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
        if(held) {
            deferred_tail=0u;
            if(start_locked(held))++tail_resumed;else atomic_store(&fault,true);
        }
#endif
    }
#endif
}
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_acl_controller_stream_cancel_idle(void)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if(f3_et.active)return false;
#endif
    if(!timer || RX_CURRENT.object || atomic_load(&RX_CURRENT.published) || atomic_load(&fault))return false;
    portENTER_CRITICAL(&mux);
    bool absent=true;
    for(unsigned i=0;i<16u && absent;++i) {
        if(Q8(16u*i+12u)) {
            uint32_t cb=word(sch_prog_env+16u*i,4);
            if(cb==(uintptr_t)frame
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
               || cb==(uintptr_t)f3_et_frame
#endif
            )absent=false;
        }
    }
    portEXIT_CRITICAL(&mux);
    if(!absent)return false;
    bool clean=gptimer_set_alarm_action(timer,NULL)==ESP_OK && gptimer_stop(timer)==ESP_OK &&
        gptimer_disable(timer)==ESP_OK && gptimer_del_timer(timer)==ESP_OK;
    if(clean) {
        timer=NULL;
#if C3_CIS_RE_RMT_SEQUENCER
        c3_rmt_seq_deinit();
#endif
#if C3_CIS_RE_RMT_RADIO_PROF
        c3_rmt_radio_prof_stop();
#endif
#if C3_CIS_RE_RMT_WATCHDOG
        c3_rmt_wdog_deinit();
#endif
    }
    return clean;
}
#endif
static bool rx_records_retired_ok(void)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if(f3_et.active)return f3_et.retired;
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
    if(rmt_rec_ilv.active) {
        for(unsigned bi=0u;bi<2u;++bi) {
            bool ok=rmt_rec_ilv.started[bi]
                ?atomic_load_explicit(&event_storage[bi].retired,memory_order_acquire)
                :rmt_rec_ilv.skipped_all[bi];
            if(!ok)return false;
        }
        return rmt_rec_ilv.started[0] || rmt_rec_ilv.started[1] ||
            (rmt_rec_ilv.skipped_all[0] && rmt_rec_ilv.skipped_all[1]);
    }
#endif
    bool retired_ok=atomic_load_explicit(&RX_CURRENT.retired,memory_order_acquire);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    retired_ok=retired_ok || (isr_chain_second_skipped_late && atomic_load_explicit(&event_storage[0].retired,memory_order_acquire));
#endif
    return retired_ok;
}
bool c3_acl_controller_rx_cleanup(void)
{
    if(!rx_records_retired_ok() || atomic_load(&fault))return false;
    bool clean=gptimer_set_alarm_action(timer,NULL)==ESP_OK && gptimer_stop(timer)==ESP_OK &&
        gptimer_disable(timer)==ESP_OK && gptimer_del_timer(timer)==ESP_OK;
    if(clean) {
        timer=NULL;
#if C3_CIS_RE_RMT_SEQUENCER
        c3_rmt_seq_deinit();
#endif
#if C3_CIS_RE_RMT_RADIO_PROF
        c3_rmt_radio_prof_stop();
#endif
#if C3_CIS_RE_RMT_WATCHDOG
        c3_rmt_wdog_deinit();
#endif
    }
    return clean;
}
typedef struct {
    unsigned published,eof,retired,fault,packets,bad,copied;
    uint32_t frames,status,removal,alarms,stops,attempt,aa;
    uint64_t payload_count;
    uint16_t event,words[10];
    uint8_t bis,copy,channel,data[200];
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    c3_iso_shadow_rx_receipt_t receipt;
    uint8_t receipt_mask;
#endif
} rx_report_t;
#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED && !C3_CIS_RE_ACL_CONTROLLER_STREAM
/* Owner task produces, logger consumes. Seven bounded events; no callback
 * copies or UART work added. Full ring prevents rearm rather than losing data. */
#define RX_REPORTS 8u
static rx_report_t reports[RX_REPORTS];
static atomic_uint report_write,report_read;
#else
static rx_report_t report_scratch;
#endif
static bool snapshot_record(unsigned idx,rx_report_t *v)
{
    const rx_event_record_t *rec=&event_storage[idx];
    portENTER_CRITICAL(&mux);
    v->published=atomic_load(&rec->published);v->eof=atomic_load(&rec->eof);
    v->retired=atomic_load(&rec->retired);v->fault=atomic_load(&fault);
    v->frames=rec->frames;v->status=rec->last_status;v->removal=rec->removal;
    v->alarms=rec->alarms;v->stops=rec->stops;v->attempt=attempt;
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    v->receipt=rec->receipt;v->receipt_mask=rec->receipt_mask;
    v->receipt.complete=v->receipt_mask==31u && !v->fault;
    v->receipt.eof_seen=v->eof;v->receipt.retired=v->retired;
#endif
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    v->packets=rec->packets;v->bad=rec->bad;v->copied=rec->copied;
    v->event=rec->plan.event_counter;v->payload_count=rec->plan.payload_count;
    v->aa=rec->plan.access_address;v->bis=rec->plan.bis_index;
    v->copy=rec->selected_copy+1u;v->channel=rec->selected_channel;
#endif
    portEXIT_CRITICAL(&mux);
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    /* Clean retirement makes these immutable until the owner acknowledges.
     * Fault evidence never authorizes rearm; do not read a live packet buffer. */
    if(v->retired && !v->fault) {
        for(unsigned i=0;i<v->copied;++i)v->data[i]=rec->data[i];
        for(unsigned i=0;i<10u;++i)v->words[i]=rec->words[i];
    }
#endif
    return true;
}
static bool snapshot(rx_report_t *v)
{
    if(atomic_load_explicit(&logged,memory_order_acquire) ||
       (!atomic_load_explicit(&RX_CURRENT.retired,memory_order_acquire) && !atomic_load(&fault)))return false;
    return snapshot_record(event_storage_index,v);
}
static void log_report(const rx_report_t *v)
{
#if C3_CIS_RE_SCHED_ROUTE_SNAPSHOT
    /* Existing normal-task logger only. Never called from controller callbacks.
     * Advisory targets are evidence, not permission to patch the table. */
    if(!route_snapshot_logged && c3_sched_routes_capture(&route_snapshot)) {
        route_snapshot_logged=true;
        ESP_LOGI("c3_sched_routes","IP=%08" PRIxPTR " modules=%08" PRIxPTR
            " timer_setter=%08" PRIx32 " advisory=1",
            route_snapshot.ip_table,route_snapshot.modules_table,route_snapshot.timer_setter);
        for(unsigned i=0;i<C3_SCHED_ROUTE_COUNT;++i)
            ESP_LOGI("c3_sched_routes","offset=%03x target=%08" PRIx32,
                (unsigned)c3_sched_route_offsets[i],route_snapshot.targets[i]);
    }
#endif
#if C3_CIS_RE_ARBITER_RECEIPT_REPLAY
    const c3_iso_shadow_rx_receipt_t *r=&v->receipt;
    ESP_LOGI("c3_arb_rx_replay","attempt=%" PRIu32 " mask=%u lifecycle_class=%u insertion_compared=0",
        v->attempt,v->receipt_mask,(unsigned)c3_sched_bridge_rx_replay(&v->receipt,&rx_replay_scratch,&rx_replay_workspace));
    /* Task-only raw evidence. Every row carries attempt identity; a missing row
     * must remain incomplete in offline replay, never filled from clean flags. */
    ESP_LOGI("c3_arb_rx_identity","attempt=%" PRIu32 " object=%08" PRIxPTR
        " expected=%08" PRIxPTR "/%08" PRIx32 " published=%08" PRIxPTR "/%08" PRIx32
        " pop=%08" PRIxPTR "/%08" PRIx32,
        v->attempt,r->object,r->expected_callback,r->expected_token,
        r->published_callback,r->published_token,r->pop_callback,r->pop_token);
    ESP_LOGI("c3_arb_rx_time","attempt=%" PRIu32 " anchor=%" PRIu64 " duration=%" PRIu32
        " priority=%u callback=%" PRIu32 ",%" PRIu32 " delay=%u slots=%u/%u complete=%u eof=%u retired=%u",
        v->attempt,r->request.start_hus,r->request.duration_hus,r->request.priority,
        r->callback_coarse,r->callback_fine,r->prog_delay,r->publication_slot,r->pop_slot,
        r->complete,r->eof_seen,r->retired);
    ESP_LOGI("c3_arb_rx_remove","attempt=%" PRIu32 " before=%08" PRIxPTR
        " after=%08" PRIxPTR " rc=%" PRIu32,v->attempt,r->remove_before,r->remove_after,r->remove_rc);
    const c3_queue_retirement_t *queues[]={&r->publish_before,&r->publish_after,&r->pop_before,&r->pop_after};
    for(unsigned i=0;i<4;++i)ESP_LOGI("c3_arb_rx_queue","attempt=%" PRIu32
        " stage=%u consumer=%u producer=%u count=%u valid=%u",v->attempt,i,
        queues[i]->consumer,queues[i]->producer,queues[i]->count,queues[i]->valid);
#endif
    ESP_LOGI("c3_acl_ctrl_rx","published=%u EOF=%u retired=%u fault=%u frames=%" PRIu32
        " last_status=%" PRIu32 " removal=%" PRIu32 " alarms=%" PRIu32 " stops=%" PRIu32,
        v->published,v->eof,v->retired,v->fault,v->frames,v->status,v->removal,v->alarms,v->stops);
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    ESP_LOGI("c3_acl_ctrl_rx","packets=%u bad=%u copied=%u event=%u payload_count=%" PRIu64 " AA=%08" PRIx32 " copy=%u channel=%u",
        v->packets,v->bad,v->copied,v->event,v->payload_count,v->aa,v->copy,v->channel);
    ESP_LOGI("c3_acl_ctrl_rx","identity bis=%u attempt=%" PRIu32,v->bis,v->attempt);
    if(v->retired && !v->fault && v->copied) {
        ESP_LOG_BUFFER_HEX("c3_acl_ctrl_rx",v->data,v->copied);
        ESP_LOG_BUFFER_HEX("c3_acl_ctrl_rx",v->words,sizeof v->words);
    }
#endif
}
void c3_acl_controller_rx_drain(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    bool done_clean;
    if(!stream_gap_logged && c3_acl_controller_stream_done(&done_clean)) {
        stream_gap_logged=true;
#if C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE
        c3_acl_boundary_drain();
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_ACL_STREAM_PROFILE
        uint32_t div=bis_prof.count?bis_prof.count:1u;
        ESP_LOGI("c3_bis_prof","n=%" PRIu32 " partial=%" PRIu32 " alarms=%" PRIu32 " total_hus=%" PRIu32 "/%" PRIu32 "/%" PRIu32,
            bis_prof.count,bis_prof.partial_drops,bis_prof.alarms_total,
            bis_prof.total_hus_min,bis_prof.total_hus_sum/div,bis_prof.total_hus_max);
        ESP_LOGI("c3_bis_prof","avg_us=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
            bis_prof.sum_us[0]/div,bis_prof.sum_us[1]/div,bis_prof.sum_us[2]/div,
            bis_prof.sum_us[3]/div,bis_prof.sum_us[4]/div,bis_prof.sum_us[5]/div,bis_prof.sum_us[6]/div);
        ESP_LOGI("c3_bis_prof","min_us=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
            bis_prof.min_us[0],bis_prof.min_us[1],bis_prof.min_us[2],
            bis_prof.min_us[3],bis_prof.min_us[4],bis_prof.min_us[5],bis_prof.min_us[6]);
        ESP_LOGI("c3_bis_prof","max_us=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
            bis_prof.max_us[0],bis_prof.max_us[1],bis_prof.max_us[2],
            bis_prof.max_us[3],bis_prof.max_us[4],bis_prof.max_us[5],bis_prof.max_us[6]);
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
        ESP_LOGI("c3_rmt_rec","started=%" PRIu32 " c1_good=%" PRIu32 " c2_rec=%" PRIu32
            " c3_rec=%" PRIu32 " missed=%" PRIu32 " deadlines=%" PRIu32
            " rearms=%" PRIu32 " skip_win=%" PRIu32 " skip_late=%" PRIu32 " early_cancel=%" PRIu32,
            rmt_rec_state[0].started,rmt_rec_state[0].copy1_good,rmt_rec_state[0].copy2_recovered,
            rmt_rec_state[0].copy3_recovered,rmt_rec_state[0].all_missed,rmt_rec_state[0].deadlines_fired,
            rmt_rec_state[0].rearms_applied,rmt_rec_state[0].skips_after_win,
            rmt_rec_state[0].skips_late,rmt_rec_state[0].early_cancels);
        ESP_LOGI("c3_rmt_rec2","started=%" PRIu32 " c1_good=%" PRIu32 " c2_rec=%" PRIu32
            " c3_rec=%" PRIu32 " missed=%" PRIu32 " deadlines=%" PRIu32
            " rearms=%" PRIu32 " skip_win=%" PRIu32 " skip_late=%" PRIu32 " early_cancel=%" PRIu32,
            rmt_rec_state[1].started,rmt_rec_state[1].copy1_good,rmt_rec_state[1].copy2_recovered,
            rmt_rec_state[1].copy3_recovered,rmt_rec_state[1].all_missed,rmt_rec_state[1].deadlines_fired,
            rmt_rec_state[1].rearms_applied,rmt_rec_state[1].skips_after_win,
            rmt_rec_state[1].skips_late,rmt_rec_state[1].early_cancels);
#endif
#if C3_CIS_RE_RMT_SEQUENCER
        c3_rmt_seq_stats_t seq_st;
        c3_rmt_seq_get_stats(&seq_st);
        ESP_LOGI("c3_rmt_seq","starts=%" PRIu32 " hops=%" PRIu32 " done=%" PRIu32
            " loop=%" PRIu32 " err=%" PRIu32 " hop_us=%" PRIu32 "/%" PRIu32 "/%" PRIu32,
            seq_st.starts,seq_st.hops_fired,seq_st.done_events,seq_st.loop_events,
            seq_st.errors,seq_st.min_hop_us,seq_st.last_hop_us,seq_st.max_hop_us);
#endif
#if C3_CIS_RE_RMT_RADIO_PROF
        c3_rmt_radio_prof_stats_t prof_st;
        c3_rmt_drift_t drift_st;
        c3_rmt_radio_prof_get_stats(&prof_st,&drift_st);
        uint32_t h_avg=prof_st.high_count?(uint32_t)(prof_st.high_sum_ns/prof_st.high_count):0u;
        uint32_t l_avg=prof_st.low_count?(uint32_t)(prof_st.low_sum_ns/prof_st.low_count):0u;
        ESP_LOGI("c3_rmt_prof","bursts=%" PRIu32 " syms=%" PRIu32
            " high_ns=%" PRIu32 "/%" PRIu32 "/%" PRIu32
            " low_ns=%" PRIu32 "/%" PRIu32 "/%" PRIu32,
            prof_st.bursts,prof_st.symbols,prof_st.high_min_ns,h_avg,prof_st.high_max_ns,
            prof_st.low_min_ns,l_avg,prof_st.low_max_ns);
        ESP_LOGI("c3_rmt_drift","valid=%u ppm=%" PRId32 " intervals=%" PRIu32 " rejected=%" PRIu32,
            drift_st.ppm_valid,drift_st.last_ppm,drift_st.total_intervals,drift_st.rejected_gaps);
#endif
        ESP_LOGI("c3_acl_ctrl_gap","records=%u dropped=%u",stream_gap_count,stream_gap_dropped);
        for(unsigned n=0;n<stream_gap_count;++n)
            ESP_LOGI("c3_acl_ctrl_gap","bis=%u first=%" PRIu64 " last=%" PRIu64 " resumed_copy=%u",
                stream_gaps[n].bis,stream_gaps[n].first,stream_gaps[n].last,stream_gaps[n].copy);
    }
    static bool stream_summary_logged;
#if defined(C3_CIS_RE_STREAM_VERBOSE_DEBUG) && C3_CIS_RE_STREAM_VERBOSE_DEBUG
    const bool log_now=true;
#else
    const bool log_now=(!stream_summary_logged && c3_acl_controller_stream_done(&done_clean));
#endif
    if(log_now) {
        if(c3_acl_controller_stream_done(&done_clean))stream_summary_logged=true;
        ESP_LOGI("c3_acl_ctrl_stream","events=%u good=%u/%u missing=%u/%u stopped=%u",
            atomic_load(&stream_events),atomic_load(&stream_packets[0]),atomic_load(&stream_packets[1]),
            atomic_load(&stream_missing[0]),atomic_load(&stream_missing[1]),atomic_load(&stream_done));
        ESP_LOGI("c3_acl_ctrl_stream","packet_end_requests=%u",atomic_load(&stream_packet_ends));
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
        ESP_LOGI("c3_acl_ctrl_stream","tail_deferred=%" PRIu32 " skipped=%" PRIu32 " resumed=%" PRIu32 " late=%" PRIu32,
            tail_deferred,tail_skipped,tail_resumed,tail_late);
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        ESP_LOGI("c3_acl_ctrl_stream","isr_chain switches=%" PRIu32 " deferred=%" PRIu32 " resumed=%" PRIu32 " late=%" PRIu32,
            isr_chain_switches,isr_chain_deferred_count,isr_chain_resumed,isr_chain_late);
#endif
        ESP_LOGI("c3_acl_ctrl_stream","stop_refused=%" PRIu32 " head_owned=%" PRIu32
            " arbiter=%08" PRIx32 " expected=%08" PRIx32 " queue=%06" PRIx32 " setup_hus=%u tail_hus=%u",
            stop_refused,stop_head,stop_arbiter,stop_expected,stop_queue,C3_CIS_RE_ACL_STREAM_SETUP_HUS,C3_CIS_RE_ACL_STREAM_TAIL_HUS);
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
        ESP_LOGI("c3_acl_ctrl_stream","pairs=%u singles=%u skipped=%u recovered=%u failed=%u lead_hus=%u",
            atomic_load(&pair_groups),atomic_load(&pair_singles),atomic_load(&pair_skipped),
            atomic_load(&pair_recovered),atomic_load(&pair_failed),C3_CIS_RE_ACL_STREAM_PAIR_LEAD_HUS);
#endif
        ESP_LOGI("c3_acl_ctrl_stream","copies good=%u/%u/%u missing=%u/%u/%u",
            atomic_load(&stream_copy_good[0]),atomic_load(&stream_copy_good[1]),atomic_load(&stream_copy_good[2]),
            atomic_load(&stream_copy_miss[0]),atomic_load(&stream_copy_miss[1]),atomic_load(&stream_copy_miss[2]));
    }
#elif C3_CIS_RE_ACL_CONTROLLER_BUFFERED
    unsigned r=atomic_load_explicit(&report_read,memory_order_relaxed);
    unsigned w=atomic_load_explicit(&report_write,memory_order_acquire);
    while(r!=w) {
        log_report(&reports[r%RX_REPORTS]);
        atomic_store_explicit(&report_read,++r,memory_order_release);
    }
#else
    if(!snapshot(&report_scratch))return;
    log_report(&report_scratch);
    atomic_store_explicit(&logged,true,memory_order_release);
#endif
}

#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY
static bool report_stream_record(unsigned idx)
{
    if(atomic_load_explicit(&fault,memory_order_acquire) ||
       !atomic_load_explicit(&event_storage[idx].retired,memory_order_acquire))return false;
    if(!snapshot_record(idx,&report_scratch))return false;
    const rx_report_t *v=&report_scratch;
    if(!v->retired || v->fault || v->bis<1u || v->bis>2u)return false;
    unsigned frame_bytes=atomic_load_explicit(&expected_frame_bytes,memory_order_acquire);
    bool enc=atomic_load_explicit(&stream_crypto_enabled,memory_order_acquire);
    unsigned wire_bytes=frame_bytes+(enc?4u:0u);
    bool good=v->copied==wire_bytes && !v->bad;
    uint8_t plain_buf[C3_BIS_CRYPTO_MAX_PLAIN];
    const uint8_t *deliver_ptr=v->data;
    if(good && enc) {
        size_t plain_len=0u;
        uint8_t pdu_hdr=(uint8_t)(v->words[2]&0xffu);
        if(!c3_bis_crypto_decrypt(&stream_crypto[v->bis-1u],v->payload_count,pdu_hdr,
               v->data,v->copied,plain_buf,sizeof(plain_buf),&plain_len) || plain_len!=frame_bytes) {
            good=false;
            atomic_fetch_add(&stream_crypto_failures,1u);
        } else {
            deliver_ptr=plain_buf;
        }
    }
    if(good) {
        unsigned b=v->bis-1u;
        uint64_t distance=(v->payload_count+(UINT64_C(1)<<39)-previous_payload[b])&((UINT64_C(1)<<39)-1u);
        if(C3_CIS_RE_ACL_STREAM_RECOVERY && have_previous[b] && distance>1u && distance<(UINT64_C(1)<<38)) {
            if(stream_gap_count<16u) {
                unsigned n=stream_gap_count++;
                stream_gaps[n].first=(previous_payload[b]+1u)&((UINT64_C(1)<<39)-1u);
                stream_gaps[n].last=(v->payload_count-1u)&((UINT64_C(1)<<39)-1u);
                stream_gaps[n].bis=v->bis;stream_gaps[n].copy=v->copy;
            } else ++stream_gap_dropped;
        }
        atomic_store_explicit(&last_good_tick,(unsigned)xTaskGetTickCount(),memory_order_release);
        atomic_store_explicit(&have_good_tick,true,memory_order_release);
        atomic_fetch_add(&stream_packets[b],1u);
    } else atomic_fetch_add(&stream_missing[v->bis-1u],1u);
    atomic_fetch_add(good?&stream_copy_good[v->copy-1u]:&stream_copy_miss[v->copy-1u],1u);
    atomic_fetch_add(&stream_events,1u);
    atomic_fetch_add(&stream_packet_ends,event_storage[idx].packet_ends);
    if(stream_sink && !stream_sink(v->bis,v->payload_count,good?deliver_ptr:NULL,good?frame_bytes:0u,stream_context))
        atomic_store(&stream_stop,true);
    return true;
}
#endif
bool c3_acl_controller_rx_reported(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(!atomic_load_explicit(&logged,memory_order_acquire)) {
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
        if(f3_et.active) {
            if(!f3_et.retired)return false;
            if(!report_stream_record(0u) || !report_stream_record(1u))return false;
            atomic_store_explicit(&logged,true,memory_order_release);
            return true;
        }
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
        if(rmt_rec_ilv.active) {
            for(unsigned bi=0u;bi<2u;++bi) {
                if(rmt_rec_ilv.started[bi]) {
                    if(!report_stream_record(bi))return false;
                } else if(rmt_rec_ilv.skipped_all[bi]) {
                    if(atomic_load(&fault) || event_storage[bi].plan.bis_index!=bi+1u ||
                       event_storage[bi].selected_copy>=3u)return false;
                    atomic_fetch_add(&stream_missing[bi],1u);
                    atomic_fetch_add(&stream_copy_miss[event_storage[bi].selected_copy],1u);
                    atomic_fetch_add(&stream_events,1u);
                    if(stream_sink && !stream_sink((uint8_t)(bi+1u),
                           event_storage[bi].plan.payload_count,NULL,0u,stream_context))
                        atomic_store(&stream_stop,true);
                } else {
                    return false;
                }
            }
            atomic_store_explicit(&logged,true,memory_order_release);
            return true;
        }
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        if(isr_chain_first_retired) {
            if(!report_stream_record(0u))return false;
            if(isr_chain_second_skipped_late) {
                if(atomic_load(&fault) || event_storage[1].plan.bis_index!=2u ||
                   event_storage[1].selected_copy>=3u)return false;
                atomic_fetch_add(&stream_missing[1],1u);
                atomic_fetch_add(&stream_copy_miss[event_storage[1].selected_copy],1u);
                atomic_fetch_add(&stream_events,1u);
                if(stream_sink && !stream_sink(2u,event_storage[1].plan.payload_count,NULL,0u,stream_context))
                    atomic_store(&stream_stop,true);
            } else if(!report_stream_record(1u))return false;
            atomic_store_explicit(&logged,true,memory_order_release);
            return true;
        }
        if(!report_stream_record(event_storage_index))return false;
        atomic_store_explicit(&logged,true,memory_order_release);
        return true;
#endif
        if(!snapshot(&report_scratch))return false;
        const rx_report_t *v=&report_scratch;
        if(!v->retired || v->fault || v->bis<1u || v->bis>2u)return false;
        unsigned frame_bytes=atomic_load_explicit(&expected_frame_bytes,memory_order_acquire);
        bool enc=atomic_load_explicit(&stream_crypto_enabled,memory_order_acquire);
        unsigned wire_bytes=frame_bytes+(enc?4u:0u);
        bool good=v->copied==wire_bytes && !v->bad;
        uint8_t plain_buf[C3_BIS_CRYPTO_MAX_PLAIN];
        const uint8_t *deliver_ptr=v->data;
        if(good && enc) {
            size_t plain_len=0u;
            uint8_t pdu_hdr=(uint8_t)(v->words[2]&0xffu);
            if(!c3_bis_crypto_decrypt(&stream_crypto[v->bis-1u],v->payload_count,pdu_hdr,
                   v->data,v->copied,plain_buf,sizeof(plain_buf),&plain_len) || plain_len!=frame_bytes) {
                good=false;
                atomic_fetch_add(&stream_crypto_failures,1u);
            } else {
                deliver_ptr=plain_buf;
            }
        }
        if(good) {
            unsigned b=v->bis-1u;
            uint64_t distance=(v->payload_count+(UINT64_C(1)<<39)-previous_payload[b])&((UINT64_C(1)<<39)-1u);
            if(C3_CIS_RE_ACL_STREAM_RECOVERY && have_previous[b] && distance>1u && distance<(UINT64_C(1)<<38)) {
                if(stream_gap_count<16u) {
                    unsigned n=stream_gap_count++;
                    stream_gaps[n].first=(previous_payload[b]+1u)&((UINT64_C(1)<<39)-1u);
                    stream_gaps[n].last=(v->payload_count-1u)&((UINT64_C(1)<<39)-1u);
                    stream_gaps[n].bis=v->bis;stream_gaps[n].copy=v->copy;
                } else ++stream_gap_dropped;
            }
            atomic_store_explicit(&last_good_tick,(unsigned)xTaskGetTickCount(),memory_order_release);
            atomic_store_explicit(&have_good_tick,true,memory_order_release);
            atomic_fetch_add(&stream_packets[b],1u);
        }
        else atomic_fetch_add(&stream_missing[v->bis-1u],1u);
        atomic_fetch_add(good?&stream_copy_good[v->copy-1u]:&stream_copy_miss[v->copy-1u],1u);
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE && !C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
        ESP_LOGI("c3_acl_ctrl_pair","first_RX retired=%u packets=%" PRIu32 " suppressed=%" PRIu32
            " alarms=%" PRIu32 " stops=%" PRIu32 " switched=%u",
            pair_first_retired,pair_first_packets,pair_first_suppressed,pair_first_alarms,pair_first_stops,!pair_channel.ready);
#endif
        ESP_LOGI("c3_acl_ctrl_pair","RX bis=%u copy=%u payload=%" PRIu64 " good=%u bytes=%u",
            v->bis,v->copy,v->payload_count,good,v->copied);
        if(good)ESP_LOG_BUFFER_HEX("c3_acl_ctrl_pair",deliver_ptr,frame_bytes);
#endif
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
        if(pair_first_retired) {
            atomic_fetch_add(&pair_groups,1u);
            if(pair_skip_tail)atomic_fetch_add(&pair_skipped,1u);
            else if(good)atomic_fetch_add(&pair_recovered,1u);
            else atomic_fetch_add(&pair_failed,1u);
        } else atomic_fetch_add(&pair_singles,1u);
#endif
        atomic_fetch_add(&stream_events,1u);
        atomic_fetch_add(&stream_packet_ends,RX_CURRENT.packet_ends);
        if(stream_sink && !stream_sink(v->bis,v->payload_count,good?deliver_ptr:NULL,good?frame_bytes:0u,stream_context))
            atomic_store(&stream_stop,true);
        atomic_store_explicit(&logged,true,memory_order_release);
    }
#elif C3_CIS_RE_ACL_CONTROLLER_BUFFERED
    if(!atomic_load_explicit(&logged,memory_order_acquire)) {
        unsigned w=atomic_load_explicit(&report_write,memory_order_relaxed);
        unsigned r=atomic_load_explicit(&report_read,memory_order_acquire);
        if(w-r==RX_REPORTS || !snapshot(&reports[w%RX_REPORTS]))return false;
        atomic_store_explicit(&report_write,w+1u,memory_order_release);
        atomic_store_explicit(&logged,true,memory_order_release);
    }
#endif
    return atomic_load_explicit(&logged,memory_order_acquire);
}
#if C3_CIS_RE_ACL_CONTROLLER_RECYCLE
bool c3_acl_controller_rx_node_absent(uintptr_t candidate)
{
    if(!candidate || !rx_records_retired_ok() || atomic_load(&fault))return false;
    portENTER_CRITICAL(&mux);
    bool absent=word(sch_arb_env,0)!=candidate && word(sch_arb_env,8)!=candidate &&
        word(sch_arb_env,12)!=candidate;
    for(unsigned i=0;i<16u && absent;++i) {
        if(Q8(16u*i+12u)) {
            uint32_t cb=word(sch_prog_env+16u*i,4);
            if(cb==(uintptr_t)frame
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
               || cb==(uintptr_t)f3_et_frame
#endif
            )absent=false;
        }
    }
    portEXIT_CRITICAL(&mux);return absent;
}
#endif
bool c3_acl_controller_rx_rearm(void)
{
    if(!c3_acl_controller_rx_reported() || !rx_records_retired_ok() ||
       atomic_load(&fault) || !timer || gptimer_set_alarm_action(timer,NULL)!=ESP_OK)return false;
    portENTER_CRITICAL(&mux);
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if(f3_et.active) {
        bool absent=f3_et.retired && f3_et.all_eof && f3_et.done_count==f3_et.total &&
            !f3_et.removal && f3_et.node!=0u &&
            word(sch_arb_env,0)!=f3_et.node && word(sch_arb_env,8)!=f3_et.node &&
            word(sch_arb_env,12)!=f3_et.node;
        for(unsigned i=0u;i<16u && absent;++i) {
            if(Q8(16u*i+12u)) {
                uint32_t cb=word(sch_prog_env+16u*i,4);
                if(cb==(uintptr_t)frame || cb==(uintptr_t)f3_et_frame)absent=false;
            }
        }
        bool observed=false;
        if(absent) {
            if(f3_et.bis_good[0] || f3_et.bis_empty[0])observed=observe_phase_for(0u,f3_et.bis_empty[0]);
            if(!observed && (f3_et.bis_good[1] || f3_et.bis_empty[1]))observed=observe_phase_for(1u,f3_et.bis_empty[1]);
            update_clock_ppm_locked();
            unsigned wire_bytes=expected_wire_bytes();
            for(unsigned bi=0u;bi<2u;++bi) {
                if(f3_et.bis_good[bi] &&
                   event_storage[bi].copied==wire_bytes && !event_storage[bi].bad) {
                    previous_payload[bi]=event_storage[bi].plan.payload_count;
                    have_previous[bi]=true;
                }
            }
            next_bis=1u;
            event_storage_index=0u;
            ++attempt;
            clear_rx_record(0u);
            clear_rx_record(1u);
            f3_et.bound=false;
            f3_et.active=false;
            f3_et.all_eof=false;
            f3_et.retired=false;
            f3_et.node=0u;
            f3_et.done_count=0u;
            atomic_store_explicit(&logged,false,memory_order_release);
        } else atomic_store(&fault,true);
        portEXIT_CRITICAL(&mux);
        (void)observed;
        return absent;
    }
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
    if(rmt_rec_ilv.active) {
        bool absent=rmt_rec_ilv.started[0] || rmt_rec_ilv.started[1] ||
            (rmt_rec_ilv.skipped_all[0] && rmt_rec_ilv.skipped_all[1]);
        for(unsigned bi=0u;bi<2u && absent;++bi) {
            if(rmt_rec_ilv.started[bi]) {
                rx_event_record_t *rec=&event_storage[bi];
                if(!atomic_load(&rec->published) || !atomic_load(&rec->eof) ||
                   !atomic_load(&rec->retired) || rec->removal || !rec->object ||
                   word(sch_arb_env,0)==rec->object || word(sch_arb_env,8)==rec->object ||
                   word(sch_arb_env,12)==rec->object ||
                   !(rec->alarms==1u || (C3_CIS_RE_ACL_STREAM_EARLY_END && rec->packet_ends==1u) ||
                     rec->stops>=1u)) {
                    absent=false;
                }
            } else if(!rmt_rec_ilv.skipped_all[bi] || event_storage[bi].object!=0u) {
                absent=false;
            }
        }
        for(unsigned i=0u;i<16u && absent;++i)
            if(Q8(16u*i+12u) && word(sch_prog_env+16u*i,4)==(uintptr_t)frame)absent=false;
        bool observed=false;
        if(absent) {
            if(rmt_rec_ilv.started[0])observed=observe_phase_for(0u,false);
            if(!observed && rmt_rec_ilv.started[1])observed=observe_phase_for(1u,false);
            update_clock_ppm_locked();
            unsigned wire_bytes=expected_wire_bytes();
            for(unsigned bi=0u;bi<2u;++bi) {
                if(rmt_rec_ilv.started[bi] &&
                   (!C3_CIS_RE_ACL_STREAM_RECOVERY ||
                    (event_storage[bi].copied==wire_bytes && !event_storage[bi].bad))) {
                    previous_payload[bi]=event_storage[bi].plan.payload_count;
                    have_previous[bi]=true;
                }
            }
            next_bis=(source_bis_count==2u)?1u:source_plan.bis_index;
            event_storage_index=0u;
            ++attempt;
            clear_rx_record(0u);
            clear_rx_record(1u);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
            isr_chain_rearm.ready=false;
            isr_chain_active=isr_chain_first_retired=isr_chain_second_skipped_late=false;
            isr_chain_deferred=0u;
#endif
            for(unsigned bi=0u;bi<2u;++bi) {
                rmt_rec_multi_count[bi]=0u;
                rmt_rec_plan[bi].valid=false;
                rmt_rec_state[bi].last_em_idx=0u;
                rmt_rec_state[bi].active=rmt_rec_state[bi].recovered=rmt_rec_state[bi].finished=false;
            }
            rmt_rec_ilv=(c3_rmt_ilv_state_t){0};
            rmt_rec_ilv_cancel_pending=false;
            rmt_rec_ilv_cancel_bis=0u;
            rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
            atomic_store_explicit(&logged,false,memory_order_release);
        } else atomic_store(&fault,true);
        portEXIT_CRITICAL(&mux);
        (void)observed;
        return absent;
    }
#endif
    /* A fallback receipt cannot authorize reuse unless its first event also
     * retains a complete, successful native-pop receipt. No inferred reset. */
    bool first_complete=event_storage_index==0u ||
        (atomic_load(&event_storage[0].published) &&
         atomic_load(&event_storage[0].eof) &&
         atomic_load(&event_storage[0].retired) && !event_storage[0].removal);
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    bool active_check=isr_chain_second_skipped_late
        ?(event_storage_index==1u && event_storage[1].object==0u &&
          (event_storage[0].alarms==1u || (C3_CIS_RE_ACL_STREAM_EARLY_END && event_storage[0].packet_ends==1u) ||
           (C3_CIS_RE_RMT_COPY_RECOVERY && event_storage[0].stops>=1u)))
        :(RX_CURRENT.object && word(sch_arb_env,0)!=RX_CURRENT.object && word(sch_arb_env,8)!=RX_CURRENT.object &&
          word(sch_arb_env,12)!=RX_CURRENT.object &&
          (RX_CURRENT.alarms==1u || (C3_CIS_RE_ACL_STREAM_EARLY_END && RX_CURRENT.packet_ends==1u) ||
           (C3_CIS_RE_RMT_COPY_RECOVERY && RX_CURRENT.stops>=1u)));
    bool absent=first_complete && event_storage[0].object &&
        word(sch_arb_env,0)!=event_storage[0].object && word(sch_arb_env,8)!=event_storage[0].object &&
        word(sch_arb_env,12)!=event_storage[0].object && active_check &&
        (!isr_chain_first_retired || event_storage[0].alarms==1u ||
         (C3_CIS_RE_ACL_STREAM_EARLY_END && event_storage[0].packet_ends==1u) ||
         (C3_CIS_RE_RMT_COPY_RECOVERY && event_storage[0].stops>=1u));
#else
    bool absent=first_complete && RX_CURRENT.object && word(sch_arb_env,0)!=RX_CURRENT.object && word(sch_arb_env,8)!=RX_CURRENT.object &&
        word(sch_arb_env,12)!=RX_CURRENT.object &&
        (RX_CURRENT.alarms==1u || (C3_CIS_RE_ACL_STREAM_EARLY_END && RX_CURRENT.packet_ends==1u) ||
         (C3_CIS_RE_RMT_COPY_RECOVERY && RX_CURRENT.stops>=1u));
#endif
    for(unsigned i=0;i<16u && absent;++i)
        if(Q8(16u*i+12u) && word(sch_prog_env+16u*i,4)==(uintptr_t)frame)absent=false;
    bool observed=false;
    if(absent) {
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        if(isr_chain_first_retired) {
            observed=observe_phase_for(0u,false);
            if(!observed && !isr_chain_second_skipped_late)observed=observe_phase_for(1u,false);
            update_clock_ppm_locked();
            unsigned wire_bytes=expected_wire_bytes();
            if(!C3_CIS_RE_ACL_STREAM_RECOVERY ||
               (event_storage[0].copied==wire_bytes && !event_storage[0].bad)) {
                previous_payload[0]=event_storage[0].plan.payload_count;have_previous[0]=true;
            }
            if(!isr_chain_second_skipped_late &&
               (!C3_CIS_RE_ACL_STREAM_RECOVERY ||
                (event_storage[1].copied==wire_bytes && !event_storage[1].bad))) {
                previous_payload[1]=event_storage[1].plan.payload_count;have_previous[1]=true;
            }
            next_bis=(source_bis_count==2u)?1u:source_plan.bis_index;
            event_storage_index=0u;
            ++attempt;
            clear_rx_record(0u);
            clear_rx_record(1u);
            isr_chain_rearm.ready=false;
            isr_chain_active=isr_chain_first_retired=isr_chain_second_skipped_late=false;
            isr_chain_deferred=0u;
#if C3_CIS_RE_RMT_COPY_RECOVERY
            for(unsigned bi=0u;bi<2u;++bi) {
                rmt_rec_multi_count[bi]=0u;
                rmt_rec_plan[bi].valid=false;
                rmt_rec_state[bi].last_em_idx=0u;
                rmt_rec_state[bi].active=rmt_rec_state[bi].recovered=rmt_rec_state[bi].finished=false;
            }
            rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
#endif
            atomic_store_explicit(&logged,false,memory_order_release);
        } else {
            observed=observe_phase();
            update_clock_ppm_locked();
            unsigned bis=controller_plan.bis_index-1u;
#if C3_CIS_RE_ACL_STREAM_RECOVERY
            if(RX_CURRENT.copied==expected_wire_bytes() && !RX_CURRENT.bad)
#endif
            {previous_payload[bis]=controller_plan.payload_count;have_previous[bis]=true;}
#if C3_CIS_RE_ACL_CONTROLLER_STEREO
            next_bis=(source_bis_count==2u)?(controller_plan.bis_index==1u?2u:1u):source_plan.bis_index;
#endif
            event_storage_index=0u;
            ++attempt;
            clear_rx_record(0u);
            clear_rx_record(1u);
            isr_chain_rearm.ready=false;
            isr_chain_active=isr_chain_first_retired=isr_chain_second_skipped_late=false;
            isr_chain_deferred=0u;
#if C3_CIS_RE_RMT_COPY_RECOVERY
            for(unsigned bi=0u;bi<2u;++bi) {
                rmt_rec_multi_count[bi]=0u;
                rmt_rec_plan[bi].valid=false;
                rmt_rec_state[bi].last_em_idx=0u;
                rmt_rec_state[bi].active=rmt_rec_state[bi].recovered=rmt_rec_state[bi].finished=false;
            }
            rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
#endif
            atomic_store_explicit(&logged,false,memory_order_release);
        }
#else
        observed=observe_phase();
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
        update_clock_ppm_locked();
#endif
        unsigned bis=controller_plan.bis_index-1u;
        /* A miss leaves later copies eligible; successful delivery suppresses
         * every remaining copy for this BIS/payload counter. */
#if C3_CIS_RE_ACL_STREAM_RECOVERY
        if(RX_CURRENT.copied==expected_wire_bytes() && !RX_CURRENT.bad)
#endif
        {previous_payload[bis]=controller_plan.payload_count;have_previous[bis]=true;}
#if C3_CIS_RE_ACL_CONTROLLER_STEREO
        next_bis=(source_bis_count==2u)?(controller_plan.bis_index==1u?2u:1u):source_plan.bis_index;
#endif
        event_storage_index=0u;
        ++attempt;RX_CURRENT.object=0;
        for(unsigned i=0;i<8u;++i)program[i]=0;
        RX_CURRENT.removal=UINT32_MAX;RX_CURRENT.frames=RX_CURRENT.alarms=RX_CURRENT.stops=RX_CURRENT.last_status=RX_CURRENT.packet_ends=0;
        RX_CURRENT.copied=RX_CURRENT.packets=RX_CURRENT.bad=0;
#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT
        pair_first_packets=pair_first_alarms=pair_first_stops=pair_first_suppressed=0;
        pair_first_retired=pair_skip_tail=false;pair_channel.ready=false;
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
        deferred_tail=0u;
#endif
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
        rmt_rec_multi_count=0u;
        rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
        rmt_rec_plan.valid=false;
        rmt_rec_state.active=rmt_rec_state.recovered=rmt_rec_state.finished=false;
#endif
        atomic_store(&RX_CURRENT.published,false);atomic_store(&RX_CURRENT.eof,false);atomic_store(&RX_CURRENT.retired,false);
        atomic_store_explicit(&logged,false,memory_order_release);
#endif
    } else atomic_store(&fault,true);
    portEXIT_CRITICAL(&mux);
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
    ESP_LOGI("c3_acl_ctrl_clock","observed=%u error_hus=%" PRId32 " correction_hus=%" PRId32
        " accepted=%" PRIu32 " rejected=%" PRIu32,
        observed,last_phase_error,(int32_t)phase_clock.correction_hus,phase_clock.accepted,phase_clock.rejected);
#else
    (void)observed;
#endif
    return absent;
}
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_acl_controller_rx_reset_session(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       atomic_load_explicit(&fault,memory_order_acquire) || timer!=NULL)return false;
    bool clean=false;
    if(!c3_acl_controller_stream_done(&clean) || !clean)return false;
    portENTER_CRITICAL(&mux);
    bool idle=true;
    for(unsigned idx=0u;idx<2u;++idx) {
        if(event_storage[idx].object!=0u &&
           !atomic_load_explicit(&event_storage[idx].retired,memory_order_acquire))
            idle=false;
    }
    for(unsigned i=0u;i<16u && idle;++i) {
        if(Q8(16u*i+12u)) {
            uint32_t cb=word(sch_prog_env+16u*i,4);
            if(cb==(uintptr_t)frame
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
               || cb==(uintptr_t)f3_et_frame
#endif
            )idle=false;
        }
    }
    if(idle) {
        for(unsigned idx=0u;idx<2u;++idx) {
            rx_event_record_t *rec=&event_storage[idx];
            for(unsigned i=0u;i<8u;++i)rec->descriptor[i]=0u;
            rec->object=0u;
            rec->deadline_alarm_count=0u;
            atomic_store_explicit(&rec->published,false,memory_order_release);
            atomic_store_explicit(&rec->eof,false,memory_order_release);
            atomic_store_explicit(&rec->retired,false,memory_order_release);
            rec->pop_slot=rec->pop_count=rec->pop_producer=rec->pop_valid=0u;
            rec->removal=UINT32_MAX;
            rec->frames=rec->alarms=rec->stops=rec->last_status=rec->packet_ends=0u;
            rec->copied=rec->packets=rec->bad=0u;
            rec->selected_copy=rec->selected_channel=0u;
            rec->plan=(c3_bis_plan_t){0};
        }
        event_storage_index=0u;
        attempt=0u;
        source_info=(c3_biginfo_t){0};
        source_plan=(c3_bis_plan_t){0};
        owner_plan=(c3_bis_plan_t){0};
        source_bis_count=2u;
        have_previous[0]=have_previous[1]=false;
        previous_payload[0]=previous_payload[1]=0u;
        next_bis=1u;
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
        pair_first_packets=pair_first_alarms=pair_first_stops=pair_first_suppressed=0u;
        pair_first_retired=pair_skip_tail=pair_has_tail=false;
        pair_channel.ready=false;
#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
        deferred_tail=0u;
        tail_deferred=tail_skipped=tail_resumed=tail_late=0u;
#endif
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
        isr_chain_rearm.ready=false;
        isr_chain_active=isr_chain_first_retired=isr_chain_second_skipped_late=false;
        isr_chain_deferred=0u;
        isr_chain_switches=isr_chain_deferred_count=isr_chain_resumed=isr_chain_late=0u;
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
        for(unsigned bi=0u;bi<2u;++bi) {
            rmt_rec_multi_count[bi]=0u;
            rmt_rec_plan[bi].valid=false;
            rmt_rec_state[bi]=(c3_rmt_copy_recovery_state_t){0};
        }
        rmt_rec_ilv=(c3_rmt_ilv_state_t){0};
        rmt_rec_ilv_cancel_pending=false;
        rmt_rec_ilv_cancel_bis=0u;
        rmt_rec_deferred=0u;rmt_rec_deferred_copy=0u;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED
        f3_et.bound=false;f3_et.active=false;f3_et.all_eof=false;f3_et.retired=false;
        f3_et.node=0u;f3_et.done_count=0u;f3_et.logged_mode=false;
#endif
#endif
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
        phase_clock=(c3_bis_clock_t){0};
        controller_applied=0u;
        last_phase_error=0;
#endif
        ppm_base_valid=false;
        ppm_base_counter=0u;
        ppm_base_corr_hus=0u;
        atomic_store_explicit(&stream_ppm_valid,false,memory_order_release);
        atomic_store_explicit(&stream_ppm_value,0,memory_order_release);
        atomic_store_explicit(&have_good_tick,false,memory_order_release);
        atomic_store_explicit(&last_good_tick,0u,memory_order_release);
        stream_gap_count=0u;
        stream_gap_dropped=0u;
        stream_gap_logged=false;
        atomic_store_explicit(&logged,false,memory_order_release);
        atomic_store_explicit(&source_ready,false,memory_order_release);
        atomic_store_explicit(&stream_stop,false,memory_order_release);
        atomic_store_explicit(&stream_done,false,memory_order_release);
        atomic_store_explicit(&stream_clean,false,memory_order_release);
#if C3_CIS_RE_ACL_STREAM_SECONDS != 0
        stream_until=0;
#endif
    }
    portEXIT_CRITICAL(&mux);
    if(idle)c3_acl_controller_rx_clear_crypto();
    return idle;
}
#endif

bool IRAM_ATTR c3_acl_controller_rx_prepared_program(uintptr_t node, const void *descriptor)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if (f3_et.active && f3_et.node == node && f3_et.pushing_idx < f3_et.total &&
        descriptor == f3_et.prog[f3_et.pushing_idx]) {
        return true;
    }
#endif
    return descriptor == program && RX_CURRENT.object == node &&
        !atomic_load_explicit(&RX_CURRENT.published, memory_order_acquire);
}

bool IRAM_ATTR c3_acl_controller_rx_verify_frame(uint32_t target, uint32_t token)
{
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
    if (f3_et.active && target == (uint32_t)(uintptr_t)f3_et_frame &&
        (token & ~7u) == f3_et.token_base && (token & 7u) < f3_et.total) {
        return true;
    }
#endif
    return target==(uint32_t)(uintptr_t)frame &&
        atomic_load_explicit(&RX_CURRENT.published,memory_order_acquire) &&
        token==program[4];
}

void IRAM_ATTR c3_acl_controller_rx_fault_observation(uint32_t out[24])
{
    if (!out) return;
    for (unsigned i = 0u; i < 24u; ++i) out[i] = 0u;
    out[0] = 0xc3b15002u;
    out[1] = (uint32_t)RX_CURRENT.object;
    out[2] = program[4];
    out[3] = (uint32_t)event_storage_index |
             ((uint32_t)atomic_load_explicit(&fault, memory_order_relaxed) << 8) |
             ((uint32_t)atomic_load_explicit(&RX_CURRENT.eof, memory_order_relaxed) << 16) |
             ((uint32_t)atomic_load_explicit(&RX_CURRENT.published, memory_order_relaxed) << 24);
    out[4] = RX_CURRENT.alarms;
    out[5] = RX_CURRENT.stops;
    out[6] = RX_CURRENT.frames;
    out[7] = RX_CURRENT.last_status;
    out[8] = stop_refused;
    out[9] = stop_arbiter;
    out[10] = stop_expected;
    out[11] = stop_queue;
#if C3_CIS_RE_RMT_COPY_RECOVERY
    out[12] = (uint32_t)rmt_rec_deferred;
    out[14] = (uint32_t)rmt_rec_state[0].active |
              ((uint32_t)rmt_rec_state[0].finished << 8) |
              ((uint32_t)rmt_rec_state[0].recovered << 16) |
              ((uint32_t)rmt_rec_state[0].active_idx << 24);
    out[15] = rmt_rec_state[0].deadlines_fired;
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
    out[13] = (uint32_t)isr_chain_deferred;
#endif
#if C3_CIS_RE_RT_SCHED
    const c3_rt_sched_t *rt = c3_rt_sched_state();
    out[16] = rt->inserts;
    out[17] = rt->removes;
    out[18] = rt->starts;
    out[19] = rt->cancels;
    out[20] = rt->pushes;
    out[21] = rt->ends;
    out[22] = rt->skips;
    out[23] = (uint32_t)rt->fault | ((rt->insert_cycles_max / 160u) << 8);
#endif
}
