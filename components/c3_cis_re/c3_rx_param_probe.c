#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "c3_sched_runtime_native.h"
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
#include "c3_acl_controller_rx.h"
#endif
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
#include "c3_acl_epoch.h"
#endif
#include "c3_rx_record_re.h"
#if C3_CIS_RE_RX_SPARSE_BACKING_PLAN
#include "c3_rx_backing_plan.h"
#endif
#include "sdkconfig.h"
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <inttypes.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "c3_dtm_probe.h"
#include "c3_rx_param_probe.h"
#include "c3_bis_channel.h"
#include "c3_bis_timing.h"
#include "c3_split_radio.h"
#include "c3_sync_probe.h"
#include "c3_program_re.h"
#include "c3_rx_deadline.h"
#include "c3_bis_clock.h"
#include "c3_big_control.h"
#include "c3_rx_owner.h"
#if C3_CIS_RE_RX_COMPLETION_TRACE
#include "c3_rx_completion_trace.h"
#endif
#if C3_CIS_RE_RX_JOB_CALLBACK
#include "c3_sched_program_guard.h"
#include "c3_radio_callback_probe.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
static DRAM_ATTR portMUX_TYPE s_job_publish_mux = portMUX_INITIALIZER_UNLOCKED;
#endif
#if C3_CIS_RE_RX_DEADLINE_PROBE
#include "driver/gptimer.h"
#endif
#if C3_CIS_RE_RX_RESERVATION_PROBE
static DRAM_ATTR uint32_t s_program_duration_hus=C3_CIS_RE_RX_RESERVATION_HUS;
#define RX_PROGRAM_DURATION_HUS s_program_duration_hus
#else
#define RX_PROGRAM_DURATION_HUS 2500u
#endif
#ifndef C3_CIS_RE_RX_WINDOW_INPUT
#define C3_CIS_RE_RX_WINDOW_INPUT 8000u
#endif
#ifndef C3_CIS_RE_RX_EARLY_US
#define C3_CIS_RE_RX_EARLY_US 400u
#endif
#define RX_EARLY_HUS (2u * C3_CIS_RE_RX_EARLY_US)
#ifndef C3_CIS_RE_RX_FORMAT_CONTROL
#define C3_CIS_RE_RX_FORMAT_CONTROL 42u
#endif

/* Constructor and callback call-site evidence: notes/rx_parameter_probe.md.
 * Local machine-call boundary, not a public controller ABI declaration. */
extern uintptr_t r_lld_test_evt_start_cbk(uintptr_t env);
extern uintptr_t __real_r_sch_arb_insert(uintptr_t candidate);
extern uintptr_t __real_r_sch_prog_end_isr_hack(uintptr_t raw);
uintptr_t c3_rx_param_start(uintptr_t env);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
static DRAM_ATTR atomic_bool s_bis_configured;
static DRAM_ATTR c3_biginfo_t s_bis_info;
static DRAM_ATTR c3_bis_channel_t s_bis_channels;
static DRAM_ATTR uint32_t s_bis_aa, s_bis_crc, s_bis_coarse, s_bis_fine;
static DRAM_ATTR uint16_t s_bis_counter, s_bis_active_counter;
static DRAM_ATTR uint64_t s_bis_payload_count, s_bis_active_payload_count;
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
static DRAM_ATTR uint32_t s_control_aa, s_control_crc, s_control_offset_us;
/* SPSC ownership: task writes only while ready=false; callback copies before
 * release-clearing ready. Callback alone owns state and active channel map. */
static DRAM_ATTR c3_big_channel_map_ind_t s_map_mailbox;
static DRAM_ATTR uint8_t s_map_mailbox_cssn;
static DRAM_ATTR atomic_bool s_map_ready, s_map_fault;
static DRAM_ATTR atomic_uint s_map_applied, s_map_rejected;
static DRAM_ATTR c3_big_map_state_t s_map_state;
typedef struct { uint16_t counter, instant; uint8_t cssn, map[5]; } map_receipt_t;
static DRAM_ATTR map_receipt_t s_map_receipts[16];
/* Single task producer cache suppresses repeated control copies after consume. */
static c3_big_channel_map_ind_t s_map_last;
static uint8_t s_map_last_cssn;
static bool s_map_last_valid;
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
bool c3_rx_param_probe_publish_map(const c3_big_channel_map_ind_t *update, uint8_t cssn)
{
    if (!update || cssn>7u || atomic_load_explicit(&s_map_fault,memory_order_acquire)) return false;
    bool same=s_map_last_valid && cssn==s_map_last_cssn && update->instant==s_map_last.instant;
    for(unsigned i=0;i<5u && same;++i) same=update->channel_map[i]==s_map_last.channel_map[i];
    if(same) return true;
    if(atomic_load_explicit(&s_map_ready,memory_order_acquire)) return false;
    s_map_mailbox=*update;
    s_map_mailbox_cssn=cssn;
    s_map_last=*update;
    s_map_last_cssn=cssn;
    s_map_last_valid=true;
    atomic_store_explicit(&s_map_ready,true,memory_order_release);
    return true;
}
void c3_rx_param_probe_map_fail(void)
{
    atomic_store_explicit(&s_map_fault,true,memory_order_release);
}
bool c3_rx_param_probe_map_fault(void)
{
    return atomic_load_explicit(&s_map_fault,memory_order_acquire);
}
static bool IRAM_ATTR consume_map(uint16_t counter)
{
    /* Keep a previously queued native start executable until owned stop has
     * its retirement receipt. Task requests stop; no map is consumed/applied
     * after fault. Blocking this start strands the scheduled root object. */
    if(atomic_load_explicit(&s_map_fault,memory_order_acquire)) return true;
    if(atomic_load_explicit(&s_map_ready,memory_order_acquire)) {
        if(s_map_state.pending) goto fault;
        /* Byte accesses keep the packed member at offset6 naturally safe. */
        for(unsigned i=0;i<5u;++i)
            ((volatile uint8_t *)s_map_state.next.channel_map)[i]=s_map_mailbox.channel_map[i];
        s_map_state.next.instant=s_map_mailbox.instant;
        s_map_state.cssn=s_map_mailbox_cssn;
        s_map_state.pending=true;
        atomic_store_explicit(&s_map_ready,false,memory_order_release);
    }
    c3_big_map_apply_result_t result=c3_big_map_apply(&s_map_state,counter);
    if(result==C3_BIG_MAP_MISSED) goto fault;
    if(result==C3_BIG_MAP_APPLIED) {
        for(unsigned i=0;i<5u;++i) s_bis_info.channel_map[i]=s_map_state.active_map[i];
        unsigned applied=atomic_load_explicit(&s_map_applied,memory_order_relaxed);
        if(applied<16u) {
            map_receipt_t *receipt=&s_map_receipts[applied];
            receipt->counter=counter; receipt->instant=s_map_state.next.instant;
            receipt->cssn=s_map_state.cssn;
            for(unsigned i=0;i<5u;++i) receipt->map[i]=s_map_state.active_map[i];
        }
        atomic_store_explicit(&s_map_applied,applied+1u,memory_order_release);
    }
    return true;
fault:
    atomic_store_explicit(&s_map_rejected,atomic_load_explicit(&s_map_rejected,memory_order_relaxed)+1u,memory_order_relaxed);
    atomic_store_explicit(&s_map_fault,true,memory_order_release);
    return true; /* Preserve cadence until the task requests owned stop. */
}
#endif
static DRAM_ATTR uint32_t s_clock_applied, s_clock_active;
static DRAM_ATTR atomic_uint s_clock_desired;
static DRAM_ATTR c3_bis_clock_t s_clock;
static DRAM_ATTR int32_t s_phase_trim_effective_hus;
uint32_t IRAM_ATTR c3_rx_param_probe_bis_correction(void) { return s_clock_active; }
static DRAM_ATTR uint8_t s_bis_selected_sub, s_bis_active_sub;
uint8_t IRAM_ATTR c3_rx_param_probe_bis_subevent(void) { return s_bis_active_sub; }
static DRAM_ATTR uint32_t s_bis_active_coarse, s_bis_active_fine;
static DRAM_ATTR uint16_t s_bis_uncertainty;
uint16_t IRAM_ATTR c3_rx_param_probe_bis_counter(void) { return s_bis_active_counter; }
bool IRAM_ATTR c3_rx_param_probe_payload_count(uint64_t *out)
{
    if(!out || !atomic_load_explicit(&s_bis_configured,memory_order_acquire) ||
        (uint16_t)s_bis_active_payload_count!=s_bis_active_counter) return false;
    *out=s_bis_active_payload_count;return true;
}
void IRAM_ATTR c3_rx_param_probe_bis_anchor(uint32_t *coarse, uint32_t *fine,
                                          uint16_t *uncertainty)
{
    *coarse = s_bis_active_coarse;
    *fine = s_bis_active_fine;
    *uncertainty = s_bis_uncertainty;
}
static DRAM_ATTR uint8_t s_bis_channel;
#if C3_CIS_RE_RX_GROUP_PAIR
static DRAM_ATTR bool s_pair_deadline;
static DRAM_ATTR uint32_t s_pair_deadline_coarse, s_pair_deadline_fine;
#endif
/* Component-owned logical opportunities, never an undocumented radio layout.
 * Separate values are prepared before choosing the one qualified activity. */
typedef struct {
    uint32_t coarse, fine;
    uint8_t channel;
} bis_opportunity_t;
#define CONTROL_SLOT (C3_CIS_RE_DUAL_BIS_RECOVERY ? 6u : C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 3u : 2u)
#define RX_LOGICAL_SLOTS (C3_CIS_RE_DUAL_BIS_RECOVERY ? 7u : C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 4u : 3u)
static DRAM_ATTR bis_opportunity_t s_bis_opportunities[RX_LOGICAL_SLOTS], s_bis_first_opportunities[RX_LOGICAL_SLOTS];

static DRAM_ATTR uint32_t s_bis_prepared_events;
/* Read-only first-to-third retry budget at real native completion. */
static DRAM_ATTR uint32_t s_retry_misses, s_retry_future, s_retry_lead3, s_retry_lead8;
static DRAM_ATTR int32_t s_retry_gap_min, s_retry_gap_max;
#if C3_CIS_RE_BIS_FIRST_THIRD
static DRAM_ATTR bool s_retry_requested;
static DRAM_ATTR uint32_t s_retry_submitted, s_retry_too_late;
#endif


static DRAM_ATTR uint8_t s_bis_index;
static DRAM_ATTR uint32_t s_bis_selected_subevents[3];
static DRAM_ATTR uint32_t s_bis_channel_updates, s_bis_guard_failures;
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY
static DRAM_ATTR uint32_t s_bis2_aa,s_bis2_crc;
#endif
static DRAM_ATTR atomic_uint s_bis_skips, s_bis_skip_batches, s_bis_skip_max;
extern uint16_t lld_exp_sync_pos_tab[];
static DRAM_ATTR atomic_uint s_phase_samples, s_phase_rejected;
static DRAM_ATTR atomic_int s_phase_min, s_phase_max, s_phase_last, s_phase_filtered;
#endif

void c3_rx_param_probe_observe_timestamp(const uint16_t words[10],
                                          uint32_t anchor_coarse, uint32_t anchor_fine,
                                          uint8_t subevent, uint16_t counter, uint32_t applied_hus)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    if (subevent == CONTROL_SLOT) return;
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY
    if(subevent==1u)return; /* BIS2 first-copy label is not BIS1 subevent1. */
#endif /* Logical control slot is control, not an audio copy. */
#endif
    /* Same mapped descriptor fields consumed by ROM400211aa..4002127c.
     * Task-side observation of a copied, error-free 2M packet.
     * Use the record snapshot, never current callback state. */
    if (!words || (words[1] & 15u) || (words[5] & 0xf000u) ||
        (words[6] & 1023u) >= 625u || (words[3] >> 14) != 1u || !s_bis_info.nse) {
        atomic_fetch_add_explicit(&s_phase_rejected, 1u, memory_order_relaxed);
        return;
    }
    uint32_t coarse = words[4] | ((uint32_t)words[5] << 16);
    int32_t fine = 624 - (int32_t)(words[6] & 1023u) -
                   2 * (int32_t)lld_exp_sync_pos_tab[1];
    if (fine < 0) { fine += 625; coarse = (coarse - 1u) & 0x0fffffffu; }
    uint32_t delta = (coarse - anchor_coarse) & 0x0fffffffu;
    if (delta > 32u && delta < 0x0fffffe0u) {
        atomic_fetch_add_explicit(&s_phase_rejected, 1u, memory_order_relaxed);
        return;
    }
    int32_t ticks = delta < 0x08000000u ? (int32_t)delta : (int32_t)delta - 0x10000000;
    if (subevent >= s_bis_info.nse) {
        atomic_fetch_add_explicit(&s_phase_rejected, 1u, memory_order_relaxed);
        return;
    }
    unsigned sub = subevent;
    int32_t error = ticks * 625 + fine - (int32_t)anchor_fine -
                    (int32_t)(2u * sub * s_bis_info.sub_interval_us);
    if (error < -2000 || error > 2000) {
        atomic_fetch_add_explicit(&s_phase_rejected, 1u, memory_order_relaxed);
        return;
    }
    #if C3_CIS_RE_BIS_CLOCK_TRACK
    bool initializing=!s_clock.initialized;
    if (c3_bis_clock_observe(&s_clock, counter, error, applied_hus)) {
        /* Task-only policy: retain a slightly shorter positive packet lead.
         * Convergence remains bounded to1us/event by existing clock logic.
         * No reinterpretation or write of undocumented hardware fields. */
        if(initializing) {
            /* Enforce the target even when acquisition starts below12us.
             * Existing observe() moves toward it by at most1us/event. */
            s_phase_trim_effective_hus=c3_bis_clock_set_lead(
                &s_clock,2*C3_CIS_RE_RX_PHASE_TRIM_US,24);
        }
        atomic_store_explicit(&s_clock_desired, s_clock.correction_hus, memory_order_release);
    }
#else
    (void)counter; (void)applied_hus;
#endif
    unsigned samples = atomic_load_explicit(&s_phase_samples, memory_order_relaxed);
    int32_t filtered = atomic_load_explicit(&s_phase_filtered, memory_order_relaxed);
    if (!samples || error < atomic_load_explicit(&s_phase_min, memory_order_relaxed))
        atomic_store_explicit(&s_phase_min, error, memory_order_relaxed);
    if (!samples || error > atomic_load_explicit(&s_phase_max, memory_order_relaxed))
        atomic_store_explicit(&s_phase_max, error, memory_order_relaxed);
    atomic_store_explicit(&s_phase_last, error, memory_order_relaxed);
    atomic_store_explicit(&s_phase_filtered, samples ? filtered + (error - filtered) / 16 : error,
                          memory_order_relaxed);
    atomic_store_explicit(&s_phase_samples, samples + 1u, memory_order_release);
#else
    (void)words;
    (void)anchor_coarse;
    (void)anchor_fine;
    (void)subevent; (void)counter; (void)applied_hus;
#endif
}

void c3_rx_param_probe_phase_stats(c3_rx_phase_stats_t *stats)
{
    if (!stats) return;
    *stats = (c3_rx_phase_stats_t){0};
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    stats->samples = atomic_load_explicit(&s_phase_samples, memory_order_acquire);
    stats->rejected = atomic_load_explicit(&s_phase_rejected, memory_order_relaxed);
    stats->minimum_hus = atomic_load_explicit(&s_phase_min, memory_order_relaxed);
    stats->maximum_hus = atomic_load_explicit(&s_phase_max, memory_order_relaxed);
    stats->latest_hus = atomic_load_explicit(&s_phase_last, memory_order_relaxed);
    stats->filtered_hus = atomic_load_explicit(&s_phase_filtered, memory_order_relaxed);
    stats->scheduled_skips=atomic_load_explicit(&s_bis_skips,memory_order_relaxed);
    stats->skip_batches=atomic_load_explicit(&s_bis_skip_batches,memory_order_relaxed);
    stats->maximum_skip_batch=atomic_load_explicit(&s_bis_skip_max,memory_order_relaxed);
#endif
}
static DRAM_ATTR atomic_uint s_installed;
extern uint8_t *lld_test_env;
static DRAM_ATTR unsigned s_receive_window_us=C3_CIS_RE_RX_PAIR_WINDOW_US;
#if C3_CIS_RE_RX_DEADLINE_PROBE
static DRAM_ATTR unsigned s_receive_deadline_us=C3_CIS_RE_RX_DEADLINE_US;
#else
static DRAM_ATTR unsigned s_receive_deadline_us=8000u;
#endif
unsigned IRAM_ATTR c3_rx_param_probe_window_us(void) { return s_receive_window_us; }
unsigned IRAM_ATTR c3_rx_param_probe_deadline_us(void) { return s_receive_deadline_us; }
bool c3_rx_param_probe_select_payload_timing(unsigned bytes)
{
    if (!bytes || bytes>200u || lld_test_env) return false;
#if C3_CIS_RE_RX_LONG_PDU_PROBE
    if (xPortInIsrContext()) return false;
    /* Cold session setup only. No active callback may observe a policy change. */
    s_receive_window_us=bytes>155u?930u:780u;
    s_receive_deadline_us=bytes>155u?900u:750u;
#endif
    return true;
}

extern uintptr_t lld_con_env[];
extern uintptr_t *r_plf_funcs_p;
static DRAM_ATTR atomic_uint s_stage;
static DRAM_ATTR uint32_t s_address, s_fault_rx_base;
static DRAM_ATTR uint32_t s_ring_before[6], s_ring_before_status[5];
extern uint8_t *p_lld_env;
static DRAM_ATTR uint16_t s_before[4], s_after[4];
static DRAM_ATTR uint16_t s_activity_before[45], s_activity_after[45];
extern uint8_t *p_llm_env;
#if C3_CIS_RE_RX_BACKING_SLOT1
static DRAM_ATTR uint32_t s_backing_copies, s_backing_programs, s_backing_guards;
static DRAM_ATTR uint32_t s_backing_reason;
#endif

unsigned IRAM_ATTR c3_rx_param_probe_consumer_activity(void)
{
#if C3_CIS_RE_RX_ACTIVITY_ID_ONLY
    if (lld_test_env != NULL &&
        atomic_load_explicit(&s_stage, memory_order_acquire) == 4u &&
        s_address >= 0x3fc80000u && s_address <= 0x3fce0000u - 90u &&
        *(volatile uint16_t *)(s_address + 2u) == C3_CIS_RE_RX_ACTIVITY_ID_VALUE)
        return C3_CIS_RE_RX_ACTIVITY_ID_VALUE;
#endif
    return 0u;
}
static DRAM_ATTR atomic_uint s_end_calls;
static DRAM_ATTR atomic_uint s_end_argument;
static inline bool IRAM_ATTR quota_reached(unsigned count)
{
#if C3_CIS_RE_RX_END_QUOTA > 0
    return count >= C3_CIS_RE_RX_END_QUOTA;
#else
    (void)count;
    return false;
#endif
}
#if C3_CIS_RE_RX_DEADLINE_PROBE
static DRAM_ATTR gptimer_handle_t s_deadline_timer;
static DRAM_ATTR gptimer_alarm_config_t s_deadline_alarm;
static DRAM_ATTR atomic_bool s_deadline_enabled;
static DRAM_ATTR atomic_uint s_deadline_errors;
static DRAM_ATTR uint32_t s_deadline_event, s_deadline_unowned;
static DRAM_ATTR uint32_t s_deadline_coarse[8], s_deadline_fine[8];
#if C3_CIS_RE_RX_COMPLETION_TRACE && C3_CIS_RE_RX_JOB_CALLBACK
/* GPTimer producer only; publish immutable prefix records to task logger. */
typedef struct {
    uint32_t event, arbiter, callback, token, valid, owned;
    uint8_t consumer, producer, count;
    uint32_t hardware_base, hardware_valid, mode, status;
    uint16_t hardware[8];
} deadline_queue_record_t;
static DRAM_ATTR deadline_queue_record_t s_deadline_queue[8];
static DRAM_ATTR atomic_uint s_deadline_queue_count;
static DRAM_ATTR atomic_uintptr_t s_deadline_hw_base;
#endif
static DRAM_ATTR uint32_t s_callback_coarse, s_callback_fine;
static DRAM_ATTR uint32_t s_end_coarse[8], s_end_fine[8], s_end_events[8];
static DRAM_ATTR uint32_t s_request_bb_status[8], s_end_bb_status[8];
static DRAM_ATTR uint32_t s_last_anchor, s_cadence_32, s_cadence_44;
static DRAM_ATTR uint32_t s_cadence_64, s_cadence_other, s_cadence_max;
static DRAM_ATTR uint32_t s_request_coarse, s_request_fine;
static DRAM_ATTR bool s_request_packet;
static DRAM_ATTR uint32_t s_packet_delay_max_hus, s_deadline_delay_max_hus;
static DRAM_ATTR uint32_t s_delays_over_1ms, s_delays_over_2ms, s_delays_over_5ms;
static DRAM_ATTR uint32_t s_delay_samples;
static inline void controller_time(uint32_t *coarse, uint32_t *fine);
static void deadline_arm(void);
static void start_observed_time(uint32_t *coarse, uint32_t *fine);
#endif
#if C3_CIS_RE_RX_REQUEST_EVENT_END
static DRAM_ATTR atomic_uint s_end_requests;
#if C3_CIS_RE_RX_OWNED_END
static DRAM_ATTR uint32_t s_owned_end_checks, s_owned_end_rejected;
#endif
static DRAM_ATTR uint32_t s_request_before, s_request_after, s_request_event;
static DRAM_ATTR atomic_bool s_stop_pending;
#if C3_CIS_RE_RX_DEADLINE_PROBE
static DRAM_ATTR atomic_uint s_end_observation_seq;
static DRAM_ATTR uint32_t s_end_observation[10];
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
static DRAM_ATTR atomic_uint s_received_event;
static DRAM_ATTR uint32_t s_packet_requests, s_deadline_requests;
static DRAM_ATTR uint32_t s_ended_with_data, s_ended_without_data;
void IRAM_ATTR c3_rx_param_probe_note_received(void)
{
    atomic_store_explicit(&s_received_event, c3_rx_param_probe_event_number(), memory_order_release);
}
#endif

/* ROM4002a968..974: hardware bit26 request and separate env+42 cleanup
 * state. Ordinary requests keep env+42=1; explicit task shutdown permits the
 * same request when native TestEnd has changed state to2. Never write state.
 * Fixed request quota; never synthesize an ISR or clear completion bits. */
static void IRAM_ATTR request_end(bool packet)
{
    (void)packet;
#if C3_CIS_RE_RX_JOB_CALLBACK
    if (packet && !c3_radio_callback_probe_packet_end_allowed()) return;
#endif
    uintptr_t env = (uintptr_t)lld_test_env;
    uint32_t event = c3_rx_param_probe_event_number();
    unsigned requests = atomic_load_explicit(&s_end_requests, memory_order_relaxed);
    if (quota_reached(requests) || event == s_request_event ||
        atomic_load_explicit(&s_stage, memory_order_acquire) != 4u ||
        env < 0x3fc80000u || env > 0x3fce0000u - 44u || (env & 3u) ||
        s_address < 0x3fc80000u || s_address > 0x3fce0000u - 90u ||
        (*(volatile uint16_t *)s_address & 0x3fu) != 29u)
        return;
    uint8_t state = *(volatile uint8_t *)(env + 42u);
    if (state != 1u && !(state == 2u &&
        atomic_load_explicit(&s_stop_pending, memory_order_acquire))) return;
#if C3_CIS_RE_RX_OWNED_END
    ++s_owned_end_checks;
    if(!c3_radio_callback_probe_deadline_owned(event)) {
        ++s_owned_end_rejected;return;
    }
#else
    for (unsigned i = 0; i < 10u; ++i)
        if (lld_con_env[i] != 0u) return;
#endif
    volatile uint32_t *mode = (volatile uint32_t *)0x60031000u;
    s_request_before = *mode;
    if ((s_request_before & 0x04000000u) != 0u) return;
#if C3_CIS_RE_RX_DEADLINE_PROBE
    /* Sample on every request, including after bounded log slots fill.
     * Do not change MMIO read cadence at event9. Meaning remains unknown. */
#if C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE
    if (requests < 8u)
        s_request_bb_status[requests] = *(volatile uint32_t *)0x60031060u;
#else
    uint32_t request_status = *(volatile uint32_t *)0x60031060u;
    if (requests < 8u) s_request_bb_status[requests] = request_status;
#endif
#endif
#if C3_CIS_RE_RX_DEADLINE_PROBE
    controller_time(&s_request_coarse, &s_request_fine);
    s_request_packet = packet;
#endif
#if C3_CIS_RE_RX_DEADLINE_PROBE
    atomic_fetch_add_explicit(&s_end_observation_seq, 1u, memory_order_acq_rel);
    s_end_observation[0] = event;
    s_end_observation[1] = s_request_coarse;
    s_end_observation[2] = s_request_fine;
    s_end_observation[3] = s_request_before;
    s_end_observation[4] = *(volatile const uint32_t *)0x60031060u;
    s_end_observation[5] = *(volatile const uint32_t *)(env + 4u);
    s_end_observation[6] = *(volatile const uint32_t *)(env + 8u);
    s_end_observation[7] = ((uint32_t)state << 8) | (packet ? 1u : 0u);
    start_observed_time(&s_end_observation[8], &s_end_observation[9]);
    atomic_fetch_add_explicit(&s_end_observation_seq, 1u, memory_order_release);
#endif
#if C3_CIS_RE_RX_OWNED_END
    /* Do not rely on a caller's earlier snapshot before observations above.
     * Serialize the final owner check, fresh mode read and end write against
     * local controller/timer interrupts. No native call or logging here. */
    portENTER_CRITICAL_SAFE(&s_job_publish_mux);
    if(event==s_request_event || event!=c3_rx_param_probe_event_number() ||
       requests!=atomic_load_explicit(&s_end_requests,memory_order_acquire) ||
       !c3_radio_callback_probe_deadline_owned(event)) {
        portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
        ++s_owned_end_rejected;return;
    }
    s_request_before=*mode;
    if(s_request_before&0x04000000u) {
        portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
        ++s_owned_end_rejected;return;
    }
#endif
    s_request_event = event;
#if C3_CIS_RE_RX_STREAM_PROBE
    if (packet) ++s_packet_requests;
    else ++s_deadline_requests;
#endif
    atomic_store_explicit(&s_end_requests, requests + 1u, memory_order_release);
    *mode = s_request_before | 0x04000000u;
    s_request_after = *mode;
#if C3_CIS_RE_RX_OWNED_END
    portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
#endif
}
void IRAM_ATTR c3_rx_param_probe_request_end(void) { request_end(true); }
#if C3_CIS_RE_RX_OWNED_END
void c3_rx_param_probe_owned_end_log(void)
{
    ESP_LOGI("c3_rx_params","owned end checks=%" PRIu32 " rejected=%" PRIu32
        " requests=%u",s_owned_end_checks,s_owned_end_rejected,
        atomic_load_explicit(&s_end_requests,memory_order_acquire));
}
#endif
#endif


#if CONFIG_C3_CIS_RE_RX_BOUND_END_PROBE
extern uintptr_t __real_r_sch_prog_push(uintptr_t descriptor);
extern uintptr_t *r_ip_funcs_p;
static DRAM_ATTR atomic_uint s_program_patched;
static DRAM_ATTR uint32_t s_unowned_program_blocked, s_unqualified_start_blocked;
static DRAM_ATTR bool s_last_job_published;
static DRAM_ATTR uint8_t s_program_before[32], s_program_after[32];
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
extern uint8_t sch_prog_env[]; /* ROM global object, not a pointer variable. */
extern uint8_t sch_arb_env[]; /* Same recovered object used by callback ownership gate. */
static inline __attribute__((always_inline)) uintptr_t
map_offset(uintptr_t fn, uintptr_t offset);
typedef struct {
    uint8_t input[32], hardware[16];
    uint8_t prior_hw[16], prior_sw[16], software_after[16];
    uint32_t previous_coarse, time_before[2], time_after[2];
    uint8_t producer_after, outstanding_after;
    uint16_t channel_raw;
    uint8_t producer, consumer, outstanding;
} program_trace_t;
static DRAM_ATTR program_trace_t s_program_trace[4];
static DRAM_ATTR atomic_uint s_program_trace_count;
/* Read-only native retirement receipt; current entry remains valid until
 * the EOF callback returns. Raw offsets evidenced in scheduler_layout.md. */
static DRAM_ATTR uint32_t s_queue_retired, s_queue_retirement_unconfirmed;
static DRAM_ATTR uint32_t s_queue_job_receipts, s_queue_other_receipts;
static DRAM_ATTR uint32_t s_queue_other_callback;
#endif


/* Caller builds a synchronous stack descriptor. Preserve all bytes except
 * +26 after verifying stock test producer and current guarded activity.
 * No private structure layout declaration or retained controller pointer. */
IRAM_ATTR uintptr_t
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE
c3_rx_param_program_push(uintptr_t descriptor)
#else
__wrap_r_sch_prog_push(uintptr_t descriptor)
#endif
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    bool job_prepared = false;
    s_last_job_published = false;
#endif
    if (descriptor >= 0x3fc80000u && descriptor <= 0x3fce0000u - 32u &&
        !(descriptor & 3u) && lld_test_env != 0 && r_ip_funcs_p != 0 &&
        atomic_load_explicit(&s_stage, memory_order_acquire) == 4u) {
        volatile uint8_t *raw = (volatile uint8_t *)descriptor;
        uintptr_t expected = r_ip_funcs_p[516u / sizeof(uintptr_t)];
        if (expected != 0 && *(volatile uintptr_t *)descriptor == expected &&
            raw[24] == 0u && raw[25] == 0u && raw[26] == 0u &&
            *(volatile uint32_t *)(descriptor + 12u) == RX_PROGRAM_DURATION_HUS) {
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
            /* Sync producer carries object+8 to descriptor+8; DTM zeroes it.
             * Shared programmer bounds fine<625. Preserve selected RX time. */
            uintptr_t env = (uintptr_t)lld_test_env;
            if (env >= 0x3fc80000u && env <= 0x3fce0000u - 44u && !(env & 3u)) {
                uint32_t fine = *(volatile uint32_t *)(env + 8u);
                if (fine < 625u) *(volatile uint32_t *)(descriptor + 8u) = fine;
            }
#endif
            bool first = atomic_load_explicit(&s_program_patched,
                                               memory_order_relaxed) == 0u;
            if (first)
                for (unsigned i = 0; i < 32u; ++i) s_program_before[i] = raw[i];
            raw[26] = 1u;
#if C3_CIS_RE_RX_BACKING_SLOT1
            /* Exclusive, single-window experiment; no logical allocator is
             * called and no multi-event ownership is implied. Check native
             * selected slot free state, preserve RX counters after initial copy.
             * Historical option name SLOT1 also gates isolated backing2 tests. */
            const unsigned slot = C3_CIS_RE_RX_ACTIVITY_ID_VALUE;
            bool allowed = c3_sync_probe_activity_released();
            uint32_t reason = allowed ? 0u : 1u;
            for (unsigned i = 0; i < 10u; ++i)
                if (lld_con_env[i] != 0u) { allowed = false; reason |= 2u; }
            uintptr_t llm = (uintptr_t)p_llm_env;
            if (llm < 0x3fc80000u || llm > 0x3fce0000u - 12u) {
                allowed = false; reason |= 4u;
            }
            uintptr_t slots = allowed ? *(volatile uintptr_t *)(llm + 8u) : 0;
            if (slots < 0x3fc80000u || slots > 0x3fce0000u - (slot + 1u) * 68u ||
                *(volatile uint8_t *)(slots + slot * 68u + 64u) != 0u)
                { allowed = false; reason |= 8u; }
            uintptr_t destination = allowed ? map_offset(
                r_plf_funcs_p[188u / sizeof(uintptr_t)], 0x400u + slot * 90u) : 0;
            if (destination < 0x3fc80000u || destination > 0x3fce0000u - 90u ||
                (destination & 1u)) { allowed = false; reason |= 16u; }
            if (allowed && !s_backing_copies) {
                volatile uint16_t *source = (volatile uint16_t *)s_address;
                volatile uint16_t *target = (volatile uint16_t *)destination;
                if (source[1] != slot) { allowed = false; reason |= 32u; }
                if (source[2] != 0x1004u) { allowed = false; reason |= 64u; }
                if (source[14] != 0u) { allowed = false; reason |= 128u; }
                if ((target[1] & 31u) != slot) { allowed = false; reason |= 256u; }
                /* Copy only stores recovered in RX constructor and start
                 * power helper. Keep destination identity and opaque fields,
                 * including +86; source-tail-zero was not a native contract.
                 * +24 is the recovered RF-helper value, not a guessed gain. */
                if (allowed) {
#define COPY_RX_HALFWORD(offset) target[(offset)/2u] = source[(offset)/2u]
                    COPY_RX_HALFWORD(0); COPY_RX_HALFWORD(4);
                    COPY_RX_HALFWORD(12); COPY_RX_HALFWORD(14);
                    COPY_RX_HALFWORD(16); COPY_RX_HALFWORD(18);
                    COPY_RX_HALFWORD(22); COPY_RX_HALFWORD(24);
                    COPY_RX_HALFWORD(26); COPY_RX_HALFWORD(40);
                    COPY_RX_HALFWORD(42); COPY_RX_HALFWORD(74);
                    COPY_RX_HALFWORD(76); COPY_RX_HALFWORD(78);
#undef COPY_RX_HALFWORD
                    ++s_backing_copies;
                }
            }
            if (allowed) {
                *(volatile uint16_t *)(destination + 22u) =
                    *(volatile uint16_t *)(s_address + 22u);
                raw[24] = (uint8_t)slot;
                ++s_backing_programs;
            } else { ++s_backing_guards; s_backing_reason = reason; }
#endif
#if C3_CIS_RE_RX_JOB_CALLBACK
            job_prepared = c3_radio_callback_probe_prepare(descriptor,
                (uint8_t)(*(volatile uint16_t *)(s_address + 22u) & 63u));
#endif
            if (first)
                for (unsigned i = 0; i < 32u; ++i) s_program_after[i] = raw[i];
            atomic_fetch_add_explicit(&s_program_patched, 1u, memory_order_release);
        }
    }
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if C3_CIS_RE_RX_REPLACE_START && C3_CIS_RE_RX_JOB_CALLBACK
    if (!job_prepared) {
        ++s_unowned_program_blocked;
        return 0u;
    }
#endif
    unsigned count = atomic_load_explicit(&s_program_trace_count, memory_order_relaxed);
    bool capture = count < 4u && descriptor >= 0x3fc80000u &&
        descriptor <= 0x3fce0000u - 32u && !(descriptor & 3u) &&
        lld_test_env != NULL && r_ip_funcs_p != NULL && r_plf_funcs_p != NULL &&
        atomic_load_explicit(&s_stage, memory_order_acquire) == 4u &&
        (job_prepared || *(volatile uintptr_t *)descriptor == r_ip_funcs_p[516u / sizeof(uintptr_t)]);
#if C3_CIS_RE_RX_JOB_CALLBACK
    capture = capture && job_prepared;
#endif
    uint8_t slot = 0;
    uintptr_t base = 0;
    if (capture) {
        slot = *(volatile uint8_t *)(sch_prog_env + 257u);
        base = map_offset(r_plf_funcs_p[188u / sizeof(uintptr_t)], 0u);
        capture = slot < 16u && base >= 0x3fc80000u && base <= 0x3fce0000u - 256u;
#if C3_CIS_RE_RX_COMPLETION_TRACE && C3_CIS_RE_RX_JOB_CALLBACK
        if(capture) atomic_store_explicit(&s_deadline_hw_base,base,memory_order_release);
#endif
    }
    if (capture) {
        program_trace_t *trace = &s_program_trace[count];
        trace->producer = slot;
        trace->consumer = *(volatile uint8_t *)(sch_prog_env + 256u);
        trace->outstanding = *(volatile uint8_t *)(sch_prog_env + 258u);
        for (unsigned i=0;i<32;i++) trace->input[i]=((volatile uint8_t *)descriptor)[i];
        trace->channel_raw = *(volatile uint16_t *)(s_address + 22u);
    }
#if C3_CIS_RE_SCHED_PROGRAM_GUARD
    const bool guarded = r_ip_funcs_p &&
        c3_sched_program_guard_is_target(r_ip_funcs_p[0x6c8u / 4u]);
    if (guarded && !job_prepared) {
        ++s_unowned_program_blocked;
        return 0u;
    }
#endif
    uintptr_t result;
#if C3_CIS_RE_RX_JOB_CALLBACK
    if (job_prepared) {
        portENTER_CRITICAL_SAFE(&s_job_publish_mux);
        if (!c3_radio_callback_probe_publication_begin(descriptor)) {
            portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
            ++s_unowned_program_blocked;
            return 0u;
        }
        if (capture) {
            program_trace_t *trace = &s_program_trace[count];
            trace->producer = *(volatile uint8_t *)(sch_prog_env + 257u);
            trace->consumer = *(volatile uint8_t *)(sch_prog_env + 256u);
            trace->outstanding = *(volatile uint8_t *)(sch_prog_env + 258u);
            slot = trace->producer;
            capture = slot < 16u;
            if (capture) {
                for (unsigned i=0;i<16u;++i) {
                    trace->prior_hw[i]=((volatile uint8_t *)(base+slot*16u))[i];
                    trace->prior_sw[i]=((volatile uint8_t *)(sch_prog_env+slot*16u))[i];
                }
                trace->previous_coarse=*(volatile uint32_t *)(sch_prog_env+((slot-1u)&15u)*16u);
                controller_time(&trace->time_before[0], &trace->time_before[1]);
            }
        }
        uint8_t before = *(volatile uint8_t *)(sch_prog_env + 257u);
#if C3_CIS_RE_RX_GROUP_PAIR
        uint8_t before_outstanding = *(volatile uint8_t *)(sch_prog_env + 258u);
#endif
#if C3_CIS_RE_RT_SCHED
        if (c3_rt_sched_state()->active) {
            if (!c3_rt_sched_prog_push((void *)descriptor)) {
                c3_radio_callback_probe_commit(false, descriptor);
                portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
                ++s_unowned_program_blocked;
                return 0u;
            }
            result = 0;
        } else
#elif C3_CIS_RE_SCHED_PROGRAM_GUARD
        if (guarded) {
            c3_sched_guard_push_result_t receipt =
                c3_sched_program_guard_submit((void *)descriptor);
            if (receipt != C3_SCHED_PUSH_CONFIRMED) {
                c3_radio_callback_probe_commit(false, descriptor);
                portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
                ++s_unowned_program_blocked;
                return 0u;
            }
            /* The guarded path uses queue advancement, not a machine return. */
            result = 0;
        } else
#endif
        {
            result = __real_r_sch_prog_push(descriptor);
        }
        uint8_t after = *(volatile uint8_t *)(sch_prog_env + 257u);
        s_last_job_published = after == ((before + 1u) & 15u);
#if C3_CIS_RE_RX_GROUP_PAIR
        s_last_job_published = s_last_job_published &&
            *(volatile uint8_t *)(sch_prog_env + 258u) == (uint8_t)(before_outstanding + 1u);
#endif
        c3_radio_callback_probe_commit(s_last_job_published, descriptor);
        if (capture) {
            program_trace_t *trace = &s_program_trace[count];
            controller_time(&trace->time_after[0], &trace->time_after[1]);
            trace->producer_after=after;
            trace->outstanding_after=*(volatile uint8_t *)(sch_prog_env+258u);
            for (unsigned i=0;i<16u;++i) {
                trace->hardware[i]=((volatile uint8_t *)(base+slot*16u))[i];
                trace->software_after[i]=((volatile uint8_t *)(sch_prog_env+slot*16u))[i];
            }
        }
#if C3_CIS_RE_RX_GROUP_PAIR
        if (s_last_job_published && !c3_radio_callback_probe_publish_pair_tail())
            ++s_unowned_program_blocked; /* Accepted first remains owned. */
#endif
        portEXIT_CRITICAL_SAFE(&s_job_publish_mux);
    } else
#else
    (void)job_prepared;
#endif
#if C3_CIS_RE_RT_SCHED
        if (c3_rt_sched_state()->active) {
            result = c3_rt_sched_prog_push((void *)descriptor) ? 0u : UINTPTR_MAX;
        } else
#endif
        {
            result = __real_r_sch_prog_push(descriptor);
        }
    if (capture) {
#if !C3_CIS_RE_RX_JOB_CALLBACK
        for (unsigned i=0;i<16;i++)
            s_program_trace[count].hardware[i]=((volatile uint8_t *)(base + slot*16u))[i];
#endif
        atomic_store_explicit(&s_program_trace_count,count+1u,memory_order_release);
    }
    return result;
#else
    return __real_r_sch_prog_push(descriptor);
#endif
}
#endif

/* Existing ISR wrapper ABI evidence: notes/acl_lifecycle.md and
 * notes/scheduler_layout.md. Forward normally; never synthesize completion. */
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
#include "c3_acl_bis_single.h"
#endif
IRAM_ATTR uintptr_t __wrap_r_sch_prog_end_isr_hack(uintptr_t raw)
{
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    unsigned single_ticket=c3_acl_bis_single_end_before();
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
    unsigned controller_rx_ticket=c3_acl_controller_rx_end_before();
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    #if C3_CIS_RE_RX_COMPLETION_TRACE
    c3_rx_completion_record_t completion;
    bool completion_valid = false;
    uintptr_t completion_hw_base=0u;
    #endif
    bool observe_queue = lld_test_env != 0 && c3_rx_param_probe_event_number() != 0u;
    uint8_t consumer_before = 0, producer_before = 0, count_before = 0, valid_before = 0;
    uint32_t job_token = 0, callback_before = 0;
    if (observe_queue) {
        consumer_before = *(volatile uint8_t *)(sch_prog_env + 256u);
        producer_before = *(volatile uint8_t *)(sch_prog_env + 257u);
        count_before = *(volatile uint8_t *)(sch_prog_env + 258u);
        if (consumer_before < 16u) {
            valid_before = *(volatile uint8_t *)(sch_prog_env + 16u * consumer_before + 12u);
            if (valid_before) {
                volatile uint32_t *entry = (volatile uint32_t *)(sch_prog_env + 16u * consumer_before);
                callback_before = entry[1];
                job_token = c3_radio_callback_probe_queue_token(callback_before, entry[2]);
            }
        }
    }
#endif
    unsigned periodic_token=c3_sync_probe_end_entry(raw);
    if (lld_test_env != 0) {
#if C3_CIS_RE_RX_DEADLINE_PROBE
#if C3_CIS_RE_RX_STREAM_PROBE
        uint32_t event = c3_rx_param_probe_event_number();
        if (event != 0u && (C3_CIS_RE_RX_END_QUOTA == 0u || event <= C3_CIS_RE_RX_END_QUOTA)) {
            if (atomic_load_explicit(&s_received_event, memory_order_acquire) == event)
                ++s_ended_with_data;
            else ++s_ended_without_data;
        }
#endif
        unsigned n = atomic_load_explicit(&s_end_calls, memory_order_relaxed);
        uint32_t end_coarse, end_fine;
        controller_time(&end_coarse, &end_fine);
#if C3_CIS_RE_RX_COMPLETION_TRACE
        if (observe_queue && job_token && event && s_bis_active_sub < RX_LOGICAL_SLOTS && s_bis_info.nse == 3u) {
            completion.event = event;
            completion.flags = atomic_load_explicit(&s_received_event, memory_order_acquire) == event;
            completion.eof_coarse = end_coarse; completion.eof_fine = end_fine;
            completion.middle_coarse = s_bis_opportunities[1].coarse;
            completion.middle_fine = s_bis_opportunities[1].fine;
            completion.subevent=s_bis_active_sub;
            completion.bis_counter=s_bis_active_counter;
            completion.anchor_coarse=s_bis_opportunities[s_bis_active_sub].coarse;
            completion.anchor_fine=s_bis_opportunities[s_bis_active_sub].fine;
            completion.next_valid = s_bis_active_sub + 1u < RX_LOGICAL_SLOTS;
            completion.next_coarse = completion.next_valid ?
                s_bis_opportunities[s_bis_active_sub + 1u].coarse : 0u;
            completion.next_fine = completion.next_valid ?
                s_bis_opportunities[s_bis_active_sub + 1u].fine : 0u;
            completion.mode_before=*(volatile uint32_t *)0x60031000u;
            completion.status_before=*(volatile uint32_t *)0x60031060u;
            completion.mode_after=completion.status_after=0u;
            completion.hw_valid=0u;
            completion.hw_head_before=completion.hw_next_before=0u;
            completion.hw_head_after=completion.hw_next_after=0u;
            completion_hw_base=atomic_load_explicit(&s_deadline_hw_base,memory_order_acquire);
            if(consumer_before<16u && completion_hw_base>=0x3fc80000u &&
               completion_hw_base<=0x3fce0000u-256u) {
                completion.hw_valid=1u;
                completion.hw_head_before=*(volatile uint16_t *)(completion_hw_base+16u*consumer_before);
                completion.hw_next_before=*(volatile uint16_t *)(completion_hw_base+16u*((consumer_before+1u)&15u));
            }
            completion_valid = true;
        }
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_STREAM_PROBE
        if (event && s_bis_active_sub == 0u && s_bis_info.nse == 3u &&
            atomic_load_explicit(&s_received_event, memory_order_acquire) != event) {
            const bis_opportunity_t *third = &s_bis_opportunities[2];
            uint32_t delta = (third->coarse - end_coarse) & 0x0fffffffu;
            int32_t ticks = delta < 0x08000000u ? (int32_t)delta :
                           (int32_t)delta - 0x10000000;
            /* Restrict multiplication to nearby same-event observations. */
            if (ticks >= -320 && ticks <= 320) {
                int32_t gap = ticks * 625 + (int32_t)third->fine - (int32_t)end_fine;
                if (!s_retry_misses || gap < s_retry_gap_min) s_retry_gap_min = gap;
                if (!s_retry_misses || gap > s_retry_gap_max) s_retry_gap_max = gap;
                ++s_retry_misses;
                if (gap > 0) ++s_retry_future;
                if (gap >= 1875) ++s_retry_lead3;
                if (gap >= 5000) ++s_retry_lead8;
#if C3_CIS_RE_BIS_FIRST_THIRD
                /* 3 observed lead ticks +125HUS margin, rechecked at insertion. */
                if (gap >= 2000) s_retry_requested = true;
#endif
            }
        }
#endif
        if (s_request_event == c3_rx_param_probe_event_number() && s_request_event != 0u) {
            uint32_t coarse_delta = (end_coarse - s_request_coarse) & 0x0fffffffu;
            /* Only short observations qualify; exclude ambiguous wraps/stale requests. */
            if (coarse_delta < 320u) {
                int32_t delay = (int32_t)(coarse_delta * 625u) +
                                (int32_t)end_fine - (int32_t)s_request_fine;
                if (delay >= 0) {
                    uint32_t hus = (uint32_t)delay;
                    uint32_t *maximum = s_request_packet ? &s_packet_delay_max_hus :
                                                          &s_deadline_delay_max_hus;
                    if (hus > *maximum) *maximum = hus;
                    ++s_delay_samples;
                    if (hus > 2000u) ++s_delays_over_1ms;
                    if (hus > 4000u) ++s_delays_over_2ms;
                    if (hus > 10000u) ++s_delays_over_5ms;
                }
            }
        }
#if !C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE
        uint32_t end_status = *(volatile uint32_t *)0x60031060u;
#endif
        if (n < 8u) {
            s_end_coarse[n] = end_coarse;
            s_end_fine[n] = end_fine;
            s_end_events[n] = c3_rx_param_probe_event_number();
#if C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE
            s_end_bb_status[n] = *(volatile uint32_t *)0x60031060u;
#else
            s_end_bb_status[n] = end_status;
#endif
        }
#endif
        atomic_store_explicit(&s_end_argument, (unsigned)raw, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_end_calls, 1u, memory_order_relaxed);
    }
#if C3_CIS_RE_ACL_CONTROLLER_RX
    if(controller_rx_ticket)c3_acl_epoch_transition_begin();
#endif
#if C3_CIS_RE_RT_SCHED
    uintptr_t result=c3_rt_sched_prog_end() ? 0u : UINTPTR_MAX;
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    /* The replacement entry is void. The queue receipt, not a0, proves retirement. */
    uintptr_t result=c3_sched_runtime_native_finish_dispatch(C3_FINISH_END) ? 0u : UINTPTR_MAX;
#else
    uintptr_t result=__real_r_sch_prog_end_isr_hack(raw);
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
    if(controller_rx_ticket)c3_acl_epoch_transition_end();
#endif
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    c3_acl_bis_single_end_after(single_ticket);
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
    c3_acl_controller_rx_end_after(controller_rx_ticket);
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    if (observe_queue) {
        bool retired = consumer_before < 16u && valid_before != 0u && count_before != 0u &&
            *(volatile uint8_t *)(sch_prog_env + 16u * consumer_before + 12u) == 0u &&
            *(volatile uint8_t *)(sch_prog_env + 257u) == producer_before &&
            *(volatile uint8_t *)(sch_prog_env + 258u) == (uint8_t)(count_before - 1u);
        if (retired) {
            ++s_queue_retired;
            if (job_token) ++s_queue_job_receipts;
            else {
                ++s_queue_other_receipts;
                s_queue_other_callback = callback_before;
            }
        }
        else ++s_queue_retirement_unconfirmed;
#if C3_CIS_RE_RX_COMPLETION_TRACE
        if(completion_valid) {
            completion.mode_after=*(volatile uint32_t *)0x60031000u;
            completion.status_after=*(volatile uint32_t *)0x60031060u;
        }
        if(completion_valid && completion.hw_valid) {
            /* Observe immediately after native end/reset, before our next timer arm. */
            completion.hw_head_after=*(volatile uint16_t *)(completion_hw_base+16u*consumer_before);
            completion.hw_next_after=*(volatile uint16_t *)(completion_hw_base+16u*((consumer_before+1u)&15u));
        }
#endif
        c3_radio_callback_probe_queue_retired(job_token, consumer_before, retired);
#if C3_CIS_RE_RX_COMPLETION_TRACE
        if (completion_valid) {
            completion.flags |= (retired && job_token) ? 2u : 0u;
            if(atomic_load_explicit(&s_received_event,memory_order_acquire)==completion.event)
                completion.flags |= 4u;
            controller_time(&completion.exit_coarse, &completion.exit_fine);
            c3_rx_completion_trace_push(&completion);
        }
#endif
    }
#endif
    c3_sync_probe_end_exit(periodic_token);
    return result;
}

#if CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE
static DRAM_ATTR uint16_t s_control_before, s_control_after;
static DRAM_ATTR uint32_t s_mmio_before, s_mmio_after;
static DRAM_ATTR uint32_t s_next_anchor, s_insertions, s_starts;
#if C3_CIS_RE_RX_RESERVATION_PROBE
static DRAM_ATTR uint32_t s_reservation_changes, s_reservation_bad;
#if C3_CIS_RE_RX_CHANNEL_PROBE
static DRAM_ATTR uint32_t s_channel_on, s_channel_off, s_channel_guard;
#endif
#endif
#if C3_CIS_RE_RX_REQUEST_EVENT_END
uint32_t IRAM_ATTR c3_rx_param_probe_event_number(void) { return s_starts; }
bool c3_rx_param_probe_completion_quota_reached(void)
{
    return quota_reached(atomic_load_explicit(&s_end_calls, memory_order_acquire));
}
#endif
#if C3_CIS_RE_RX_CLEAR_DTM_CONTROL
static DRAM_ATTR uint32_t s_dtm_control_before, s_dtm_control_after;
#endif
static DRAM_ATTR uint32_t s_requested[8], s_observed[8], s_observed_fine[8];
#if C3_CIS_RE_RX_DEADLINE_PROBE
static void IRAM_ATTR start_observed_time(uint32_t *coarse, uint32_t *fine)
{
    *coarse = s_callback_coarse;
    *fine = s_callback_fine;
}
#endif
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
static DRAM_ATTR uint16_t s_window_before, s_window_after;
#endif
static inline void IRAM_ATTR __attribute__((always_inline))
controller_time(uint32_t *coarse, uint32_t *fine)
{
    register uint32_t a0_value __asm__("a0");
    register uint32_t a1_value __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0_value), "=r"(a1_value)
                     : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    *coarse = a0_value;
    *fine = a1_value;
}
void IRAM_ATTR c3_rx_param_probe_time(uint32_t *coarse, uint32_t *fine)
{
    controller_time(coarse, fine);
}
#endif

static inline uintptr_t IRAM_ATTR __attribute__((always_inline))
map_offset(uintptr_t fn, uintptr_t offset)
{
    register uintptr_t a0_value __asm__("a0") = offset;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(a0_value) : "r"(fn)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return a0_value;
}

#if C3_CIS_RE_RX_SUBMIT_TRACE
/* Eight middle publications only. No native state write or inferred layout. */
static DRAM_ATTR uint32_t s_submit_trace[8][10];
static DRAM_ATTR atomic_uint s_submit_count;
static DRAM_ATTR uintptr_t s_submit_hw;
static DRAM_ATTR unsigned s_submit_slot;
static DRAM_ATTR bool s_submit_pending;
/* Archive call boundary has no arguments/return consumed; preserve native once. */
extern void __real_r_sch_prog_et_state_reset(void);
static DRAM_ATTR uint32_t s_reset_trace[8][10];
static DRAM_ATTR atomic_uint s_reset_count;
void IRAM_ATTR __wrap_r_sch_prog_et_state_reset(void)
{
    unsigned n=atomic_load_explicit(&s_reset_count,memory_order_relaxed);
    bool capture=n<8u && lld_test_env && r_plf_funcs_p && r_plf_funcs_p[47];
    uint32_t record[10];
    uintptr_t hw=0;unsigned head=0,next=0;
    if(capture){
        head=*(volatile uint8_t *)(sch_prog_env+256u);next=(head+1u)&15u;
        hw=map_offset(r_plf_funcs_p[47],0u);
        capture=head<16u && hw>=0x3fc80000u && hw<=0x3fce0000u-256u && !(hw&1u);
        if(capture){
            record[0]=c3_rx_param_probe_event_number();
            controller_time(&record[1],&record[2]);
            record[3]=head | ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<8);
            record[4]=*(volatile uint16_t *)(hw+16u*head) |
                ((uint32_t)*(volatile uint16_t *)(hw+16u*next)<<16);
            volatile uint32_t *a=(volatile uint32_t *)(sch_prog_env+16u*head);
            record[5]=c3_radio_callback_probe_queue_token(a[1],a[2]);
        }
    }
#if C3_CIS_RE_RT_SCHED
    if (!c3_rt_sched_reconcile()) {
        __builtin_trap();
    }
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES && !C3_CIS_RE_RT_SCHED
    if (!c3_sched_runtime_native_reconcile()) {
        __builtin_trap();
    }
#else
    __real_r_sch_prog_et_state_reset();
#endif
    if(capture){
        record[6]=*(volatile uint8_t *)(sch_prog_env+256u) |
            ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<8);
        record[7]=*(volatile uint16_t *)(hw+16u*head) |
            ((uint32_t)*(volatile uint16_t *)(hw+16u*next)<<16);
        controller_time(&record[8],&record[9]);
        for(unsigned j=0;j<10u;++j)s_reset_trace[n][j]=record[j];
        atomic_store_explicit(&s_reset_count,n+1u,memory_order_release);
    }
}
void IRAM_ATTR c3_rx_param_probe_submit_begin(const uint32_t descriptor[8], uint32_t token)
{
    s_submit_pending=false;
    unsigned n=atomic_load_explicit(&s_submit_count,memory_order_relaxed);
    if(n>=8u || !r_plf_funcs_p || !r_plf_funcs_p[47]) return;
    unsigned slot=*(volatile uint8_t *)(sch_prog_env+257u);
    if(slot>=16u) return;
    uintptr_t hw=map_offset(r_plf_funcs_p[47],0u);
    if(hw<0x3fc80000u || hw>0x3fce0000u-256u || (hw&1u)) return;
    uint32_t *r=s_submit_trace[n];
    r[0]=token;r[1]=descriptor[1];r[2]=descriptor[2];
    r[5]=slot;r[6]=*(volatile uint16_t *)(hw+slot*16u);
    s_submit_hw=hw;s_submit_slot=slot;s_submit_pending=true;
    controller_time(&r[3],&r[4]);
}
void IRAM_ATTR c3_rx_param_probe_submit_end(void)
{
    if(!s_submit_pending) return;
    unsigned n=atomic_load_explicit(&s_submit_count,memory_order_relaxed);
    uint32_t *r=s_submit_trace[n];
    controller_time(&r[8],&r[9]);
    r[7]=*(volatile uint16_t *)(s_submit_hw+s_submit_slot*16u);
    s_submit_pending=false;
    atomic_store_explicit(&s_submit_count,n+1u,memory_order_release);
}
#endif

#if C3_CIS_RE_RX_SKIP_TRACE
/* Same raw boundary already observed by ACL trace; no return semantics inferred. */
extern uintptr_t __real_r_sch_prog_skip_isr(uintptr_t raw);
static DRAM_ATTR uint32_t s_skip_trace[8][14];
static DRAM_ATTR atomic_uint s_skip_trace_count;
static uint32_t IRAM_ATTR queue_shape(void)
{
    return *(volatile uint8_t *)(sch_prog_env+256u) |
           ((uint32_t)*(volatile uint8_t *)(sch_prog_env+257u)<<8) |
           ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<16);
}
uintptr_t IRAM_ATTR __wrap_r_sch_prog_skip_isr(uintptr_t raw)
{
    unsigned n=atomic_load_explicit(&s_skip_trace_count,memory_order_relaxed);
    uint32_t shape=queue_shape();
    unsigned head=shape&255u, next=(head+1u)&15u;
    uint32_t record[14];
#if C3_CIS_RE_RX_SKIP_RETIRE
    bool receipt_enabled=true;
#else
    bool receipt_enabled=false;
#endif
    bool capture=(n<8u || receipt_enabled) && head<16u && lld_test_env && r_plf_funcs_p && r_plf_funcs_p[47];
    if(capture){
        uint32_t *r=record;
        r[0]=c3_rx_param_probe_event_number();controller_time(&r[1],&r[2]);r[3]=shape;
        uintptr_t hw=map_offset(r_plf_funcs_p[47],0u);
        capture=hw>=0x3fc80000u && hw<=0x3fce0000u-256u && !(hw&1u);
        if(capture){
            volatile uint32_t *a=(volatile uint32_t *)(sch_prog_env+16u*head);
            volatile uint32_t *b=(volatile uint32_t *)(sch_prog_env+16u*next);
            r[4]=c3_radio_callback_probe_queue_token(a[1],a[2]);
            r[5]=c3_radio_callback_probe_queue_token(b[1],b[2]);
            r[6]=*(volatile uint16_t *)(hw+16u*head) |
                  ((uint32_t)*(volatile uint16_t *)(hw+16u*next)<<16);
            r[8]=*(volatile uint8_t *)((uintptr_t)a+12u) |
                  ((uint32_t)*(volatile uint8_t *)((uintptr_t)b+12u)<<8);
            /* Existing native read locations; raw values, no bit semantics inferred. */
            r[10]=*(volatile const uint32_t *)0x60031000u;
            r[11]=*(volatile const uint32_t *)0x60031060u;
            r[12]=*(volatile const uint16_t *)(hw+16u*head+10u) |
                ((uint32_t)*(volatile const uint16_t *)(hw+16u*next+10u)<<16);
            r[13]=*(volatile const uint16_t *)(hw+16u*head+12u) |
                ((uint32_t)*(volatile const uint16_t *)(hw+16u*next+12u)<<16);
        }
    }
#if C3_CIS_RE_RT_SCHED
    uintptr_t result=c3_rt_sched_prog_skip() ? 0u : UINTPTR_MAX;
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    /* The replacement entry is void. The queue receipt, not a0, proves retirement. */
    uintptr_t result=c3_sched_runtime_native_finish_dispatch(C3_FINISH_SKIP) ? 0u : UINTPTR_MAX;
#else
    uintptr_t result=__real_r_sch_prog_skip_isr(raw);
#endif
    if(capture){
        uint32_t *r=record;r[7]=queue_shape();
        r[9]=*(volatile uint8_t *)(sch_prog_env+16u*head+12u) |
             ((uint32_t)*(volatile uint8_t *)(sch_prog_env+16u*next+12u)<<8);
#if C3_CIS_RE_RX_SKIP_RETIRE
        /* Qualify ONLY the observed two-job head-preserved/tail-cleared case.
         * Other shapes retain ownership; never infer release from status4 alone. */
        bool tail_receipt=(r[3]>>16)==2u && ((r[3]>>8)&255u)==((head+2u)&15u) &&
            r[4] && r[5] && (r[4]&3u)==0u && (r[5]&3u)==1u && (r[4]>>2)==(r[5]>>2) &&
            ((r[6]>>3)&7u)==2u && ((r[6]>>19)&7u)==6u && r[8]==0x0101u &&
            r[7]==(head | (((head+1u)&15u)<<8) | (1u<<16)) && r[9]==1u;
        if(tail_receipt) c3_radio_callback_probe_queue_retired(r[5],next,true);
#endif
        if(n<8u){
            for(unsigned j=0;j<14u;++j)s_skip_trace[n][j]=record[j];
            atomic_store_explicit(&s_skip_trace_count,n+1u,memory_order_release);
        }
    }
    return result;
}
#endif

bool c3_rx_param_probe_backing_inventory(void)
{
    if (!r_plf_funcs_p || !r_plf_funcs_p[188u/sizeof(uintptr_t)] || lld_test_env)
        return false;
    uintptr_t llm=(uintptr_t)p_llm_env;
    if (llm<0x3fc80000u || llm>0x3fce0000u-12u) return false;
    uintptr_t slots=*(volatile const uintptr_t *)(llm+8u);
    unsigned count=CONFIG_BT_CTRL_BLE_MAX_ACT_EFF;
    if (count<1u || count>10u || slots<0x3fc80000u || slots>0x3fce0000u-count*68u)
        return false;
    ESP_LOGI("c3_rx_params","backing audit configured_activities=%u",count);
    bool identities=true;
    for (unsigned slot=0;slot<(C3_CIS_RE_DUAL_BIS_RECOVERY?count:C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 5u : 4u);++slot) {
        uintptr_t address=map_offset(r_plf_funcs_p[188u/sizeof(uintptr_t)],0x400u+slot*90u);
        if (address<0x3fc80000u || address>0x3fce0000u-90u || (address&1u)) return false;
        volatile const uint16_t *record=(volatile const uint16_t *)address;
        unsigned state=slot<count ? *(volatile const uint8_t *)(slots+slot*68u+64u) : 255u;
        identities=identities && (record[1]&31u)==slot;
        ESP_LOGI("c3_rx_params","backing audit slot=%u address=%08" PRIxPTR
            " id=%04x mode=%04x phy=%04x window=%04x maxlen=%04x opaque86=%04x"
            " logical_present=%u raw_state=%u",
            slot,address,record[1],record[0],record[2],record[13],record[20],record[43],
            slot<count,state);
    }
    return identities;
}

#if C3_CIS_RE_DUAL_RECORD_BASE >= 2
static uint8_t s_spare_before[90];
static uintptr_t s_spare_address;
static bool s_spare_held;
static uint32_t s_record8_before;
bool c3_rx_param_probe_spare_record(bool begin)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    if(begin) {
        if(s_spare_held || !c3_sync_probe_retained_scan_idle() || !r_plf_funcs_p || !r_plf_funcs_p[47])return false;
        const unsigned spare=C3_CIS_RE_DUAL_RECORD_BASE==3?2u:1u;
        uintptr_t address=map_offset(r_plf_funcs_p[47],0x400u+90u*spare);
        if(address<0x3fc80000u || address>0x3fce0000u-90u || (address&1u) ||
           (*(volatile uint16_t *)(address+2u)&31u)!=spare)return false;
        s_spare_address=address;
        s_record8_before=c3_dtm_probe_record8_payloads();
        for(unsigned i=0;i<90u;i++)s_spare_before[i]=*(volatile uint8_t *)(address+i);
        s_spare_held=true;
        ESP_LOGI("c3_rx_params","spare record%u snapshot captured",spare);
        return true;
    }
    if(!s_spare_held)return false;
    unsigned changed=0,first=90u;
    for(unsigned i=0;i<90u;i++)if(s_spare_before[i]!=*(volatile uint8_t *)(s_spare_address+i)) {
        changed++;if(first==90u)first=i;
    }
    ESP_LOGI("c3_rx_params","spare record%u changed_bytes=%u first_offset=%u record8_payloads=%" PRIu32,
        C3_CIS_RE_DUAL_RECORD_BASE==3?2u:1u,changed,first,c3_dtm_probe_record8_payloads()-s_record8_before);
    if(changed)return false;
    s_spare_held=false;return true;
}
#endif

#if C3_CIS_RE_RX_GROUP_PAIR
static DRAM_ATTR bool s_pair_backing_ready;
static DRAM_ATTR uint32_t s_pair_forced_misses;
#if C3_CIS_RE_DUAL_BIS_RECOVERY
bool IRAM_ATTR c3_rx_param_probe_dual_specs(c3_radio_job_spec_t specs[7])
{
    if(!specs || s_bis_active_sub || s_bis_info.num_bis!=2u || s_bis_info.nse!=3u)return false;
    for(unsigned i=0;i<7u;i++) {
        const bis_opportunity_t *op=&s_bis_opportunities[i];
        specs[i]=(c3_radio_job_spec_t){.coarse=op->coarse,.fine=op->fine,.channel=op->channel,
            .bis_counter=s_bis_active_counter,.payload_count=s_bis_active_payload_count,.payload_count_valid=true,
            .activity=c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,i),.subevent=(uint8_t)i,.bis_index=i<6u?(uint8_t)(i/3u+1u):0u,
            .copy_index=i<6u?(uint8_t)(i%3u):0u};
    }
    return true;
}
#if C3_CIS_RE_SPLIT_RESERVATIONS
bool IRAM_ATTR c3_rx_param_probe_planned_specs(c3_radio_job_spec_t specs[7])
{
    if(!specs || s_bis_info.num_bis!=2u || s_bis_info.nse!=3u)return false;
    for(unsigned i=0;i<7u;i++) {
        const bis_opportunity_t *op=&s_bis_opportunities[i];
        specs[i]=(c3_radio_job_spec_t){.coarse=op->coarse,.fine=op->fine,.channel=op->channel,
            .bis_counter=s_bis_counter,.payload_count=s_bis_payload_count,.payload_count_valid=true,
            .activity=c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,i),.subevent=(uint8_t)i,
            .bis_index=i<6u?(uint8_t)(i/3u+1u):0u,.copy_index=i<6u?(uint8_t)(i%3u):0u};
    }
    return true;
}
#endif
#if C3_CIS_RE_RX_SPARSE_BACKING_PLAN
/* Existing controller-serialized preparation path; fixed storage, no heap.
 * No publication occurs until the full backing group has been prepared. */
static DRAM_ATTR c3_rx_backing_patch_t s_sparse_backing[7];
#endif
bool IRAM_ATTR c3_rx_param_probe_dual_backing(const c3_radio_job_spec_t specs[7])
{
    if(!specs || CONFIG_BT_CTRL_BLE_MAX_ACT_EFF<8u || CONFIG_BT_CTRL_BLE_MAX_ACT_EFF>10u ||
       !c3_sync_probe_activity_released())return false;
    for(unsigned i=0;i<10u;i++)if(lld_con_env[i])return false;
    uintptr_t llm=(uintptr_t)p_llm_env;
    if(llm<0x3fc80000u || llm>0x3fce0000u-12u)return false;
    uintptr_t slots=*(volatile uintptr_t *)(llm+8u);
    if(slots<0x3fc80000u || slots>0x3fce0000u-CONFIG_BT_CTRL_BLE_MAX_ACT_EFF*68u ||
       s_address<0x3fc80000u || s_address>0x3fce0000u-90u || (s_address&1u))return false;
    volatile uint16_t *source=(volatile uint16_t *)s_address;
    if(source[2]!=0x1004u || source[14])return false;
    uintptr_t address[7];
    c3_rx_record_target_t targets[7];
    for(unsigned i=0;i<7u;i++) {
        unsigned id=specs[i].activity;
        if(!id || id>=CONFIG_BT_CTRL_BLE_MAX_ACT_EFF || specs[i].channel>36u)return false;
        address[i]=map_offset(r_plf_funcs_p[47],0x400u+id*90u);
        if(address[i]<0x3fc80000u || address[i]>0x3fce0000u-90u || (address[i]&1u))return false;
        targets[i]=(c3_rx_record_target_t){.address=address[i],.activity=(uint8_t)id,
            .native_identity=*(volatile uint16_t *)(address[i]+2u),
            .state=*(volatile uint8_t *)(slots+id*68u+64u)};
    }
    uint16_t selected;
    if(!c3_rx_record_targets_validate(s_address,CONFIG_BT_CTRL_BLE_MAX_ACT_EFF,targets,7u,&selected))return false;
#if C3_CIS_RE_RX_SPARSE_BACKING_PLAN
    c3_rx_backing_source_t copied={.raw28=source[14]};
    for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k)
        copied.words[k]=source[c3_rx_backing_offsets[k]/2u];
    c3_rx_backing_request_t requests[7];
    for(unsigned i=0;i<7u;++i)requests[i]=(c3_rx_backing_request_t){
        .access_address=i<3u?s_bis_aa:i<6u?s_bis2_aa:s_control_aa,
        .crc_init=i<3u?s_bis_crc:i<6u?s_bis2_crc:s_control_crc,
        .channel=specs[i].channel};
    /* Validate/compute ALL requests before the first native store. No new
     * store offsets, identity changes, logical allocation or RF submission. */
    if(!c3_rx_backing_group_plan(&copied,requests,7u,s_sparse_backing))return false;
    for(unsigned i=0;i<7u;++i) {
        volatile uint16_t *target=(volatile uint16_t *)address[i];
        for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k)
            target[c3_rx_backing_offsets[k]/2u]=s_sparse_backing[i].words[k];
    }
#else
    /* Same fourteen offsets already qualified on records2/3/4; preserve IDs
     * and opaque words. Eight-activity native init supplied records5..7. */
    const unsigned offset[14]={0,4,12,14,16,18,22,24,26,40,42,74,76,78};
    for(unsigned i=0;i<7u;i++) {
        volatile uint16_t *target=(volatile uint16_t *)address[i];
        for(unsigned k=0;k<14u;k++)target[offset[k]/2u]=source[offset[k]/2u];
        uint32_t aa=i<3u?s_bis_aa:i<6u?s_bis2_aa:s_control_aa;
        uint32_t crc=i<6u?s_bis_crc:s_control_crc;
        /* BIS2 CRC differs from BIS1: derive once during configuration. */
        if(i>=3u && i<6u)crc=s_bis2_crc;
        target[6]=(uint16_t)aa;target[7]=(uint16_t)(aa>>16);
        target[8]=(uint16_t)crc;target[9]=(target[9]&0xff00u)|((crc>>16)&0xffu);
        target[11]=(target[11]&~63u)|specs[i].channel;
    }
#endif
    return true;
}
#endif
bool IRAM_ATTR c3_rx_param_probe_pair_specs(c3_radio_job_spec_t specs[2])
{
    if (!specs || s_bis_active_sub != 0u || s_bis_info.nse < 3u ||
        !s_bis_info.sub_interval_us) return false;
    const unsigned stride = C3_CIS_RE_RX_ADJACENT_PAIR ? 1u : 2u;
    uint32_t spacing = 2u * stride * s_bis_info.sub_interval_us;
    if (spacing < 2u * c3_rx_param_probe_window_us() || spacing > RX_PROGRAM_DURATION_HUS ||
        2u * c3_rx_param_probe_window_us() > RX_PROGRAM_DURATION_HUS - spacing) return false;
    for (unsigned i = 0; i < 2u; ++i) {
        const bis_opportunity_t *op = &s_bis_opportunities[i * stride];
        specs[i].coarse = op->coarse;
        specs[i].fine = op->fine;
        specs[i].channel = op->channel;
        specs[i].activity = (uint8_t)(i + 1u);
        specs[i].subevent = (uint8_t)(i * stride);
        specs[i].bis_index=s_bis_index;specs[i].copy_index=(uint8_t)(i*stride);
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY
        if(i==1u){specs[i].bis_index=2u;specs[i].copy_index=0u;}
#endif
        specs[i].bis_counter = s_bis_active_counter;
        specs[i].payload_count=s_bis_active_payload_count;specs[i].payload_count_valid=true;
    }
#if C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY
    if (s_bis_active_counter % C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY == 0u) {
        specs[0].channel = (uint8_t)((specs[0].channel + 1u) % 37u);
        ++s_pair_forced_misses;
    }
#endif
    return true;
}

#if C3_CIS_RE_RX_GROUP_TRIPLE
bool IRAM_ATTR c3_rx_param_probe_triple_specs(c3_radio_job_spec_t specs[3])
{
    if (!specs || !c3_rx_param_probe_pair_specs(specs) ||
        s_bis_info.nse!=3u || s_bis_info.sub_interval_us<994u) return false;
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE && !C3_CIS_RE_BIG_CONTROL_FOUR_JOBS
    uint32_t final_offset=2u*s_control_offset_us;
#else
    uint32_t final_offset=4u*s_bis_info.sub_interval_us;
#endif
    if (final_offset>RX_PROGRAM_DURATION_HUS ||
        2u*c3_rx_param_probe_window_us()>RX_PROGRAM_DURATION_HUS-final_offset) return false;
    const bis_opportunity_t *op=&s_bis_opportunities[2];
    specs[2]=(c3_radio_job_spec_t){.coarse=op->coarse,.fine=op->fine,
        .bis_counter=s_bis_active_counter,.payload_count=s_bis_active_payload_count,
        .payload_count_valid=true,.activity=3u,.subevent=2u,.channel=op->channel};
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE && !C3_CIS_RE_BIG_CONTROL_FOUR_JOBS
    specs[2].bis_index=0u;
#else
    specs[2].bis_index=s_bis_index;specs[2].copy_index=2u;
#endif
    return true;
}
/* Record stride90 and identity initialization are recovered from native init;
 * logical stride68/state+64 from allocator and inventory. Preserve identity
 * and opaque fields. Copy only the fourteen halfwords qualified on backing2. */
bool IRAM_ATTR c3_rx_param_probe_third_backing(uint8_t channel)
{
    if (channel>36u || !c3_sync_probe_activity_released() ||
        CONFIG_BT_CTRL_BLE_MAX_ACT_EFF<4u) return false;
    for(unsigned i=0;i<10u;++i) if(lld_con_env[i]) return false;
    uintptr_t llm=(uintptr_t)p_llm_env;
    if(llm<0x3fc80000u || llm>0x3fce0000u-12u) return false;
    uintptr_t slots=*(volatile uintptr_t *)(llm+8u);
    if(slots<0x3fc80000u || slots>0x3fce0000u-272u ||
       *(volatile uint8_t *)(slots+268u)!=0u) return false;
    uintptr_t dest=map_offset(r_plf_funcs_p[47],0x400u+270u);
    if(dest<0x3fc80000u || dest>0x3fce0000u-90u || (dest&1u) ||
       s_address<0x3fc80000u || s_address>0x3fce0000u-90u) return false;
    volatile uint16_t *source=(volatile uint16_t *)s_address;
    volatile uint16_t *target=(volatile uint16_t *)dest;
    if((target[1]&31u)!=3u || source[2]!=0x1004u || source[14]) return false;

#define COPY_THIRD_HALFWORD(offset) target[(offset)/2u]=source[(offset)/2u]
    COPY_THIRD_HALFWORD(0);
    COPY_THIRD_HALFWORD(4);
    COPY_THIRD_HALFWORD(12);
    COPY_THIRD_HALFWORD(14);
    COPY_THIRD_HALFWORD(16);
    COPY_THIRD_HALFWORD(18);
    COPY_THIRD_HALFWORD(22);
    COPY_THIRD_HALFWORD(24);
    COPY_THIRD_HALFWORD(26);
    COPY_THIRD_HALFWORD(40);
    COPY_THIRD_HALFWORD(42);
    COPY_THIRD_HALFWORD(74);
    COPY_THIRD_HALFWORD(76);
    COPY_THIRD_HALFWORD(78);
#undef COPY_THIRD_HALFWORD
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE && !C3_CIS_RE_BIG_CONTROL_FOUR_JOBS
    /* Same AA/CRC halfwords qualified by root RX programming. */
    target[6]=(uint16_t)s_control_aa;
    target[7]=(uint16_t)(s_control_aa>>16);
    target[8]=(uint16_t)s_control_crc;
    target[9]=(target[9]&0xff00u)|((s_control_crc>>16)&0xffu);
#endif
    target[11]=(target[11]&~63u)|channel;
    return true;
}
#if C3_CIS_RE_BIG_CONTROL_FOUR_JOBS
bool IRAM_ATTR c3_rx_param_probe_control_spec(c3_radio_job_spec_t *spec)
{
    if(!spec || s_bis_active_sub!=0u || s_bis_info.nse!=3u) return false;
    const bis_opportunity_t *op=&s_bis_opportunities[3];
    *spec=(c3_radio_job_spec_t){.coarse=op->coarse,.fine=op->fine,
        .bis_counter=s_bis_active_counter,.payload_count=s_bis_active_payload_count,
        .payload_count_valid=true,.activity=4u,.subevent=3u,.channel=op->channel};
    return true;
}
bool IRAM_ATTR c3_rx_param_probe_control_backing(uint8_t channel)
{
    if(channel>36u || CONFIG_BT_CTRL_BLE_MAX_ACT_EFF<5u || !c3_sync_probe_activity_released()) return false;
    for(unsigned i=0;i<10u;++i) if(lld_con_env[i]) return false;
    uintptr_t llm=(uintptr_t)p_llm_env;
    if(llm<0x3fc80000u || llm>0x3fce0000u-12u) return false;
    uintptr_t slots=*(volatile uintptr_t *)(llm+8u);
    if(slots<0x3fc80000u || slots>0x3fce0000u-340u || *(volatile uint8_t *)(slots+336u)!=0u) return false;
    uintptr_t dest=map_offset(r_plf_funcs_p[47],0x400u+360u);
    if(dest<0x3fc80000u || dest>0x3fce0000u-90u || (dest&1u) ||
       s_address<0x3fc80000u || s_address>0x3fce0000u-90u) return false;
    volatile uint16_t *source=(volatile uint16_t *)s_address;
    volatile uint16_t *target=(volatile uint16_t *)dest;
    if((target[1]&31u)!=4u || source[2]!=0x1004u || source[14]) return false;
#define COPY_CONTROL_HALFWORD(offset) target[(offset)/2u]=source[(offset)/2u]
    COPY_CONTROL_HALFWORD(0); COPY_CONTROL_HALFWORD(4);
    COPY_CONTROL_HALFWORD(12); COPY_CONTROL_HALFWORD(14);
    COPY_CONTROL_HALFWORD(16); COPY_CONTROL_HALFWORD(18);
    COPY_CONTROL_HALFWORD(22); COPY_CONTROL_HALFWORD(24);
    COPY_CONTROL_HALFWORD(26); COPY_CONTROL_HALFWORD(40);
    COPY_CONTROL_HALFWORD(42); COPY_CONTROL_HALFWORD(74);
    COPY_CONTROL_HALFWORD(76); COPY_CONTROL_HALFWORD(78);
#undef COPY_CONTROL_HALFWORD
    target[6]=(uint16_t)s_control_aa; target[7]=(uint16_t)(s_control_aa>>16);
    target[8]=(uint16_t)s_control_crc;
    target[9]=(target[9]&0xff00u)|((s_control_crc>>16)&0xffu);
    target[11]=(target[11]&~63u)|channel;
    return true;
}
#endif

#endif
bool IRAM_ATTR c3_rx_param_probe_pair_backing(uint8_t first_channel, uint8_t channel)
{
    if (channel > 36u || first_channel > 36u || !c3_sync_probe_activity_released()) return false;
    for (unsigned i=0; i<10u; ++i) if (lld_con_env[i]) return false;
    uintptr_t llm = (uintptr_t)p_llm_env;
    if (llm < 0x3fc80000u || llm > 0x3fce0000u - 12u) return false;
    uintptr_t slots = *(volatile uintptr_t *)(llm + 8u);
    if (slots < 0x3fc80000u || slots > 0x3fce0000u - 204u ||
        *(volatile uint8_t *)(slots + 200u) != 0u) return false;
    uintptr_t destination = map_offset(r_plf_funcs_p[188u / 4u], 0x400u + 180u);
    if (destination < 0x3fc80000u || destination > 0x3fce0000u - 90u ||
        (destination & 1u) || s_address < 0x3fc80000u ||
        s_address > 0x3fce0000u - 90u) return false;
    volatile uint16_t *source = (volatile uint16_t *)s_address;
    volatile uint16_t *target = (volatile uint16_t *)destination;
    if ((target[1] & 31u) != 2u || source[2] != 0x1004u || source[14]) return false;
    if (!s_pair_backing_ready) {
#define COPY_PAIR_HALFWORD(offset) target[(offset)/2u] = source[(offset)/2u]
        COPY_PAIR_HALFWORD(0); COPY_PAIR_HALFWORD(4);
        COPY_PAIR_HALFWORD(12); COPY_PAIR_HALFWORD(14);
        COPY_PAIR_HALFWORD(16); COPY_PAIR_HALFWORD(18);
        COPY_PAIR_HALFWORD(22); COPY_PAIR_HALFWORD(24);
        COPY_PAIR_HALFWORD(26); COPY_PAIR_HALFWORD(40);
        COPY_PAIR_HALFWORD(42); COPY_PAIR_HALFWORD(74);
        COPY_PAIR_HALFWORD(76); COPY_PAIR_HALFWORD(78);
#undef COPY_PAIR_HALFWORD
        s_pair_backing_ready = true;
    }
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY
    target[6]=(uint16_t)s_bis2_aa;target[7]=(uint16_t)(s_bis2_aa>>16);
    target[8]=(uint16_t)s_bis2_crc;target[9]=(target[9]&0xff00u)|((s_bis2_crc>>16)&0xffu);
#endif
    uintptr_t first = map_offset(r_plf_funcs_p[188u / 4u], 0x400u + 90u);
    if (first < 0x3fc80000u || first > 0x3fce0000u - 90u || (first & 1u) ||
        (*(volatile uint16_t *)(first + 2u) & 31u) != 1u) return false;
    volatile uint16_t *first_record = (volatile uint16_t *)first;
    first_record[11] = (first_record[11] & ~63u) | first_channel;
    target[11] = (target[11] & ~63u) | channel;
    return true;
}
#endif

bool c3_rx_param_probe_configure_bis(const c3_biginfo_t *info,
                                    const c3_bis_plan_t *plan)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    if (!info || !plan || plan->payload_count>=(UINT64_C(1)<<39) ||
        (uint16_t)plan->payload_count!=plan->event_counter ||
        !plan->bis_index || plan->bis_index>info->num_bis ||
        info->iso_interval != 8 || info->bn != 1 ||
        !info->num_bis || info->num_bis>2 || info->nse < 1 || info->nse > 3 ||
        info->irc != info->nse || info->pto != 0 || info->phy != 1 || (!c3_dtm_probe_prepare_payload_capacity() || info->max_pdu > c3_dtm_probe_native_payload_capacity()) ||
        plan->anchor_hus >= C3_BT_CLOCK_WRAP_HUS ||
        !c3_sync_probe_activity_released() || lld_test_env != NULL) return false;
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY
    if(info->num_bis!=2u || plan->bis_index!=1u ||
       info->bis_spacing_us<(uint64_t)info->nse*info->sub_interval_us ||
       !c3_biginfo_radio_parameters(info->seed_access_address,info->base_crc_init,2u,&s_bis2_aa,&s_bis2_crc))return false;
#endif
    /* Reserve the whole selected-audio/control group. This is component state,
     * not a baseband field. Two-BIS BIG control may follow the unselected BIS. */
#if C3_CIS_RE_RX_RESERVATION_PROBE
    uint32_t reservation_hus=info->num_bis==2u ? 2u*C3_CIS_RE_TWO_BIS_RESERVATION_US : C3_CIS_RE_RX_RESERVATION_HUS;
#define RX_CONFIG_DURATION_HUS reservation_hus
#else
#define RX_CONFIG_DURATION_HUS RX_PROGRAM_DURATION_HUS
#endif
#if C3_CIS_RE_RX_GROUP_TRIPLE
    /* Reject unsupported spacing before constructing/publishing any event. */
    uint32_t final_offset=4u*info->sub_interval_us;
    if(info->nse!=3u || info->sub_interval_us<994u ||
       final_offset>RX_CONFIG_DURATION_HUS ||
       2u*c3_rx_param_probe_window_us()>RX_CONFIG_DURATION_HUS-final_offset) return false;
#endif
#if C3_CIS_RE_BIS_FIRST_THIRD
    if (info->nse != 3 || C3_CIS_RE_BIS_SUBEVENT != 1) return false;
#endif
    for (unsigned i = 0; i < 10; ++i)
        if (lld_con_env[i] != 0) return false;
    /* Configured acquisition margin before the lower bound. This is an
     * experiment margin, not a recovered RF start-latency constant. */
    uint64_t early = (plan->anchor_hus + C3_BT_CLOCK_WRAP_HUS - RX_EARLY_HUS) % C3_BT_CLOCK_WRAP_HUS;
#if C3_CIS_RE_BIS_SUBEVENT > 0
    if (info->nse < C3_CIS_RE_BIS_SUBEVENT) return false;
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    c3_big_control_plan_t control;
    uint64_t bis_offset=2u*(uint64_t)(plan->bis_index-1u)*info->bis_spacing_us;
    uint64_t big_anchor=(plan->anchor_hus+C3_BT_CLOCK_WRAP_HUS-bis_offset)%C3_BT_CLOCK_WRAP_HUS;
    if (!c3_big_control_plan(info,big_anchor,plan->event_counter,&control) ||
        control.offset_us<bis_offset/2u) return false;
    control.offset_us-=(uint32_t)(bis_offset/2u);
    if (
        control.offset_us < (C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 2u : 1u)*info->sub_interval_us + c3_rx_param_probe_window_us() ||
        2u*control.offset_us > RX_CONFIG_DURATION_HUS ||
        2u*c3_rx_param_probe_window_us() > RX_CONFIG_DURATION_HUS-2u*control.offset_us)
        return false;
    if (!c3_big_map_init(&s_map_state,info->channel_map)) return false;
    atomic_store_explicit(&s_map_ready,false,memory_order_relaxed);
    atomic_store_explicit(&s_map_fault,false,memory_order_relaxed);
    atomic_store_explicit(&s_map_applied,0u,memory_order_relaxed);
    atomic_store_explicit(&s_map_rejected,0u,memory_order_relaxed);
    s_map_last_valid=false;
    s_control_aa=control.access_address;
    s_control_crc=control.crc_init;
    s_control_offset_us=control.offset_us;
    ESP_LOGI("c3_big_control", "probe audio_slots=%u control offset=%" PRIu32 " aa=%08" PRIx32 " crc=%06" PRIx32,
             C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 3u : 2u,s_control_offset_us,s_control_aa,s_control_crc);
#endif
    /* Native owner and PA release were checked above. Reset our session state,
     * never the native backing records or token pool. */
    s_insertions = s_starts = s_next_anchor = 0u;
    s_bis_prepared_events = 0u;
#if C3_CIS_RE_RX_GROUP_PAIR
    /* Backing2 contains this stream's AA/CRC. Reinitialize after retirement:
     * a boot-wide ready flag otherwise preserves the previous BIG identity. */
    s_pair_backing_ready = false;
#endif
    s_bis_selected_sub = s_bis_active_sub = 0u;
    atomic_store_explicit(&s_stage, 0u, memory_order_release);
#if C3_CIS_RE_RX_REQUEST_EVENT_END
    atomic_store_explicit(&s_stop_pending, false, memory_order_release);
    s_request_event = 0u;
    atomic_store_explicit(&s_end_requests, 0u, memory_order_release);
#if C3_CIS_RE_RX_OWNED_END
    s_owned_end_checks=s_owned_end_rejected=0u;
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    atomic_store_explicit(&s_received_event, 0u, memory_order_release);
#endif
#endif
    atomic_store_explicit(&s_end_calls, 0u, memory_order_release);
#if C3_CIS_RE_RX_DEADLINE_PROBE
    s_deadline_event = s_last_anchor = 0u;
#if C3_CIS_RE_RX_COMPLETION_TRACE && C3_CIS_RE_RX_JOB_CALLBACK
    atomic_store_explicit(&s_deadline_queue_count,0u,memory_order_release);
#endif
#endif
#if CONFIG_C3_CIS_RE_RX_BOUND_END_PROBE
    atomic_store_explicit(&s_program_patched, 0u, memory_order_release);
    s_last_job_published = false;
#endif
#if C3_CIS_RE_RX_BACKING_SLOT1
    s_backing_copies = s_backing_programs = s_backing_guards = 0u;
#endif
    s_clock = (c3_bis_clock_t){0};
    s_clock_applied = s_clock_active = 0;
    atomic_store_explicit(&s_clock_desired, 0, memory_order_release);
    s_bis_info = *info;
    s_bis_index=plan->bis_index;
    s_bis_aa = plan->access_address;
    s_bis_crc = plan->crc_init;
    s_bis_coarse = early / 625;
    s_bis_fine = early % 625;
    s_bis_counter = plan->event_counter;
    s_bis_payload_count = plan->payload_count;
    s_bis_uncertainty = plan->uncertainty_hus;
    #if C3_CIS_RE_RX_RESERVATION_PROBE
    s_program_duration_hus=reservation_hus;
#endif
    atomic_store_explicit(&s_bis_configured, true, memory_order_release);
#undef RX_CONFIG_DURATION_HUS
    return true;
#else
    (void)info; (void)plan; return false;
#endif
}

/* Reconstructed start sequence: ROM40029d02..40029e3e.
 * Local API only. Table calls use evidenced registers, not guessed prototypes.
 * Keeps RF/coexistence services and existing synchronous programmer wrapper. */
#if C3_CIS_RE_RX_REPLACE_START
extern uintptr_t *r_modules_funcs_p;
extern uintptr_t r_lld_test_evt_canceled_cbk(uintptr_t env);
extern const uint8_t rwip_priority[];
static DRAM_ATTR uint32_t s_cancel_calls, s_cancel_bad;
/* ROM40029e94..40029ed6: cancellation of unpublished state0 only.
 * No queue receipt/RX ownership is retired by this callback. */
static uintptr_t IRAM_ATTR replacement_cancel(uintptr_t env)
{
    if (!env || env != (uintptr_t)lld_test_env || (env & 3u) ||
        env < 0x3fc80000u || env > 0x3fce0000u - 44u ||
        *(volatile uint8_t *)(env + 42u) != 0u) {
        ++s_cancel_bad;
        return 0u;
    }
    ++s_cancel_calls;
    volatile uint8_t *priority = (volatile uint8_t *)(env + 22u);
    *priority = (uint8_t)(*priority + rwip_priority[13]);
    register uintptr_t a0v __asm__("a0") = env;
    __asm__ volatile("call __wrap_r_sch_arb_insert" : "+r"(a0v) : :
        "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    if (a0v) ++s_cancel_bad;
    return a0v;
}

static uintptr_t IRAM_ATTR replacement_start(uintptr_t env)
{
    if(!c3_rx_owner_helpers_qualified())return 0u;
    if (!env || env != (uintptr_t)lld_test_env || (env & 3u) ||
        env < 0x3fc80000u || env > 0x3fce0000u - 44u ||
        !r_ip_funcs_p || !r_modules_funcs_p || !r_plf_funcs_p ||
        *(volatile uint8_t *)(env + 42u) != 0u) return 0u;
    uintptr_t mapper = r_plf_funcs_p[188u / 4u];
    uintptr_t power = r_ip_funcs_p[532u / 4u];
    uintptr_t coex = r_modules_funcs_p[480u / 4u];
    uintptr_t push = r_ip_funcs_p[1736u / 4u];
    uintptr_t callback = r_ip_funcs_p[516u / 4u];
    if (!mapper || !power || !coex || !push || !callback) return 0u;
#if C3_CIS_RE_SCHED_PROGRAM_GUARD
    const bool guarded = c3_sched_program_guard_is_target(push);
    if (guarded) {
#if C3_CIS_RE_SPLIT_DEFERRED_PUBLISH && CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE
        if (!c3_split_radio_running(env)) return 0u;
#else
        return 0u;
#endif
    }
#endif

    uintptr_t base = map_offset(mapper, 0x400u);
    if (base < 0x3fc80000u || base > 0x3fce0000u - 90u || (base & 1u))
        return 0u;
    volatile uint16_t *control = (volatile uint16_t *)base;
    uintptr_t mode = *control & 31u;
    if (mode != 29u) return 0u;
    register uintptr_t a0v __asm__("a0") = 0u;
    register uintptr_t a1v __asm__("a1") = mode;
    __asm__ volatile("jalr ra, %2, 0" : "+r"(a0v), "+r"(a1v) : "r"(power)
        : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    uint8_t bit7 = 0xffu, bit6 = 0xffu;
    a0v = mode; a1v = 0u;
    register uintptr_t a2v __asm__("a2") = (uintptr_t)&bit7;
    register uintptr_t a3v __asm__("a3") = (uintptr_t)&bit6;
    __asm__ volatile("jalr ra, %4, 0" : "+r"(a0v), "+r"(a1v), "+r"(a2v), "+r"(a3v)
        : "r"(coex) : "ra", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    if (bit7 > 1u || bit6 > 1u) return 0u;
    *control = (uint16_t)((*control & ~0x80u) | ((uint16_t)bit7 << 7));
    *control = (uint16_t)((*control & ~0x40u) | ((uint16_t)bit6 << 6));
    /* Component-owned zeroed holes; native does not store bytes27,29..31.
     * Existing programmer ignores these holes on this qualified RX path. */
    uint32_t program[8] = {0};
    volatile uint8_t *raw = (volatile uint8_t *)program;
    program[0] = callback;
    program[1] = *(volatile uint32_t *)(env + 4u);
    program[3] = *(volatile uint32_t *)(env + 16u);
    raw[20] = *(volatile uint8_t *)(env + 22u);
    raw[23] = 0x0fu;
#if C3_CIS_RE_SCHED_PROGRAM_GUARD && C3_CIS_RE_SPLIT_DEFERRED_PUBLISH && CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE
    if (guarded) {
        a0v = c3_rx_param_program_push((uintptr_t)program);
    } else
#endif
    {
        a0v = (uintptr_t)program;
        __asm__ volatile("jalr ra, %1, 0" : "+r"(a0v) : "r"(push)
            : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
              "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    }
    /* The component backend observes producer movement; do not label an
     * unpublished event active merely because the table call returned. */
#if C3_CIS_RE_RX_JOB_CALLBACK
    if (!s_last_job_published) return 0u;
#endif
    *(volatile uint8_t *)(env + 42u) = 1u;
    return a0v;
}
#endif

IRAM_ATTR uintptr_t c3_rx_param_start(uintptr_t env)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    s_clock_active = s_clock_applied;
    s_bis_active_counter = s_bis_counter;
    s_bis_active_payload_count = s_bis_payload_count;
    s_bis_active_sub = s_bis_selected_sub;
    /* Restore exactly the configured margin with constant-folded 32-bit arithmetic. */
    s_bis_active_fine = s_bis_fine + RX_EARLY_HUS % 625u;
    s_bis_active_coarse = (s_bis_coarse + RX_EARLY_HUS / 625u) & 0x0fffffffu;
    if (s_bis_active_fine >= 625u) {
        s_bis_active_fine -= 625u;
        s_bis_active_coarse = (s_bis_active_coarse + 1u) & 0x0fffffffu;
    }
#endif
    if (atomic_load_explicit(&s_stage, memory_order_relaxed) == 0u) {
        unsigned stage = 1u;
        if (env != 0u && env == (uintptr_t)lld_test_env && r_plf_funcs_p != 0) {
            unsigned occupied = 0u;
            for (unsigned i = 0; i < 10u; ++i) occupied |= lld_con_env[i] != 0u;
            uintptr_t mapper = r_plf_funcs_p[188u / sizeof(uintptr_t)];
            if (!occupied && mapper != 0u) {
                uintptr_t base = map_offset(mapper, 0x400u);
                if (base >= 0x3fc80000u && base <= 0x3fce0000u - 90u && !(base & 1u)) {
                    volatile uint16_t *record = (volatile uint16_t *)base;
                    s_address = (uint32_t)base;
                    uintptr_t rxbase = map_offset(mapper, 0x1000u);
                    if (rxbase >= 0x3fc80000u && rxbase <= 0x3fce0000u - 200u &&
                        !(rxbase & 1u)) {
                        s_fault_rx_base = (uint32_t)rxbase;
                        for (unsigned j = 0; j < 5u; ++j) {
                            s_ring_before[j] = *(volatile uint16_t *)(rxbase + j*40u) |
                                ((uint32_t)*(volatile uint16_t *)(rxbase + j*40u + 20u) << 16);
                            s_ring_before_status[j] = *(volatile uint16_t *)(rxbase + j*40u + 2u) |
                                ((uint32_t)*(volatile uint16_t *)(rxbase + j*40u + 22u) << 16);
                        }
                        uintptr_t lld = (uintptr_t)p_lld_env;
                        s_ring_before[5] = UINT32_MAX;
                        if (lld >= 0x3fc80000u && lld <= 0x3fce0000u - 258u)
                            s_ring_before[5] = *(volatile uint8_t *)(lld + 216u) |
                                ((uint32_t)*(volatile uint8_t *)(lld + 217u) << 8) |
                                ((uint32_t)*(volatile uint8_t *)(lld + 257u) << 16);
                    }
                    for (unsigned i = 0; i < 45u; ++i)
                        s_activity_before[i] = record[i];
                    for (unsigned i = 0; i < 4u; ++i) s_before[i] = record[6u + i];
                    stage = 2u;
                    if (s_before[0] == 0x4129u && s_before[1] == 0x7176u &&
                        s_before[2] == 0x5555u && (s_before[3] & 0xffu) == 0x55u
#if C3_CIS_RE_RX_ACTIVITY_ID_ONLY
                        && (record[1] == 0x0800u
#if C3_CIS_RE_NRF_NATIVE_SOURCE
                            /* Source-off capture proves fresh exclusive record ID0;
                             * synthetic path never constructs a periodic sync. */
                            || record[1] == 0u
#endif
                            )
#endif
                        ) {
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
                        if (!atomic_load_explicit(&s_bis_configured, memory_order_acquire))
                            return r_lld_test_evt_start_cbk(env);
                        record[6] = (uint16_t)s_bis_aa;
                        record[7] = (uint16_t)(s_bis_aa >> 16);
                        record[8] = (uint16_t)s_bis_crc;
                        record[9] = (s_before[3] & 0xff00u) | (uint8_t)(s_bis_crc >> 16);
#else
                        record[6] = 0x3e36u;
                        record[7] = 0x57dau;
                        record[8] = 0x64c0u;
                        record[9] = (uint16_t)((s_before[3] & 0xff00u) | 0x009cu);
#endif
                        for (unsigned i = 0; i < 4u; ++i) s_after[i] = record[6u + i];
                        stage = 3u;
#if C3_CIS_RE_RX_ACTIVITY_ID_ONLY
                        /* Sync constructor40029a70..78 writes whole ID. Test
                         * only the observed inherited0800 case in idle slot0;
                         * do not infer meanings for other upper bits. */
                        record[1] = C3_CIS_RE_RX_ACTIVITY_ID_VALUE;
#endif
#if CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE
                        s_control_before = record[0];
                        volatile uint32_t *mode = (volatile uint32_t *)0x60031000u;
                        s_mmio_before = *mode;
                        if ((s_control_before & 0x3fu) == 0x1du &&
#if C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE
#if C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL
                            !(*(volatile uint32_t *)0x600310d0u & 0x08000000u) &&
#endif
                            !(s_mmio_before & 0x4000u)) {
#else
                            (s_mmio_before & 0x4000u)) {
#endif
                            /* Raw values from stock constructors, not names
                             * assigned to undocumented format/test bits. */
                            record[0] = (uint16_t)((s_control_before & ~0x3fu) |
                                                  C3_CIS_RE_RX_FORMAT_CONTROL);
#if !C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE
                            *mode = s_mmio_before & ~0x4000u;
#endif
                            s_control_after = record[0];
                            s_mmio_after = *mode;
#if C3_CIS_RE_RX_CLEAR_DTM_CONTROL
                            /* Archive test constructor sets bit27 here;
                             * stock frame-end clears this register. Its
                             * hardware meaning is UNKNOWN. Idle-only guard
                             * above requires no occupied ACL activity. */
                            volatile uint32_t *dtm_control =
                                (volatile uint32_t *)0x600310d0u;
                            s_dtm_control_before = *dtm_control;
#if !C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL
                            if (s_dtm_control_before & 0x08000000u)
                                *dtm_control = s_dtm_control_before & ~0x08000000u;
#endif
                            s_dtm_control_after = *dtm_control;
#endif
                            stage = 4u;
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
                            s_window_before = record[13];
                            if (s_window_before == 0x8026u)
                                record[13] = (C3_CIS_RE_RX_WINDOW_INPUT + 37u) / 2u;
                            s_window_after = record[13];
#endif
                        }
#endif
                    }
                    for (unsigned i = 0; i < 45u; ++i)
                        s_activity_after[i] = record[i];
                }
            }
        }
        atomic_store_explicit(&s_stage, stage, memory_order_release);
    }
#if CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    /* Recovered activity+22 channel field, before stock test programming. */
    if (atomic_load_explicit(&s_stage, memory_order_acquire) == 4u &&
        atomic_load_explicit(&s_bis_configured, memory_order_acquire) &&
        c3_sync_probe_activity_released()) {
        bool idle = true;
        for (unsigned i = 0; i < 10; ++i) if (lld_con_env[i] != 0) idle = false;
        if (idle && s_bis_channel < 37) {
            volatile uint16_t *raw = (volatile uint16_t *)(s_address + 22u);
            *raw = (*raw & 0xffc0u) | s_bis_channel;
            ++s_bis_channel_updates;
        } else ++s_bis_guard_failures;
    }
#endif
#if C3_CIS_RE_RX_FIXED_CHANNEL >= 0
    /* Recovered low-six-bit channel field; exclusive synthetic fixture only. */
    if(atomic_load_explicit(&s_stage,memory_order_acquire)==4u &&
       c3_sync_probe_activity_released()) {
        bool idle=true;
        for(unsigned i=0;i<10u;++i) if(lld_con_env[i]) idle=false;
        if(idle) {
            volatile uint16_t *channel=(volatile uint16_t *)(s_address+22u);
            *channel=(*channel&0xffc0u)|C3_CIS_RE_RX_FIXED_CHANNEL;
        }
    }
#endif
#if C3_CIS_RE_RX_CHANNEL_PROBE
    /* ROM constructor4002a3bc..422: mapped channel stored in low6 of activity+22.
     * Change only at owned test start, before stock descriptor programming. */
    if (atomic_load_explicit(&s_stage, memory_order_acquire) == 4u) {
        volatile uint16_t *channel = (volatile uint16_t *)(s_address + 22u);
        uint16_t raw_channel = *channel;
        uint32_t event = s_starts + 1u;
        bool idle = true;
        for (unsigned i = 0; i < 10u; ++i)
            if (lld_con_env[i] != 0u) idle = false;
        if (idle && ((raw_channel & 0x3fu) == 17u || (raw_channel & 0x3fu) == 18u)) {
            unsigned selected = event <= C3_CIS_RE_RX_END_QUOTA && event % 8u == 0u ? 18u : 17u;
            *channel = (raw_channel & 0xffc0u) | selected;
            if (selected == 18u) ++s_channel_off;
            else ++s_channel_on;
        } else ++s_channel_guard;
    }
#endif
#if C3_CIS_RE_RX_DEADLINE_PROBE
    /* Keep the latest callback timestamp after the first8 log slots fill.
     * This read-only observation also keeps sampling overhead consistent. */
    controller_time(&s_callback_coarse, &s_callback_fine);
    if (s_starts < 8u) {
        s_observed[s_starts] = s_callback_coarse;
        s_observed_fine[s_starts] = s_callback_fine;
        s_requested[s_starts] = *(volatile uint32_t *)(env + 4u);
    }
#else
    if (s_starts < 8u) {
        uint32_t fine;
        controller_time(&s_observed[s_starts], &fine);
        s_observed_fine[s_starts] = fine;
        s_requested[s_starts] = *(volatile uint32_t *)(env + 4u);
    }
#endif
#if C3_CIS_RE_RX_DEADLINE_PROBE
    uint32_t anchor = *(volatile uint32_t *)(env + 4u);
    if (s_starts != 0u) {
        uint32_t delta = (anchor - s_last_anchor) & 0x0fffffffu;
        if (delta == 32u) ++s_cadence_32;
        else if (delta == 44u) ++s_cadence_44;
        else if (delta == 64u) ++s_cadence_64;
        else ++s_cadence_other;
        if (delta > s_cadence_max) s_cadence_max = delta;
    }
    s_last_anchor = anchor;
#endif
#if C3_CIS_RE_RX_REPLACE_START && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    if (atomic_load_explicit(&s_stage, memory_order_acquire) != 4u ||
        !atomic_load_explicit(&s_bis_configured, memory_order_acquire)) {
        ++s_unqualified_start_blocked;
        return 0u;
    }
#endif
    ++s_starts;
#if C3_CIS_RE_RX_DEADLINE_PROBE
#if C3_CIS_RE_RX_GROUP_PAIR
    s_pair_deadline = false;
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    if(c3_split_radio_running(env)) {
        unsigned first=c3_split_radio_first(env);
        if(first) {
            s_pair_deadline=true;
            s_pair_deadline_coarse=s_bis_opportunities[first].coarse;
            s_pair_deadline_fine=s_bis_opportunities[first].fine;
        }
    }
#endif
#endif
    if (atomic_load_explicit(&s_stage, memory_order_acquire) == 4u)
        deadline_arm();
#endif
#endif
#if C3_CIS_RE_RX_REPLACE_START
    return replacement_start(env);
#else
    return r_lld_test_evt_start_cbk(env);
#endif
}

extern uint8_t *p_lld_env;
/* Raw ring evidence only: no mapper/helper call from error IRQ. */
void IRAM_ATTR c3_rx_param_probe_ring_observation(uint32_t out[37])
{
    if (!out) return;
    for (unsigned i = 0; i < 37u; ++i) out[i] = UINT32_MAX;
    uintptr_t env = (uintptr_t)p_lld_env;
    uintptr_t base = s_fault_rx_base;
    if (env < 0x3fc80000u || env > 0x3fce0000u - 258u ||
        base < 0x3fc80000u || base > 0x3fce0000u - 200u) return;
    out[0] = *(volatile uint8_t *)(env + 216u) |
        ((uint32_t)*(volatile uint8_t *)(env + 217u) << 8) |
        ((uint32_t)*(volatile uint8_t *)(env + 257u) << 16);
    for (unsigned i = 0; i < 10u; ++i) {
        volatile uint16_t *raw = (volatile uint16_t *)(base + i * 20u);
        out[1u + i] = raw[1] | ((uint32_t)raw[2] << 16);
        out[11u + i] = raw[6] | ((uint32_t)raw[9] << 16);
    }
    for (unsigned i = 0; i < 5u; ++i) {
        out[21u+i] = *(volatile uint16_t *)(base + i*40u) |
            ((uint32_t)*(volatile uint16_t *)(base + i*40u + 20u) << 16);
        out[26u+i] = s_ring_before[i];
    }
    out[31] = s_ring_before[5];
    for (unsigned i = 0; i < 5u; ++i) out[32u+i] = s_ring_before_status[i];
}

/* Single-core error-IRQ snapshot of component counters; no controller calls. */
void IRAM_ATTR c3_rx_param_probe_owner_observation(uint32_t out[5])
{
    if (!out) return;
#if C3_CIS_RE_RX_REPLACE_START
    out[0] = s_cancel_calls; out[1] = s_cancel_bad;
#else
    out[0] = 0; out[1] = 0;
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    out[2] = s_queue_job_receipts; out[3] = s_queue_other_receipts;
    out[4] = s_queue_other_callback;
#else
    out[2] = 0; out[3] = 0; out[4] = 0;
#endif
}

/* ROM constructor 4002a172/17e installs IP+508 at object+24 before
 * arbiter submission. Hook only that live test object and expected callback. */
#if C3_CIS_RE_RX_INSERT_PROBE
/* Native insert returns a raw status; no success is inferred without the
 * existing ownership/queue receipts. Task-only logging after stop/refusal. */
extern const uint8_t rwip_prog_delay;
typedef struct {
    uint32_t planned[2],before[2],after[2],result,duration,flags;
    uint32_t pending,active,secondary,delay;
} insert_trace_t;
static DRAM_ATTR insert_trace_t s_insert_trace[8];
static DRAM_ATTR atomic_uint s_insert_trace_count,s_insert_trace_ready;
void c3_rx_param_probe_insert_log(void)
{
    unsigned ready=atomic_load_explicit(&s_insert_trace_ready,memory_order_acquire);
    for(unsigned i=0;i<8u;i++)if(ready&(1u<<i)) {
        const insert_trace_t *r=&s_insert_trace[i];
        uint32_t delta=(r->planned[0]-r->before[0])&0x0fffffffu;
        int64_t slots=delta<0x08000000u?delta:(int64_t)delta-INT64_C(0x10000000);
        int64_t margin=slots*625+(int64_t)r->planned[1]-r->before[1];
        ESP_LOGI("c3_insert","sample=%u result=%" PRIu32 " margin_hus=%" PRId64
            " planned=%" PRIu32 ",%" PRIu32 " before=%" PRIu32 ",%" PRIu32
            " after=%" PRIu32 ",%" PRIu32 " delay=%" PRIu32 " duration=%" PRIu32 " flags=%04" PRIx32,
            i,r->result,margin,r->planned[0],r->planned[1],r->before[0],r->before[1],
            r->after[0],r->after[1],r->delay,r->duration,r->flags);
        ESP_LOGI("c3_insert","scheduler pending/active/secondary=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32,
            r->pending,r->active,r->secondary);
    }
}
#endif
#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "c3_sched_insert_native.h"
#endif
static uintptr_t IRAM_ATTR dispatch_observed_insert(uintptr_t candidate)
{
#if C3_CIS_RE_RT_SCHED
    return c3_rt_sched_insert(candidate);
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    return c3_sched_insert_native_dispatch((uint32_t)candidate);
#else
    return __real_r_sch_arb_insert(candidate);
#endif
}

static uintptr_t IRAM_ATTR observed_insert(uintptr_t candidate)
{
#if C3_CIS_RE_RX_INSERT_PROBE
    unsigned index=8u;
    if(candidate && candidate==(uintptr_t)lld_test_env && !(candidate&3u) &&
       candidate>=0x3fc80000u && candidate<=0x3fce0000u-44u)
        index=atomic_fetch_add_explicit(&s_insert_trace_count,1u,memory_order_relaxed);
    if(index<8u) {
        insert_trace_t *r=&s_insert_trace[index];
        r->planned[0]=*(volatile uint32_t *)(candidate+4u);
        r->planned[1]=*(volatile uint32_t *)(candidate+8u);
        r->duration=*(volatile uint32_t *)(candidate+16u);
        r->flags=*(volatile uint16_t *)(candidate+20u);
        r->pending=*(volatile uint32_t *)(sch_arb_env+0u);
        r->active=*(volatile uint32_t *)(sch_arb_env+8u);
        r->secondary=*(volatile uint32_t *)(sch_arb_env+16u);
        r->delay=rwip_prog_delay;
        controller_time(&r->before[0],&r->before[1]);
        uintptr_t result=dispatch_observed_insert(candidate);
        controller_time(&r->after[0],&r->after[1]);
        r->result=(uint32_t)result;
        atomic_fetch_or_explicit(&s_insert_trace_ready,1u<<index,memory_order_release);
        return result;
    }
#endif
    return dispatch_observed_insert(candidate);
}

static IRAM_ATTR uintptr_t c3_epoch_r_sch_arb_insert_body(uintptr_t candidate)
{
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    unsigned local_retries=0u;
#endif
#if C3_CIS_RE_PERIODIC_CHAIN_RESERVE
    c3_sync_probe_reserve_chain(candidate);
#endif
#if C3_CIS_RE_ISO_SCHED_DISPATCH
replan_local_empty:
#endif
    if (candidate != 0u && candidate == (uintptr_t)lld_test_env &&
        candidate >= 0x3fc80000u && candidate <= 0x3fce0000u - 44u &&
        !(candidate & 3u)) {
#if C3_CIS_RE_RX_REPLACE_START
        volatile uintptr_t *cancel = (volatile uintptr_t *)(candidate + 32u);
        if (*cancel == (uintptr_t)r_lld_test_evt_canceled_cbk)
            *cancel = (uintptr_t)replacement_cancel;
#endif
        volatile uintptr_t *callback = (volatile uintptr_t *)(candidate + 24u);
        if (*callback == (uintptr_t)r_lld_test_evt_start_cbk) {
            *callback = (uintptr_t)c3_rx_param_start;
            atomic_store_explicit(&s_installed, 1u, memory_order_release);
        }
#if CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE
        if (atomic_load_explicit(&s_installed, memory_order_acquire)) {
#if C3_CIS_RE_RX_RESERVATION_PROBE
            /* Object+16 is confirmed arbiter occupancy; stock start copies it
             * to program descriptor+12. Idle test object only, not ACL state. */
            volatile uint32_t *duration = (volatile uint32_t *)(candidate + 16u);
            bool idle = true;
            for (unsigned i = 0; i < 10u; ++i)
                if (lld_con_env[i] != 0u) idle = false;
            if (idle && (*duration == 2500u || *duration == RX_PROGRAM_DURATION_HUS)) {
                *duration = RX_PROGRAM_DURATION_HUS;
                ++s_reservation_changes;
            } else {
                ++s_reservation_bad;
                return observed_insert(candidate);
            }
#endif
            uint32_t now, fine;
            controller_time(&now, &fine);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
            if (!atomic_load_explicit(&s_bis_configured, memory_order_acquire) ||
                !c3_sync_probe_activity_released()) {
                ++s_bis_guard_failures;
                return observed_insert(candidate);
            }
            bool retry_third = false;
#if C3_CIS_RE_BIS_FIRST_THIRD
            if (s_retry_requested) {
                s_retry_requested = false;
                const bis_opportunity_t *third = &s_bis_opportunities[2];
                uint32_t delta = (third->coarse - now) & 0x0fffffffu;
                if (delta < 320u &&
                    (int32_t)(delta * 625u) + (int32_t)third->fine - (int32_t)fine >= 2000) {
                    retry_third = true;
                    ++s_retry_submitted;
                } else ++s_retry_too_late;
            }
#endif
            if (s_insertions != 0 && !retry_third) {
                s_bis_coarse = (s_bis_coarse + 32u) & 0x0fffffffu;
                ++s_bis_counter;
                s_bis_payload_count=(s_bis_payload_count+1u)&((UINT64_C(1)<<39)-1u);
#if C3_CIS_RE_NRF_NATIVE_SOURCE
                /* Unsynchronized fixture only: sweep 10ms phase in 200 events.
                 * Every slot uses one channel, changed every 200 events. */
                s_bis_fine+=100u;
                if(s_bis_fine>=625u) { s_bis_fine-=625u; s_bis_coarse=(s_bis_coarse+1u)&0x0fffffffu; }
#endif
#if C3_CIS_RE_BIS_CLOCK_TRACK
                uint32_t desired = atomic_load_explicit(&s_clock_desired, memory_order_acquire);
                uint32_t difference = desired - s_clock_applied;
                int32_t step = difference < 0x80000000u
                    ? (int32_t)(difference > 2u ? 2u : difference)
                    : -(int32_t)((0u - difference) > 2u ? 2u : (0u - difference));
                /* Bound the controller-side consumption too: several task
                 * records may have arrived since the previous insertion. */
                if (step > 2) step = 2;
                if (step < -2) step = -2;
                int32_t adjusted = (int32_t)s_bis_fine + step;
                if (adjusted < 0) {
                    adjusted += 625;
                    s_bis_coarse = (s_bis_coarse - 1u) & 0x0fffffffu;
                } else if (adjusted >= 625) {
                    adjusted -= 625;
                    s_bis_coarse = (s_bis_coarse + 1u) & 0x0fffffffu;
                }
                s_bis_fine = (uint32_t)adjusted;
                s_clock_applied += (uint32_t)step;
#endif
            }
            /* Late control in a two-BIS BIG leaves less than2.5ms until the
             * next anchor. Keep1.25ms lead, above reconstructed start advance. */
            uint32_t lead = (now + (s_bis_info.num_bis==2u ? 4u : 8u)) & 0x0fffffffu;
            uint32_t elapsed = (lead - s_bis_coarse) & 0x0fffffffu;
            bool too_late=elapsed<0x08000000u;
            uint32_t skip=elapsed/32u+1u;
            if(s_bis_info.num_bis==2u) {
                /* Coarse equality alone discarded up to312.5us of usable
                 * lead. Retain the same1250us requirement using both fields.
                 * Signed64 arithmetic also covers28-bit coarse wrap. */
                /* Startup must not use the recurring1250us floor: native
                 * delay3*625+1000HUS already requires1437.5us. Initial
                 * bootstrap can safely skip an extra10ms anchor. Recurring
                 * control-to-anchor timing remains separately qualified. */
                uint32_t minimum=s_insertions==0u?5000u:2500u;
                if(!c3_bis_anchor_skip(s_bis_coarse,s_bis_fine,now,fine,minimum,&skip)) {
                    ++s_bis_guard_failures;return 1u;
                }
                too_late=skip!=0u;
            }
            if (!retry_third && too_late) {
                s_bis_coarse = (s_bis_coarse + skip * 32u) & 0x0fffffffu;
                s_bis_counter = (uint16_t)(s_bis_counter + skip);
                s_bis_payload_count=(s_bis_payload_count+skip)&((UINT64_C(1)<<39)-1u);
                atomic_fetch_add_explicit(&s_bis_skips,skip,memory_order_relaxed);
                atomic_fetch_add_explicit(&s_bis_skip_batches,1u,memory_order_relaxed);
                /* Single controller writer; task only observes these counters. */
                if(skip>atomic_load_explicit(&s_bis_skip_max,memory_order_relaxed))
                    atomic_store_explicit(&s_bis_skip_max,skip,memory_order_relaxed);
            }
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
            /* Consume only at the event boundary, before either audio/control
             * channel is computed. A skipped instant stops this experiment. */
            if(!consume_map(s_bis_counter)) return observed_insert(candidate);
#endif
            if (!c3_bis_channel_event(&s_bis_channels, s_bis_info.channel_map,
                                      s_bis_aa, s_bis_counter, &s_bis_channel)) {
                ++s_bis_guard_failures;
                return observed_insert(candidate);
            }
            /* BN1/IRC=NSE/PTO0: later subevents repeat the same payload.
             * Keep BIG anchor/counter unchanged, advance only channel/time. */
#if C3_CIS_RE_BIS_SUBEVENT == 0
            unsigned sub = s_bis_counter % s_bis_info.nse;
#else
            unsigned sub = C3_CIS_RE_BIS_SUBEVENT - 1u;
#endif
#if C3_CIS_RE_BIS_FIRST_THIRD
            sub = retry_third ? 2u : 0u;
#endif
            for (unsigned i = 0; i < s_bis_info.nse; ++i) {
                if (i && !c3_bis_channel_next(&s_bis_channels, &s_bis_channel)) {
                    ++s_bis_guard_failures;
                    return observed_insert(candidate);
                }
                uint32_t offset_hus = 2u * i * s_bis_info.sub_interval_us;
                bis_opportunity_t *op = &s_bis_opportunities[i];
                op->coarse = (s_bis_coarse + offset_hus / 625u) & 0x0fffffffu;
                op->fine = s_bis_fine + offset_hus % 625u;
                if (op->fine >= 625u) {
                    op->fine -= 625u;
                    op->coarse = (op->coarse + 1u) & 0x0fffffffu;
                }
#if C3_CIS_RE_NRF_NATIVE_SOURCE
                static DRAM_ATTR const uint8_t channels[4]={17,31,32,33};
                op->channel=channels[(s_bis_counter/200u)%4u];
#else
                op->channel = s_bis_channel;
#endif
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY
                if(i==1u && !C3_CIS_RE_DUAL_BIS_RECOVERY) {
                    uint32_t offset=2u*s_bis_info.bis_spacing_us;
                    op->coarse=(s_bis_coarse+offset/625u)&0x0fffffffu;
                    op->fine=s_bis_fine+offset%625u;
                    if(op->fine>=625u){op->fine-=625u;op->coarse=(op->coarse+1u)&0x0fffffffu;}
                    c3_bis_channel_t right;
                    if(!c3_bis_channel_event(&right,s_bis_info.channel_map,s_bis2_aa,s_bis_counter,&op->channel)){
                        ++s_bis_guard_failures;return observed_insert(candidate);
                    }
                }
#endif
                if (!s_bis_prepared_events) s_bis_first_opportunities[i] = *op;
            }
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
            c3_bis_channel_t control_channel;
            uint8_t channel;
            if (!c3_bis_channel_event(&control_channel, s_bis_info.channel_map,
                                     s_control_aa, s_bis_counter, &channel)) {
                ++s_bis_guard_failures;
                return observed_insert(candidate);
            }
            uint32_t offset=2u*s_control_offset_us;
            bis_opportunity_t *control=&s_bis_opportunities[CONTROL_SLOT];
            control->coarse=(s_bis_coarse+offset/625u)&0x0fffffffu;
            control->fine=s_bis_fine+offset%625u;
            if(control->fine>=625u) { control->fine-=625u; control->coarse=(control->coarse+1u)&0x0fffffffu; }
            control->channel=channel;
            if(!s_bis_prepared_events) s_bis_first_opportunities[CONTROL_SLOT]=*control;
#endif
#if C3_CIS_RE_DUAL_BIS_RECOVERY
            for(unsigned bis=0;bis<2u;bis++) {
                c3_bis_channel_t state;uint8_t ch;
                if(!c3_bis_channel_event(&state,s_bis_info.channel_map,bis?s_bis2_aa:s_bis_aa,s_bis_counter,&ch)) {
                    ++s_bis_guard_failures;return observed_insert(candidate);
                }
                for(unsigned copy=0;copy<3u;copy++) {
                    if(copy && !c3_bis_channel_next(&state,&ch)){++s_bis_guard_failures;return observed_insert(candidate);}
                    uint32_t off=2u*(bis*s_bis_info.bis_spacing_us+copy*s_bis_info.sub_interval_us);
                    bis_opportunity_t *op=&s_bis_opportunities[bis*3u+copy];
                    op->coarse=(s_bis_coarse+off/625u)&0x0fffffffu;op->fine=s_bis_fine+off%625u;
                    if(op->fine>=625u){op->fine-=625u;op->coarse=(op->coarse+1u)&0x0fffffffu;}
                    op->channel=ch;
                    if(!s_bis_prepared_events)s_bis_first_opportunities[bis*3u+copy]=*op;
                }
            }
#endif
            ++s_bis_prepared_events;
            /* Only this selected entry is submitted. Preparing three values
             * does not reserve three controller activities or arm the radio. */
            s_bis_selected_sub = (uint8_t)sub;
            s_bis_channel = s_bis_opportunities[sub].channel;
            uint32_t scheduled_coarse = s_bis_opportunities[sub].coarse;
            uint32_t scheduled_fine = s_bis_opportunities[sub].fine;
            ++s_bis_selected_subevents[sub];
            s_next_anchor = scheduled_coarse;
            *(volatile uint32_t *)(candidate + 4u) = scheduled_coarse;
            *(volatile uint32_t *)(candidate + 8u) = scheduled_fine;
#else
            if (s_insertions == 0u) s_next_anchor = (now + 64u) & 0x0fffffffu;
            else {
                uint32_t step = 32u;
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
                /* Bounded unsynchronized-source acquisition: 13.75ms steps
                 * visit eight phases modulo a nominal10ms source period.
                 * Stop sweeping on a copied payload, then keep10ms anchors. */
                if (s_insertions < 16u && !c3_dtm_probe_payload_seen()) step = 44u;
#endif
                s_next_anchor = (s_next_anchor + step) & 0x0fffffffu;
            }
            /* Skip elapsed anchors in constant time. 28bit coarse wrap. */
            uint32_t delta = (now - s_next_anchor) & 0x0fffffffu;
            if (delta < 0x08000000u)
                s_next_anchor = (s_next_anchor + ((delta / 32u) + 1u) * 32u) & 0x0fffffffu;
            *(volatile uint32_t *)(candidate + 4u) = s_next_anchor;
            *(volatile uint32_t *)(candidate + 8u) = 0u;
#endif
            /* Fixed-time insertion: recovered arbiter flags high-two bits. */
            volatile uint16_t *flags = (volatile uint16_t *)(candidate + 20u);
            *flags &= 0x3fffu;
            ++s_insertions;
        }
#endif
    }
#if C3_CIS_RE_SPLIT_RESERVATIONS
    if(candidate==(uintptr_t)lld_test_env && s_insertions>1u) {
        c3_radio_job_spec_t specs[7];
        if(!c3_rx_param_probe_planned_specs(specs))return 1u;
        if(c3_split_radio_insert(candidate,specs))return 0u;
#if C3_CIS_RE_ISO_SCHED_DISPATCH
        if(local_retries==0u && c3_split_radio_take_retry(candidate)) {
            ++local_retries;
            /* Re-enter the normal BIG planner, advancing time, payload count
             * and channel selection together. No recursion or timer stealing. */
            atomic_fetch_add_explicit(&s_bis_skips,1u,memory_order_relaxed);
            atomic_fetch_add_explicit(&s_bis_skip_batches,1u,memory_order_relaxed);
            if(!atomic_load_explicit(&s_bis_skip_max,memory_order_relaxed))
                atomic_store_explicit(&s_bis_skip_max,1u,memory_order_relaxed);
            goto replan_local_empty;
        }
#endif
        return 1u;
    }
#endif
    return observed_insert(candidate);
}
uintptr_t IRAM_ATTR __wrap_r_sch_arb_insert(uintptr_t candidate)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_begin();
#endif
    uintptr_t result=c3_epoch_r_sch_arb_insert_body(candidate);
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_end();
#endif
    return result;
}


void c3_rx_param_probe_log(void)
{
#if C3_CIS_RE_RX_SUBMIT_TRACE
    unsigned resets=atomic_load_explicit(&s_reset_count,memory_order_acquire);
    for(unsigned i=0;i<resets;++i){
        const uint32_t *r=s_reset_trace[i];
        ESP_LOGI("c3_rx_params","state reset event=%" PRIu32 " token=%" PRIu32
                 " time=%" PRIu32 ",%" PRIu32 "->%" PRIu32 ",%" PRIu32
                 " queue=%04" PRIx32 "->%04" PRIx32 " hw=%08" PRIx32 "->%08" PRIx32,
                 r[0],r[5],r[1],r[2],r[8],r[9],r[3],r[6],r[4],r[7]);
    }
    unsigned submissions=atomic_load_explicit(&s_submit_count,memory_order_acquire);
    for(unsigned i=0;i<submissions;++i){
        const uint32_t *r=s_submit_trace[i];
        ESP_LOGI("c3_rx_params","middle submit token=%" PRIu32 " scheduled=%" PRIu32 ",%" PRIu32
                 " before=%" PRIu32 ",%" PRIu32 " after=%" PRIu32 ",%" PRIu32
                 " slot=%" PRIu32 " hw=%04" PRIx32 "->%04" PRIx32,
                 r[0],r[1],r[2],r[3],r[4],r[8],r[9],r[5],r[6],r[7]);
    }
#endif
#if C3_CIS_RE_RX_SKIP_TRACE
    unsigned skips=atomic_load_explicit(&s_skip_trace_count,memory_order_acquire);
    for(unsigned i=0;i<skips;++i){
        uint32_t *r=s_skip_trace[i];
        ESP_LOGI("c3_rx_params","skip trace event=%" PRIu32 " time=%" PRIu32 ",%" PRIu32
                 " queue=%06" PRIx32 "->%06" PRIx32 " tokens=%" PRIu32 "/%" PRIu32
                 " hw=%08" PRIx32 " valid=%04" PRIx32 "->%04" PRIx32,
                 r[0],r[1],r[2],r[3],r[7],r[4],r[5],r[6],r[8],r[9]);
        ESP_LOGI("c3_rx_params","skip controls event=%" PRIu32 " mode=%08" PRIx32
                 " status=%08" PRIx32 " duration=%08" PRIx32 " field12=%08" PRIx32,
                 r[0],r[10],r[11],r[12],r[13]);
    }
#endif

#if C3_CIS_RE_RX_GROUP_PAIR
    ESP_LOGI("c3_rx_params", "paired forced first misses=%" PRIu32, s_pair_forced_misses);
#endif
#if C3_CIS_RE_RX_BACKING_SLOT1
    ESP_LOGI("c3_rx_params", "backing rejection reason=%03" PRIx32,
             s_backing_reason);
#endif

    for (unsigned i = 0; i < 5u; ++i)
        ESP_LOGI("c3_rx_params", "RX pre pair%u word0=%08" PRIx32 " status=%08" PRIx32,
                 i, s_ring_before[i], s_ring_before_status[i]);

#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    ESP_LOGI("c3_rx_params", "queue scope job=%" PRIu32 " other=%" PRIu32
             " last_other_callback=%08" PRIx32, s_queue_job_receipts,
             s_queue_other_receipts, s_queue_other_callback);
#endif

#if C3_CIS_RE_RX_REPLACE_START
    ESP_LOGI("c3_rx_params", "ownership blocked start=%" PRIu32 " program=%" PRIu32,
             s_unqualified_start_blocked, s_unowned_program_blocked);
    ESP_LOGI("c3_rx_params", "replacement cancel calls=%" PRIu32 " bad=%" PRIu32,
             s_cancel_calls, s_cancel_bad);
#endif
#if C3_CIS_RE_RX_DEADLINE_PROBE
    ESP_LOGI("c3_rx_params", "deadline unowned=%" PRIu32, s_deadline_unowned);
#endif

#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    ESP_LOGI("c3_rx_params", "logical opportunities prepared=%" PRIu32
             " per_event=%u (one radio activity submitted)", s_bis_prepared_events, s_bis_info.nse);
    for (unsigned i = 0; i < s_bis_info.nse && i < 3u; ++i)
        ESP_LOGI("c3_rx_params", "first opportunity%u time=(%" PRIu32 ",%" PRIu32 ") channel=%u",
                 i + 1u, s_bis_first_opportunities[i].coarse,
                 s_bis_first_opportunities[i].fine, s_bis_first_opportunities[i].channel);
    ESP_LOGI("c3_rx_params", "first-to-third missed=%" PRIu32
             " future=%" PRIu32 " lead3=%" PRIu32 " lead8=%" PRIu32
             " gap_min/max_hus=%" PRId32 "/%" PRId32,
             s_retry_misses, s_retry_future, s_retry_lead3, s_retry_lead8,
             s_retry_gap_min, s_retry_gap_max);
#if C3_CIS_RE_BIS_FIRST_THIRD
    ESP_LOGI("c3_rx_params", "first-to-third retry submitted=%" PRIu32 " late=%" PRIu32,
             s_retry_submitted, s_retry_too_late);
#endif
#if C3_CIS_RE_BIS_CLOCK_TRACK
    ESP_LOGI("c3_rx_params", "clock tracking accepted=%" PRIu32 " rejected=%" PRIu32
             " baseline/correction_mod_hus=%" PRId32 "/%" PRIu32,
             s_clock.accepted, s_clock.rejected, s_clock.baseline_hus, s_clock.correction_hus);
    ESP_LOGI("c3_rx_params", "clock exclusions duplicate=%" PRIu32 " stale=%" PRIu32 " invalid=%" PRIu32,
        s_clock.duplicate,s_clock.stale,s_clock.rejected-s_clock.duplicate-s_clock.stale);
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    unsigned map_receipts=atomic_load_explicit(&s_map_applied,memory_order_acquire);
    for(unsigned i=0;i<map_receipts && i<16u;++i) {
        const map_receipt_t *r=&s_map_receipts[i];
        ESP_LOGI("c3_big_control","applied counter=%u instant=%u cssn=%u map=%02x%02x%02x%02x%02x",
            r->counter,r->instant,r->cssn,r->map[0],r->map[1],r->map[2],r->map[3],r->map[4]);
    }
    ESP_LOGI("c3_big_control", "map applied=%u fault=%u rejected=%u pending=%u active=%02x%02x%02x%02x%02x",
        atomic_load_explicit(&s_map_applied,memory_order_acquire),
        atomic_load_explicit(&s_map_fault,memory_order_acquire),
        atomic_load_explicit(&s_map_rejected,memory_order_acquire),s_map_state.pending,
        s_map_state.active_map[0],s_map_state.active_map[1],s_map_state.active_map[2],
        s_map_state.active_map[3],s_map_state.active_map[4]);
#endif
    c3_rx_phase_stats_t phase;
    c3_rx_param_probe_phase_stats(&phase);
    ESP_LOGI("c3_rx_params","Clock baseline trim_us=%u effective_hus=%" PRId32,(unsigned)C3_CIS_RE_RX_PHASE_TRIM_US,s_phase_trim_effective_hus);
    ESP_LOGI("c3_rx_params", "RX phase samples=%" PRIu32 " rejected=%" PRIu32
             " min/max/last/filter_hus=%" PRId32 "/%" PRId32 "/%" PRId32 "/%" PRId32,
             phase.samples, phase.rejected, phase.minimum_hus, phase.maximum_hus,
             phase.latest_hus, phase.filtered_hus);
    ESP_LOGI("c3_rx_params", "live BIS AA=%08" PRIx32 " CRC=%06" PRIx32
             " counter=%u channel=%u updates=%" PRIu32 " skips=%" PRIu32 " guard_failures=%" PRIu32,
             s_bis_aa, s_bis_crc, s_bis_counter, s_bis_channel,
             s_bis_channel_updates, s_bis_skips, s_bis_guard_failures);
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    ESP_LOGI("c3_rx_params", "selected subevents1/2/3=%" PRIu32 "/%" PRIu32 "/%" PRIu32,
        s_bis_selected_subevents[0], s_bis_selected_subevents[1], s_bis_selected_subevents[2]);
#endif
    unsigned stage = atomic_load_explicit(&s_stage, memory_order_acquire);
#if C3_CIS_RE_RX_DEADLINE_PROBE
    ESP_LOGI("c3_rx_params", "anchor cadence ticks32=%" PRIu32 " ticks44=%" PRIu32
             " ticks64=%" PRIu32 " other=%" PRIu32 " max_ticks=%" PRIu32,
             s_cadence_32, s_cadence_44, s_cadence_64, s_cadence_other, s_cadence_max);
#if C3_CIS_RE_RX_RESERVATION_PROBE
#if C3_CIS_RE_RX_CHANNEL_PROBE
    ESP_LOGI("c3_rx_params", "channel on=%" PRIu32 " off=%" PRIu32 " guard_failures=%" PRIu32,
             s_channel_on, s_channel_off, s_channel_guard);
#endif
    ESP_LOGI("c3_rx_params", "reservation hus=%u changes=%" PRIu32 " guard_failures=%" PRIu32,
             RX_PROGRAM_DURATION_HUS, s_reservation_changes, s_reservation_bad);
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    ESP_LOGI("c3_rx_params", "completion with_data=%" PRIu32 " without_data=%" PRIu32
             " packet_requests=%" PRIu32 " deadline_requests=%" PRIu32,
             s_ended_with_data, s_ended_without_data, s_packet_requests, s_deadline_requests);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    ESP_LOGI("c3_rx_params", "native queue retired=%" PRIu32 " unconfirmed=%" PRIu32,
             s_queue_retired, s_queue_retirement_unconfirmed);
#endif
#endif
    ESP_LOGI("c3_rx_params", "deadline arm errors=%u",
             atomic_load_explicit(&s_deadline_errors, memory_order_relaxed));
#if C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR
    ESP_LOGI("c3_rx_params", "deadline reference=scheduled anchor budget_us=%u", c3_rx_param_probe_deadline_us());
#endif
    ESP_LOGI("c3_rx_params", "stop delay deadline_us=%u samples=%" PRIu32
             " packet_max_hus=%" PRIu32 " deadline_max_hus=%" PRIu32
             " over1ms=%" PRIu32 " over2ms=%" PRIu32 " over5ms=%" PRIu32,
             (unsigned)c3_rx_param_probe_deadline_us(), s_delay_samples,
             s_packet_delay_max_hus, s_deadline_delay_max_hus,
             s_delays_over_1ms, s_delays_over_2ms, s_delays_over_5ms);
#if C3_CIS_RE_RX_COMPLETION_TRACE && C3_CIS_RE_RX_JOB_CALLBACK
    unsigned queue_records=atomic_load_explicit(&s_deadline_queue_count,memory_order_acquire);
    for(unsigned i=0;i<queue_records && i<8u;++i) {
        const deadline_queue_record_t *q=&s_deadline_queue[i];
        ESP_LOGI("c3_rx_params","deadline_queue[%u] event=%"PRIu32" owned=%"PRIu32
            " arbiter=%08"PRIx32" consumer=%u producer=%u count=%u valid=%"PRIu32
            " callback=%08"PRIx32" token=%08"PRIx32,
            i,q->event,q->owned,q->arbiter,q->consumer,q->producer,q->count,
            q->valid,q->callback,q->token);
        ESP_LOGI("c3_rx_params","deadline_mode[%u] event=%"PRIu32" mode=%08"PRIx32" status=%08"PRIx32,
            i,q->event,q->mode,q->status);
        ESP_LOGI("c3_rx_params","deadline_hw[%u] base=%08"PRIx32" valid=%"PRIu32
            " words=%04x/%04x/%04x/%04x/%04x/%04x/%04x/%04x",
            i,q->hardware_base,q->hardware_valid,q->hardware[0],q->hardware[1],
            q->hardware[2],q->hardware[3],q->hardware[4],q->hardware[5],
            q->hardware[6],q->hardware[7]);
    }
#endif
    for (unsigned i = 0; i < 8u; ++i)
        ESP_LOGI("c3_rx_params", "deadline[%u] ctrl=(%" PRIu32 ",%" PRIu32 ")",
                 i, s_deadline_coarse[i], s_deadline_fine[i]);
    for (unsigned i = 0; i < 8u; ++i)
        ESP_LOGI("c3_rx_params", "end[%u] event=%" PRIu32 " ctrl=(%" PRIu32 ",%" PRIu32 ")",
                 i, s_end_events[i], s_end_coarse[i], s_end_fine[i]);
    for (unsigned i = 0; i < 8u; ++i)
        ESP_LOGI("c3_rx_params", "bb_status[%u] request=%08" PRIx32 " end=%08" PRIx32,
                 i, s_request_bb_status[i], s_end_bb_status[i]);
#endif
#if C3_CIS_RE_RX_REQUEST_EVENT_END
    ESP_LOGI("c3_rx_params", "hardware end requests=%u raw=%08" PRIx32
             "->%08" PRIx32,
             atomic_load_explicit(&s_end_requests, memory_order_acquire),
             s_request_before, s_request_after);
#endif
#if CONFIG_C3_CIS_RE_RX_BOUND_END_PROBE
    unsigned patched = atomic_load_explicit(&s_program_patched, memory_order_acquire);
    ESP_LOGI("c3_rx_params", "program flag26 patched=%u", patched);
#if C3_CIS_RE_RX_JOB_CALLBACK
    c3_radio_callback_probe_log();
#endif
#if C3_CIS_RE_RX_BACKING_SLOT1
    ESP_LOGI("c3_rx_params", "backing slot%u copies=%" PRIu32 " programs=%" PRIu32 " guards=%" PRIu32,
             (unsigned)C3_CIS_RE_RX_ACTIVITY_ID_VALUE,
             s_backing_copies, s_backing_programs, s_backing_guards);
#endif
    if (patched != 0u) {
        ESP_LOG_BUFFER_HEX("c3_rx_params", s_program_before, sizeof(s_program_before));
        ESP_LOG_BUFFER_HEX("c3_rx_params", s_program_after, sizeof(s_program_after));
    }
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && CONFIG_C3_CIS_RE_RX_BOUND_END_PROBE
    unsigned trace_count = atomic_load_explicit(&s_program_trace_count, memory_order_acquire);
    for (unsigned i=0;i<trace_count && i<4u;i++) {
        const program_trace_t *trace = &s_program_trace[i];
        ESP_LOGI("c3_rx_params", "program trace%u producer=%u consumer=%u outstanding=%u activity=%u channel_raw=%04x",
            i,trace->producer,trace->consumer,trace->outstanding,trace->input[24],trace->channel_raw);
        ESP_LOG_BUFFER_HEX("c3_rx_params",trace->input,sizeof trace->input);
        ESP_LOG_BUFFER_HEX("c3_rx_params",trace->hardware,sizeof trace->hardware);
#if C3_CIS_RE_RX_JOB_CALLBACK
        c3_program_re_push_t expected, later;
        bool planned=c3_program_re_push_plan(trace->input,trace->prior_hw,trace->prior_sw,
            trace->producer,trace->consumer,trace->outstanding,trace->previous_coarse,
            trace->time_before[0],trace->time_before[1],&expected);
        bool after_planned=c3_program_re_push_plan(trace->input,trace->prior_hw,trace->prior_sw,
            trace->producer,trace->consumer,trace->outstanding,trace->previous_coarse,
            trace->time_after[0],trace->time_after[1],&later);
        unsigned hw_bad=0,sw_bad=0;
        if (planned) for (unsigned j=0;j<16u;++j) {
            uint8_t mask=j==0u ? 0xc7u : 0xffu;
            if ((expected.ble.hardware[j]&mask)!=(trace->hardware[j]&mask)) ++hw_bad;
            if (expected.software[j]!=trace->software_after[j]) ++sw_bad;
        }
        ESP_LOGI("c3_rx_params", "shadow%u planned=%u hw_bad=%u sw_bad=%u queue_ok=%u time_stable=%u submit=%u",
            i,planned,hw_bad,sw_bad,planned && expected.producer_after==trace->producer_after &&
            expected.outstanding_after==trace->outstanding_after,
            planned && after_planned && expected.ble.submit==later.ble.submit,
            planned && expected.ble.submit);
#endif
    }
#endif
    ESP_LOGI("c3_rx_params", "test end ISR calls=%u last_raw=%u",
             atomic_load_explicit(&s_end_calls, memory_order_relaxed),
             atomic_load_explicit(&s_end_argument, memory_order_relaxed));
    if (stage >= 2u) {
        ESP_LOGI("c3_rx_params", "activity before (90 bytes, raw)");
        ESP_LOG_BUFFER_HEX("c3_rx_params", s_activity_before, sizeof(s_activity_before));
        ESP_LOGI("c3_rx_params", "activity after (90 bytes, raw)");
        ESP_LOG_BUFFER_HEX("c3_rx_params", s_activity_after, sizeof(s_activity_after));
    }
#if CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE
    ESP_LOGI("c3_rx_params", "normal_hypothesis control=%04x->%04x mode=%08" PRIx32
             "->%08" PRIx32 " inserted=%" PRIu32 " starts=%" PRIu32,
             s_control_before, s_control_after, s_mmio_before, s_mmio_after,
             s_insertions, s_starts);
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
    ESP_LOGI("c3_rx_params", "acquisition margin_us=%u", (unsigned)C3_CIS_RE_RX_EARLY_US);
    ESP_LOGI("c3_rx_params", "window raw26=%04x->%04x native_input=%u",
             s_window_before, s_window_after, (unsigned)C3_CIS_RE_RX_WINDOW_INPUT);
#endif
#if C3_CIS_RE_RX_CLEAR_DTM_CONTROL
    ESP_LOGI("c3_rx_params", "DTM raw control=%08" PRIx32 "->%08" PRIx32,
             s_dtm_control_before, s_dtm_control_after);
#endif
    for (unsigned i = 0; i < s_starts && i < 8u; ++i)
        ESP_LOGI("c3_rx_params", "anchor[%u] requested=%" PRIu32 " callback=(%" PRIu32 ",%" PRIu32 ")",
                 i, s_requested[i], s_observed[i], s_observed_fine[i]);
#endif
    ESP_LOGI("c3_rx_params", "installed=%u stage=%u activity=%08" PRIx32
             " before=%04x/%04x/%04x/%04x after=%04x/%04x/%04x/%04x",
             atomic_load_explicit(&s_installed, memory_order_acquire), stage, s_address, s_before[0], s_before[1], s_before[2], s_before[3],
             s_after[0], s_after[1], s_after[2], s_after[3]);
}
#if C3_CIS_RE_RX_DEADLINE_PROBE
static bool IRAM_ATTR deadline_cb(gptimer_handle_t timer,
                                  const gptimer_alarm_event_data_t *data, void *arg)
{
    (void)timer; (void)arg;
    if (atomic_load_explicit(&s_deadline_enabled, memory_order_acquire) &&
        s_deadline_event == c3_rx_param_probe_event_number() &&
        data->count_value >= s_deadline_alarm.alarm_count) {
        unsigned n = atomic_load_explicit(&s_end_requests, memory_order_relaxed);
#if C3_CIS_RE_RX_LEGACY_DIAGNOSTIC_CADENCE
        if (n < 8u) controller_time(&s_deadline_coarse[n], &s_deadline_fine[n]);
#else
        uint32_t coarse, fine;
        controller_time(&coarse, &fine);
        if (n < 8u) {
            s_deadline_coarse[n] = coarse;
            s_deadline_fine[n] = fine;
        }
#endif
#if C3_CIS_RE_RX_JOB_CALLBACK
        bool owned=c3_radio_callback_probe_deadline_owned(s_deadline_event);
#if C3_CIS_RE_RX_COMPLETION_TRACE
        unsigned qi=atomic_load_explicit(&s_deadline_queue_count,memory_order_relaxed);
        if(qi<8u) {
            deadline_queue_record_t *q=&s_deadline_queue[qi];
            q->event=s_deadline_event; q->owned=owned;
            q->mode=*(volatile uint32_t *)0x60031000u;
            q->status=*(volatile uint32_t *)0x60031060u;
            q->arbiter=*(volatile uint32_t *)(sch_arb_env+8u);
            q->consumer=*(volatile uint8_t *)(sch_prog_env+256u);
            q->producer=*(volatile uint8_t *)(sch_prog_env+257u);
            q->count=*(volatile uint8_t *)(sch_prog_env+258u);
            q->callback=q->token=q->valid=0u;
            if(q->consumer<16u) {
                volatile uint32_t *entry=(volatile uint32_t *)(sch_prog_env+16u*q->consumer);
                q->callback=entry[1]; q->token=entry[2];
                q->valid=*(volatile uint8_t *)((uintptr_t)entry+12u);
            }
            /* Cached from the existing programmer map-offset observation.
             * No additional platform-function calls from GPTimer ISR. */
            uintptr_t base=atomic_load_explicit(&s_deadline_hw_base,memory_order_acquire);
            q->hardware_base=base; q->hardware_valid=0u;
            for(unsigned h=0;h<8u;++h) q->hardware[h]=0u;
            if(q->consumer<16u && base>=0x3fc80000u && base<=0x3fce0000u-256u) {
                volatile uint16_t *record=(volatile uint16_t *)(base+16u*q->consumer);
                for(unsigned h=0;h<8u;++h) q->hardware[h]=record[h];
                q->hardware_valid=1u;
            }
            atomic_store_explicit(&s_deadline_queue_count,qi+1u,memory_order_release);
        }
#endif
        if (!owned) {
            ++s_deadline_unowned;
            return false;
        }
#endif
        request_end(false);
    }
    return false;
}

#if C3_CIS_RE_RX_GROUP_PAIR
void IRAM_ATTR c3_rx_param_probe_pair_activate(uint32_t coarse, uint32_t fine)
{
    c3_rx_param_probe_job_activate(coarse,fine,
        C3_CIS_RE_RX_ADJACENT_PAIR ? 1u : 2u,s_starts+1u);
}
void IRAM_ATTR c3_rx_param_probe_job_activate(uint32_t coarse,uint32_t fine,
                                             uint8_t subevent,uint32_t event)
{
    s_bis_active_sub=subevent;
    s_starts=event;
    s_pair_deadline = true;
    s_pair_deadline_coarse = coarse;
    s_pair_deadline_fine = fine;
    deadline_arm();
}
#endif

static void IRAM_ATTR deadline_arm(void)
{
    if (!atomic_load_explicit(&s_deadline_enabled, memory_order_acquire) ||
        quota_reached(atomic_load_explicit(&s_end_requests, memory_order_relaxed))) return;
    unsigned long long count;
    uint32_t delay = c3_rx_param_probe_deadline_us();
    esp_err_t rc = ESP_OK;
#if C3_CIS_RE_RX_DEADLINE_FROM_ANCHOR
    uintptr_t env = (uintptr_t)lld_test_env;
    uint32_t coarse, fine;
    controller_time(&coarse, &fine);
    if (env < 0x3fc80000u || env > 0x3fce0000u - 44u || (env & 3u) ||
        !c3_rx_deadline_delay_us(coarse, fine,
#if C3_CIS_RE_RX_GROUP_PAIR
            s_pair_deadline ? s_pair_deadline_coarse :
#endif
            *(volatile const uint32_t *)(env + 4u),
#if C3_CIS_RE_RX_GROUP_PAIR
            s_pair_deadline ? s_pair_deadline_fine :
#endif
            *(volatile const uint32_t *)(env + 8u),
            c3_rx_param_probe_deadline_us(), &delay)) rc = ESP_ERR_INVALID_STATE;
#endif
    if (rc == ESP_OK) rc = gptimer_get_raw_count(s_deadline_timer, &count);
    if (rc == ESP_OK) {
        s_deadline_event = c3_rx_param_probe_event_number();
        /* Opt-in anchor budget accounts for callback lead. Clock/count reads
         * have finite skew; neither mode claims an exact antenna deadline. */
        s_deadline_alarm.alarm_count = count + delay;
        rc = gptimer_set_alarm_action(s_deadline_timer, &s_deadline_alarm);
    }
    if (rc != ESP_OK)
        atomic_fetch_add_explicit(&s_deadline_errors, 1u, memory_order_relaxed);
}
#endif

esp_err_t c3_rx_param_probe_init(void)
{
#if C3_CIS_RE_RX_DEADLINE_PROBE
    /* All driver allocation/interrupt installation occurs in the app task. */
    gptimer_config_t cfg = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000u,
    };
    esp_err_t rc = gptimer_new_timer(&cfg, &s_deadline_timer);
    if (rc != ESP_OK) return rc;
    gptimer_event_callbacks_t callbacks = { .on_alarm = deadline_cb };
    rc = gptimer_register_event_callbacks(s_deadline_timer, &callbacks, NULL);
    if (rc != ESP_OK) { gptimer_del_timer(s_deadline_timer); s_deadline_timer = NULL; return rc; }
    rc = gptimer_enable(s_deadline_timer);
    if (rc != ESP_OK) { gptimer_del_timer(s_deadline_timer); s_deadline_timer = NULL; return rc; }
    rc = gptimer_start(s_deadline_timer);
    if (rc != ESP_OK) {
        gptimer_disable(s_deadline_timer); gptimer_del_timer(s_deadline_timer);
        s_deadline_timer = NULL; return rc;
    }
    atomic_store_explicit(&s_deadline_enabled, true, memory_order_release);
#endif
    return ESP_OK;
}

void c3_rx_param_probe_stop_timer(void)
{
#if C3_CIS_RE_RX_DEADLINE_PROBE
    atomic_store_explicit(&s_deadline_enabled, false, memory_order_release);
    if (s_deadline_timer != NULL) {
        gptimer_set_alarm_action(s_deadline_timer, NULL);
        gptimer_stop(s_deadline_timer);
        gptimer_disable(s_deadline_timer);
        gptimer_del_timer(s_deadline_timer);
        s_deadline_timer = NULL;
    }
#endif
}

void c3_rx_param_probe_begin_stop(void)
{
#if C3_CIS_RE_RX_REQUEST_EVENT_END
    atomic_store_explicit(&s_stop_pending, true, memory_order_release);
#endif
}

bool IRAM_ATTR c3_rx_param_probe_end_observation(uint32_t out[10])
{
#if C3_CIS_RE_RX_REQUEST_EVENT_END && C3_CIS_RE_RX_DEADLINE_PROBE
    if (!out) return false;
    unsigned before = atomic_load_explicit(&s_end_observation_seq, memory_order_acquire);
    if (!before || (before & 1u)) return false;
    for (unsigned i = 0; i < 10u; ++i) out[i] = s_end_observation[i];
    atomic_thread_fence(memory_order_acquire);
    return before == atomic_load_explicit(&s_end_observation_seq, memory_order_relaxed);
#else
    (void)out;
    return false;
#endif
}

#endif
