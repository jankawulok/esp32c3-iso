#ifndef C3_CIS_RE_LEAN_BUILD
#define C3_CIS_RE_LEAN_BUILD 0
#endif
#if !C3_CIS_RE_LEAN_BUILD
#include "c3_rx_ring_probe.h"
#include "c3_split_radio.h"
#include "c3_radio_callback_probe.h"
#endif
#include "sdkconfig.h"
#include "c3_sync_probe.h"
#include "c3_handoff_idle.h"
#include "c3_biginfo.h"
#include "c3_bis_channel.h"
#include "c3_bis_plan.h"
#include "c3_big_control.h"
#if !C3_CIS_RE_LEAN_BUILD
#include "c3_rx_param_probe.h"
#endif

#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdatomic.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

/* Raw a0 input/return shims recovered previously in ACL/DTM experiments.
 * lld_sync.o:r_lld_sync_process_pkt_rx +0x2c/+0x2e passes its activity
 * argument to IP+0x2a4 and tests returned a0. No new typed ABI is inferred. */
#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#endif
extern uintptr_t __real_r_sch_prog_push(uintptr_t descriptor_raw);
extern uintptr_t __real_r_lld_rxdesc_check_hack(uintptr_t activity_raw);
extern uint8_t *p_lld_env;
extern uint8_t *p_llm_env;
extern uintptr_t *r_plf_funcs_p;
extern uintptr_t *r_ip_funcs_p;
#ifndef C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE
#define C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE 0
#endif
#ifndef C3_CIS_RE_PERIODIC_EVENT_TRACE
#define C3_CIS_RE_PERIODIC_EVENT_TRACE 0
#endif
#ifndef CONFIG_BT_CTRL_BLE_MAX_ACT_EFF
#define CONFIG_BT_CTRL_BLE_MAX_ACT_EFF 10
#endif
extern uintptr_t lld_con_env[];
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
extern uint8_t *lld_test_env;
#endif
extern uintptr_t lld_sync_env[];
extern uint16_t lld_exp_sync_pos_tab[];
extern uint8_t sdk_cfg_priv_opts[];
#if !C3_CIS_RE_LEAN_BUILD
#if C3_CIS_RE_PERIODIC_CHAIN_RESERVE
static uint32_t chain_reservations;
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
/* Component-owned forwarding helpers; each invokes the stock call once. */
extern uintptr_t c3_dtm_probe_rx_check(uintptr_t raw);
extern uintptr_t c3_rx_param_program_push(uintptr_t raw);
#endif
/* ROM symbols and exact reads at 4002814c..400281ac; no private structure. */
/* Archive lld_sync.o callers pass only activity in a0 to IP+376; the
 * relocation resolves r_lld_sync_trunc_ind. Body consumes a0 and callers
 * ignore result. Raw forwarding shim preserves a0, no public ABI claimed. */
extern uintptr_t __real_r_lld_sync_trunc_ind(uintptr_t activity_raw);
typedef struct {
    uintptr_t caller, env;
    uint32_t activity, duration, next_coarse, next_fine;
    uint32_t coarse, fine, packet_sequence;
    uint16_t total, activity24;
    uint8_t state91, raw98, raw99, raw100;
} trunc_trace_t;
static trunc_trace_t trunc_trace[8];
static atomic_uint trunc_trace_count, trunc_trace_ready;
static unsigned trunc_trace_logged;
/* ROM40021122 and sync caller4002848c..498 establish a0/a1/a2;
 * return is explicitly0/1. Raw forwarding only, no private ABI exported. */
extern uintptr_t __real_r_lld_calc_aux_rx(uintptr_t destination,
                                        uintptr_t descriptor_index, uintptr_t aux_raw);
typedef struct {
    uintptr_t caller, destination, index, aux, result;
    uint8_t output[14];
} aux_calc_trace_t;
static aux_calc_trace_t aux_calc_trace[4];
static atomic_uint aux_calc_count, aux_calc_ready;
static unsigned aux_calc_logged;
/* ROM400286c4..cc passes a0 activity/a1 raw selector; caller ignores a0.
 * ROM40028216 consumes those two inputs. Preserve raw return, no public ABI. */
extern uintptr_t __real_r_lld_sync_process_pkt_rx_pkt_check(uintptr_t activity, uintptr_t selector);
typedef struct {
    uintptr_t caller;
    uint16_t words[10], before, after;
    uint32_t next_coarse, next_fine, entry_coarse, entry_fine, exit_coarse, exit_fine;
    uint16_t correction_us;
    uint16_t event, channel;
    uint16_t activity_raw4, activity_raw26, activity_raw32;
    uint16_t activity_raw38, activity_raw40, activity_raw70;
    uint32_t program_sequence;
    uint32_t shadow_output[4], shadow_aux;
    uint32_t bb_mode, bb_status, irq_status, irq_indication;
    uint32_t request_before, request_after, request_coarse, request_fine;
    uint8_t end_requested;
    uint8_t shadow_result;
    uint8_t timing_valid;
    uint8_t cursor, selector, copied, prefix[16];
} pkt_chain_trace_t;
enum { PACKET_TRACE_COUNT = C3_CIS_RE_PERIODIC_EVENT_TRACE ? 8 : 4 };
static pkt_chain_trace_t pkt_chain_trace[PACKET_TRACE_COUNT];
static atomic_uint pkt_chain_count, pkt_chain_ready;
static unsigned pkt_chain_logged;
#if C3_CIS_RE_PERIODIC_END_PROBE
static bool periodic_end_requested;
#endif

/* Component-owned records, not a private controller structure. The native
 * sync start callback at 400291d0..40029226 supplies IP+0x148 as callback,
 * activity at descriptor+24, coarse/fine at +4/+8, then calls IP+0x6c8.
 * Selector0x400 record stride90 and channel+22 are instruction-backed. */
typedef struct {
    uint32_t coarse, fine, duration;
    uint32_t access_address;
    uint16_t control, channel_before, channel_after, status, event;
    uint16_t raw4, raw26, raw32, raw38, raw40, raw70;
    uint8_t state99, changed, predicted_channel, prediction_valid;
} sync_program_trace_t;
static sync_program_trace_t sync_program_trace[8];
static atomic_uint sync_program_count, sync_program_ready;
static unsigned sync_program_logged;
#if C3_CIS_RE_PERIODIC_EVENT_TRACE
/* Component-owned reset-surviving diagnostic record, not controller memory.
 * Capture only the native error IRQ; task drain prints it after a reset.
 * Native ISR remains responsible for acknowledgement/error handling. */
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
extern uint8_t sch_prog_env[], sch_arb_env[];
enum {
    BB_ERROR_QUEUE_ENTRIES = 2,
    BB_ERROR_QUEUE_ENTRY_WORDS = 5,
    BB_ERROR_QUEUE_FIRST = 92,
    BB_ERROR_QUEUE_AFTER = BB_ERROR_QUEUE_FIRST + BB_ERROR_QUEUE_ENTRIES * BB_ERROR_QUEUE_ENTRY_WORDS,
    BB_ERROR_EM_BEFORE = BB_ERROR_QUEUE_AFTER + 1,
    BB_ERROR_EM_FIRST,
    BB_ERROR_EM_WORDS_PER_ENTRY = 4,
    BB_ERROR_EM_AFTER = BB_ERROR_EM_FIRST + BB_ERROR_QUEUE_ENTRIES * BB_ERROR_EM_WORDS_PER_ENTRY,
    BB_ERROR_STATES_BEFORE = BB_ERROR_EM_AFTER + 1,
    BB_ERROR_STATES_AFTER = BB_ERROR_STATES_BEFORE + 2,
    BB_ERROR_INDICATION_AFTER = BB_ERROR_STATES_AFTER + 2,
    BB_ERROR_CHECKSUM = BB_ERROR_INDICATION_AFTER + 1,
    BB_ERROR_WORDS = BB_ERROR_CHECKSUM + 1,
};
static RTC_NOINIT_ATTR volatile uint32_t bb_error_snapshot[BB_ERROR_WORDS];
#define BB_ERROR_SNAPSHOT_MAGIC 0xc3be000bu

static uint32_t IRAM_ATTR bb_error_queue_indices(void)
{
    return *(volatile const uint8_t *)(sch_prog_env + 256u) |
        ((uint32_t)*(volatile const uint8_t *)(sch_prog_env + 257u) << 8) |
        ((uint32_t)*(volatile const uint8_t *)(sch_prog_env + 258u) << 16);
}

/* Same raw bits as the stock programmer end handler. Keep all slots
 * visible, including ones outside the current software queue. */
static void IRAM_ATTR capture_bb_error_states(uintptr_t base, bool mapped, unsigned word)
{
    for (unsigned half = 0; half < 2u; ++half) {
        uint32_t states = 0;
        if (mapped) {
            for (unsigned i = 0; i < 8u; ++i) {
                unsigned slot = half * 8u + i;
                uint16_t header = *(volatile const uint16_t *)(base + slot * 16u);
                states |= (uint32_t)((header >> 3) & 7u) << (i * 4u);
            }
        } else {
            states = UINT32_MAX;
        }
        bb_error_snapshot[word + half] = states;
    }
}

static void IRAM_ATTR capture_bb_error_queue(uint32_t indices)
{
    unsigned consumer = indices & 0xffu, producer = (indices >> 8) & 0xffu;
    unsigned count = indices >> 16;
    bool valid = consumer < 16u && producer < 16u && count <= 16u;
    /* Pinned ROM EMI LUT entry for offset zero selects register 0x60031204
     * and has zero residual offset. Read it directly to avoid mapper calls
     * and their error hooks in the fault IRQ. */
    volatile const uint32_t *const em_selector = (volatile const uint32_t *)0x60031204u;
    uint32_t em_raw = *em_selector;
    uintptr_t em_base = 0x3fc00000u + ((em_raw << 2) & 0x000ffffcu);
    /* The ROM also compares the register's upper field times four with
     * the LUT offset. For selector zero a nonzero upper field is invalid. */
    bool em_valid = (em_raw >> 18) == 0u &&
        em_base >= 0x3fc80000u && em_base <= 0x3fce0000u - 256u;
    bb_error_snapshot[BB_ERROR_EM_BEFORE] = em_raw;
    capture_bb_error_states(em_base, valid && em_valid, BB_ERROR_STATES_BEFORE);
    for (unsigned i = 0; i < BB_ERROR_QUEUE_ENTRIES; ++i) {
        unsigned word = BB_ERROR_QUEUE_FIRST + i * BB_ERROR_QUEUE_ENTRY_WORDS;
        uint32_t timing = 0, callback = 0, context = 0, flags = 0, token = 0;
        if (valid && i < count) {
            unsigned slot = (consumer + i) & 15u;
            volatile const uint32_t *entry =
                (volatile const uint32_t *)(sch_prog_env + slot * 16u);
            timing = entry[0];
            callback = entry[1];
            context = entry[2];
            flags = entry[3];
#if C3_CIS_RE_RX_JOB_CALLBACK
            if (flags & 0xffu)
                token = c3_radio_callback_probe_queue_token(callback, context);
#endif
        }
        bb_error_snapshot[word] = timing;
        bb_error_snapshot[word + 1u] = callback;
        bb_error_snapshot[word + 2u] = context;
        bb_error_snapshot[word + 3u] = flags;
        bb_error_snapshot[word + 4u] = token;

        unsigned hw_word = BB_ERROR_EM_FIRST + i * BB_ERROR_EM_WORDS_PER_ENTRY;
        for (unsigned j = 0; j < BB_ERROR_EM_WORDS_PER_ENTRY; ++j) {
            uint32_t raw = 0;
            if (valid && i < count && em_valid) {
                unsigned slot = (consumer + i) & 15u;
                volatile const uint16_t *entry =
                    (volatile const uint16_t *)(em_base + slot * 16u);
                raw = entry[j * 2u] | ((uint32_t)entry[j * 2u + 1u] << 16);
            }
            bb_error_snapshot[hw_word + j] = raw;
        }
    }
    capture_bb_error_states(em_base, valid && em_valid && *em_selector == em_raw,
        BB_ERROR_STATES_AFTER);
    bb_error_snapshot[BB_ERROR_EM_AFTER] = *em_selector;
    bb_error_snapshot[BB_ERROR_INDICATION_AFTER] = *(volatile const uint32_t *)0x600312d8u;
    bb_error_snapshot[BB_ERROR_QUEUE_AFTER] = bb_error_queue_indices();
}
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
#include "c3_acl_bis_single.h"
#elif C3_CIS_RE_ACL_CONTROLLER_RX
#include "c3_acl_controller_rx.h"
#endif
static void IRAM_ATTR capture_bb_error(void)
{
    uint32_t irq = *(volatile const uint32_t *)0x60031010u;
    if (!(irq & 256u) || bb_error_snapshot[0] == BB_ERROR_SNAPSHOT_MAGIC) return;
    bb_error_snapshot[0] = 0;
    bb_error_snapshot[1] = irq;
    bb_error_snapshot[2] = *(volatile const uint32_t *)0x60031060u;
    bb_error_snapshot[3] = *(volatile const uint32_t *)0x60031000u;
    bb_error_snapshot[4] = *(volatile const uint32_t *)0x600312d8u;
    uintptr_t object = (uintptr_t)lld_test_env;
    bb_error_snapshot[5] = object;
    bb_error_snapshot[6] = object >= 0x3fc80000u && object <= 0x3fce0000u - 44u ?
        *(volatile const uint8_t *)(object + 42u) : UINT32_MAX;
    bb_error_snapshot[7] = *(volatile const uint32_t *)(sch_arb_env + 8u);
    uint32_t queue_indices = bb_error_queue_indices();
    bb_error_snapshot[8] = queue_indices;
    capture_bb_error_queue(queue_indices);
    uint32_t request[10] = {0};
    bb_error_snapshot[9] = c3_rx_param_probe_end_observation(request);
    for (unsigned i = 0; i < 10u; ++i) bb_error_snapshot[10u + i] = request[i];
    uint32_t owner[5];
    c3_rx_param_probe_owner_observation(owner);
    for (unsigned i = 0; i < 5u; ++i) bb_error_snapshot[20u + i] = owner[i];
    uint32_t ring[37];
    c3_rx_param_probe_ring_observation(ring);
    for (unsigned i = 0; i < 37u; ++i) bb_error_snapshot[25u + i] = ring[i];
    uint32_t radio[6] = {0};
#if C3_CIS_RE_RX_JOB_CALLBACK
    c3_radio_callback_probe_fault_observation(radio);
#endif
    for (unsigned i = 0; i < 6u; ++i) bb_error_snapshot[62u+i] = radio[i];
    for(unsigned i=68u;i<92u;++i)bb_error_snapshot[i]=0;
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    c3_acl_bis_fault_observation(&bb_error_snapshot[68]);
#elif C3_CIS_RE_ACL_CONTROLLER_RX
    uint32_t obs[24];
    c3_acl_controller_rx_fault_observation(obs);
    for (unsigned i = 0u; i < 24u; ++i) bb_error_snapshot[68u + i] = obs[i];
#endif
    uint32_t check = BB_ERROR_SNAPSHOT_MAGIC;
    for (unsigned i = 1; i < BB_ERROR_CHECKSUM; ++i) check ^= bb_error_snapshot[i];
    bb_error_snapshot[BB_ERROR_CHECKSUM] = check;
    __asm__ volatile("fence rw,rw" ::: "memory");
    bb_error_snapshot[0] = BB_ERROR_SNAPSHOT_MAGIC;
}
#endif
/* ROM40029054..74 forwards activity a0, callback raw a1, zero a2 to
 * IP+0x14c. EOF body40028db2 saves a0/a2. Forward three raw registers. */
extern uintptr_t __real_r_lld_sync_frm_eof_isr(uintptr_t,uintptr_t,uintptr_t);
typedef struct {
    uintptr_t caller, callback_raw;
    uint32_t sequence, coarse, fine, bb_mode, bb_status;
    uint16_t event, channel, status, after_event;
    uint8_t chain, after_chain;
} sync_end_trace_t;
static sync_end_trace_t sync_end_trace[4];
static atomic_uint sync_end_count, sync_end_ready;
static unsigned sync_end_logged;
typedef struct {
    uintptr_t raw, reset_target, handler_target, state_target;
    uint32_t sequence, entry_coarse, entry_fine, exit_coarse, exit_fine;
    uint32_t irq_status, irq_indication;
    uint8_t indication_mode;
} scheduler_end_trace_t;
static scheduler_end_trace_t scheduler_end_trace[4];
static atomic_uint scheduler_end_count, scheduler_end_ready;
static unsigned scheduler_end_logged;
/* PLF+0x88→r_btdm_isr→IP+0x12c. Caller ignores return; body
 * consumes no incoming arguments. Evidence ble_irq_registration below. */
extern void __real_r_rwble_isr_hack(void);
typedef struct {
    uint32_t sequence, entry_coarse, entry_fine, exit_coarse, exit_fine;
    uint32_t status, indication, ble_status;
    uint16_t activity_raw70;
} ble_irq_trace_t;
static ble_irq_trace_t ble_irq_trace[8];
static atomic_uint ble_irq_count, ble_irq_ready;
static unsigned ble_irq_logged;
extern void __real_r_rwbtdm_isr_wrapper_hack(void);
static ble_irq_trace_t bb_irq_trace[8];
static atomic_uint bb_irq_count, bb_irq_ready;
static unsigned bb_irq_logged;



#endif


enum { DEPTH = 64, SOURCES = 2 };
typedef struct { uint32_t selector, result; } record_t;
typedef struct {
    record_t records[DEPTH];
    atomic_uint head, tail, dropped;
} ring_t;
static ring_t rings[SOURCES];
#endif
enum { SNAPSHOTS = 4, SNAPSHOT_BYTES = 64 };
typedef struct {
    uint32_t descriptor, buffer;
    uint16_t words[10];
    uint8_t payload[SNAPSHOT_BYTES];
    uint8_t cursor, length, copied, wire_length;
    uint16_t timing_correction_us, extra_correction_us;
    uint8_t timing_valid, native_phy;
    uint8_t chain_observed, raw98_before, raw99_before, raw100_before;
    uint16_t activity_control, activity_channel, activity_status;
} snapshot_t;
static snapshot_t snapshots[SNAPSHOTS];
static atomic_uint snapshot_head, snapshot_tail, snapshot_stage, snapshot_dropped;
static atomic_bool sync_is_established;
static atomic_bool activity_record_logged;
static atomic_bool bis_candidate_ready;
static portMUX_TYPE bis_candidate_mux=portMUX_INITIALIZER_UNLOCKED;
static c3_biginfo_t bis_candidate_info;
static c3_bis_plan_t bis_candidate_plan;
static c3_biginfo_security_t bis_candidate_security;
bool c3_sync_probe_snapshots_drained(void)
{
    if (!c3_sync_probe_activity_released()) return false;
    /* Tail release follows candidate publication. PA release is required:
     * equality during active reception would not be a freshness receipt. */
    unsigned tail=atomic_load_explicit(&snapshot_tail,memory_order_acquire);
    unsigned head=atomic_load_explicit(&snapshot_head,memory_order_acquire);
    return tail==head;
}
bool c3_sync_probe_get_bis_candidate_security(c3_biginfo_t *info,
                                              c3_bis_plan_t *plan,
                                              c3_biginfo_security_t *security)
{
    if (!info || !plan) return false;
    portENTER_CRITICAL(&bis_candidate_mux);
    bool ready=atomic_load_explicit(&bis_candidate_ready,memory_order_acquire);
    if(ready) {
        *info=bis_candidate_info;
        *plan=bis_candidate_plan;
        if(security)*security=bis_candidate_security;
    }
    portEXIT_CRITICAL(&bis_candidate_mux);
    return ready;
}
bool c3_sync_probe_get_bis_candidate(c3_biginfo_t *info, c3_bis_plan_t *plan)
{
    c3_biginfo_security_t sec={0};
    if (!c3_sync_probe_get_bis_candidate_security(info,plan,&sec)) return false;
    return !sec.encrypted;
}
/* Called only by the normal snapshot consumer while acquisition is quiescent. */
bool c3_sync_probe_reset_candidate(void)
{
    if (atomic_load_explicit(&sync_is_established, memory_order_acquire) ||
        !c3_sync_probe_activity_released() || lld_test_env != NULL) return false;
    atomic_store_explicit(&snapshot_tail, atomic_load_explicit(&snapshot_head,
        memory_order_acquire), memory_order_release);
    portENTER_CRITICAL(&bis_candidate_mux);
    atomic_store_explicit(&bis_candidate_ready, false, memory_order_release);
    bis_candidate_security=(c3_biginfo_security_t){0};
    portEXIT_CRITICAL(&bis_candidate_mux);
    return true;
}
static int IRAM_ATTR active_sync_id(void)
{
    for (unsigned i = 0u; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (((volatile const uintptr_t *)lld_sync_env)[i] != 0u) return (int)i;
    }
    return -1;
}
bool IRAM_ATTR c3_sync_probe_activity_released(void)
{
    return active_sync_id() < 0;
}
#if !C3_CIS_RE_LEAN_BUILD
static uint8_t activity_sample_count;
static uint16_t activity_sequence[8][2];
static bool activity_was_established;
#endif

void c3_sync_probe_set_established(bool established)
{
    atomic_store_explicit(&sync_is_established, established, memory_order_release);
    if (!established)
        atomic_store_explicit(&activity_record_logged, false, memory_order_relaxed);
}

static inline uintptr_t IRAM_ATTR __attribute__((always_inline)) map_offset(
    uintptr_t fn, uintptr_t offset)
{
    register uintptr_t a0_value __asm__("a0") = offset;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(a0_value) : "r"(fn)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return a0_value;
}

static inline bool IRAM_ATTR __attribute__((always_inline)) internal_range(
    uintptr_t ptr, unsigned size)
{
    return ptr >= UINT32_C(0x3fc80000) && ptr <= UINT32_C(0x3fce0000) - size;
}

/* Same evidence-backed two-register time read as RX timing probe. */
static inline void IRAM_ATTR __attribute__((always_inline))
aux_clock_read(uint32_t *coarse, uint32_t *fine)
{
    register uint32_t a0_value __asm__("a0");
    register uint32_t a1_value __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0_value), "=r"(a1_value)
                     : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    *coarse=a0_value; *fine=a1_value;
}

/* ROM4002b962..4002b9aa: platform+56 getter, count byte13,
 * p_llm_env+8 table pointer, stride68, state byte64. Read only.
 * Getter body40031464 ignores inputs and returns SDK options in a0. */
static unsigned manager_states_read(uint8_t states[20], uint32_t *address)
{
    if (!r_plf_funcs_p || !internal_range((uintptr_t)p_llm_env, 12)) return 0;
    uintptr_t getter = r_plf_funcs_p[56u / sizeof(uintptr_t)];
    if (!getter) return 0;
    uintptr_t opts = map_offset(getter, 0);
    if (!internal_range(opts, 14)) return 0;
    unsigned count = *(volatile const uint8_t *)(opts + 13);
    uintptr_t table = *(volatile const uintptr_t *)(p_llm_env + 8);
    if (count == 0 || count > 20 || !internal_range(table, count * 68)) return 0;
    for (unsigned i = 0; i < count; ++i)
        states[i] = *(volatile const uint8_t *)(table + i * 68 + 64);
    *address = table;
    return count;
}
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *address)
{
    if(!states || !address)return 0;
    *address=0;
    return manager_states_read(states,address);
}
bool c3_sync_probe_controller_idle(void)
{
    uint8_t states[20];
    uint32_t address;
    unsigned count = manager_states_read(states, &address);
    if (!count) return false;
    for (unsigned i = 0; i < count; ++i) if (states[i]) return false;
    return true;
}
bool c3_sync_probe_retained_scan_idle(void)
{
    extern uint8_t *lld_scan_env;
    extern uint8_t sch_arb_env[],sch_prog_env[];
    if(!c3_sync_probe_activity_released() || lld_test_env ||
       !internal_range((uintptr_t)sch_arb_env,20u) ||
       !internal_range((uintptr_t)sch_prog_env,258u))return false;
    for(unsigned i=0;i<10u;i++)if(((volatile const uintptr_t *)lld_con_env)[i])return false;
    uint8_t states[20];uint32_t address;
    unsigned count=manager_states_read(states,&address);
    if(!count || count>10u)return false;
    c3_handoff_idle_snapshot_t snapshot={.count=(uint8_t)count,
        .scan_env=(uint32_t)(uintptr_t)lld_scan_env,
        .arb_head=*(volatile const uint32_t *)(sch_arb_env+0u),
        .arb_active=*(volatile const uint32_t *)(sch_arb_env+8u),
        .arb_secondary=*(volatile const uint32_t *)(sch_arb_env+12u),
        .consumer=*(volatile const uint8_t *)(sch_prog_env+256u),
        .producer=*(volatile const uint8_t *)(sch_prog_env+257u)};
    for(unsigned i=0;i<count;i++)snapshot.states[i]=states[i];
    for(unsigned i=0;i<16u;i++)if(*(volatile const uint8_t *)(sch_prog_env+i*16u+12u))snapshot.valid_entries|=(uint16_t)(1u<<i);
    return c3_handoff_retained_scan_idle(&snapshot);
}
#if !C3_CIS_RE_LEAN_BUILD
void c3_sync_probe_log_manager_states(void)
{
    uint8_t states[20];
    uint32_t address = 0;
    unsigned count = manager_states_read(states, &address);
    ESP_LOGI("c3_sync_probe", "LLM raw activity table=%08" PRIx32 " count=%u state64:", address, count);
    if (count) ESP_LOG_BUFFER_HEX("c3_sync_probe", states, count);
#if C3_CIS_RE_CONTROLLER_POLL_PROBE
    /* Raw read-only observations, not an atomic quiescence receipt. State6 can
     * retain scan parameters after native scan EOF. Inspect low-level ownership
     * before assigning 'active radio' meaning to a nonzero logical state. */
    extern uint8_t *lld_scan_env;
    extern uint8_t sch_arb_env[],sch_prog_env[];
    if(internal_range((uintptr_t)sch_arb_env,20u) &&
       internal_range((uintptr_t)sch_prog_env,258u)) {
        uint32_t valid=0;
        for(unsigned i=0;i<16u;i++)if(*(volatile const uint8_t *)(sch_prog_env+i*16u+12u))valid|=1u<<i;
        ESP_LOGI("c3_sync_probe","handoff raw scan=%08" PRIxPTR
            " arb_head=%08" PRIx32 " active=%08" PRIx32 " secondary=%08" PRIx32
            " queue=%u/%u valid=%04" PRIx32,(uintptr_t)lld_scan_env,
            *(volatile const uint32_t *)(sch_arb_env+0u),
            *(volatile const uint32_t *)(sch_arb_env+8u),
            *(volatile const uint32_t *)(sch_arb_env+12u),
            *(volatile const uint8_t *)(sch_prog_env+256u),
            *(volatile const uint8_t *)(sch_prog_env+257u),valid);
    }
#endif
}

#if C3_CIS_RE_PERIODIC_CHAIN_RESERVE
void IRAM_ATTR c3_sync_probe_reserve_chain(uintptr_t candidate)
{
    int sync_id = active_sync_id();
    if(sync_id < 0 || candidate!=(uintptr_t)lld_sync_env[sync_id] || !candidate || (candidate&3u) ||
        !internal_range(candidate,101u) || lld_test_env ||
        !atomic_load_explicit(&sync_is_established,memory_order_acquire) ||
        *(volatile const uint8_t *)(candidate+85u)!=1u) return;
    for(unsigned i=0;i<10;i++) if(lld_con_env[i]) return;
    volatile uint32_t *duration=(volatile uint32_t *)(candidate+16u);
    /* Both arbiter and sync producer consume this same recovered duration. */
    if(*duration==2500u) { *duration=10000u; ++chain_reservations; }
}
#endif

#if C3_CIS_RE_PERIODIC_EVENT_TRACE
/* Source8 registration arg=NULL; wrapper consumes no arguments.
 * Observe only; leave hardware acknowledgements to native code. */
void IRAM_ATTR __wrap_r_rwbtdm_isr_wrapper_hack(void)
{
    unsigned n=8u;
    unsigned seq=atomic_load_explicit(&sync_program_count,memory_order_relaxed);
    int sync_id = active_sync_id();
    if(!lld_test_env && seq>=4u && seq<=6u && sync_id >= 0) {
        n=atomic_fetch_add_explicit(&bb_irq_count,1u,memory_order_relaxed);
        if(n<8u) {
            ble_irq_trace_t *t=&bb_irq_trace[n];
            aux_clock_read(&t->entry_coarse,&t->entry_fine);
            t->sequence=seq;
            t->status=*(volatile const uint32_t *)0x6001108cu;
            t->ble_status=*(volatile const uint32_t *)0x60031010u;
            t->indication=*(volatile const uint32_t *)0x600312d8u;
            uintptr_t mapper=r_plf_funcs_p ? r_plf_funcs_p[0xbcu/sizeof(uintptr_t)] : 0;
            if(mapper) {
                uintptr_t activity=map_offset(mapper,0x400u)+90u*(unsigned)sync_id;
                if(internal_range(activity,90u))
                    t->activity_raw70=*(volatile const uint16_t *)(activity+70u);
            }
        }
    }
    __real_r_rwbtdm_isr_wrapper_hack();
    if(n<8u) {
        aux_clock_read(&bb_irq_trace[n].exit_coarse,&bb_irq_trace[n].exit_fine);
        atomic_fetch_or_explicit(&bb_irq_ready,1u<<n,memory_order_release);
    }
}

void IRAM_ATTR __wrap_r_rwble_isr_hack(void)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    capture_bb_error();
#endif
    unsigned n=8u;
    unsigned seq=atomic_load_explicit(&sync_program_count,memory_order_relaxed);
    if(!lld_test_env && seq>=4u && seq<=6u && active_sync_id() >= 0) {
        n=atomic_fetch_add_explicit(&ble_irq_count,1u,memory_order_relaxed);
        if(n<8u) {
            ble_irq_trace_t *t=&ble_irq_trace[n];
            aux_clock_read(&t->entry_coarse,&t->entry_fine);
            t->sequence=seq;
            t->status=*(volatile const uint32_t *)0x60031010u;
            t->indication=*(volatile const uint32_t *)0x600312d8u;
        }
    }
    __real_r_rwble_isr_hack();
    if(n<8u) {
        aux_clock_read(&ble_irq_trace[n].exit_coarse,&ble_irq_trace[n].exit_fine);
        atomic_fetch_or_explicit(&ble_irq_ready,1u<<n,memory_order_release);
    }
}
#endif

unsigned IRAM_ATTR c3_sync_probe_end_entry(uintptr_t raw)
{
#if C3_CIS_RE_PERIODIC_EVENT_TRACE
    unsigned seq=atomic_load_explicit(&sync_program_count,memory_order_relaxed);
    if(!lld_test_env && seq>=4u && seq<=6u && active_sync_id() >= 0 && r_ip_funcs_p) {
        unsigned n=atomic_fetch_add_explicit(&scheduler_end_count,1u,memory_order_relaxed);
        if(n<4u) {
            scheduler_end_trace_t *t=&scheduler_end_trace[n];
            aux_clock_read(&t->entry_coarse,&t->entry_fine);
            t->raw=raw;t->sequence=seq;
            t->irq_status=*(volatile const uint32_t *)0x60031010u;
            t->irq_indication=*(volatile const uint32_t *)0x600312d8u;
            t->indication_mode=sdk_cfg_priv_opts[69];
            t->reset_target=r_ip_funcs_p[0x8fcu/4u];
            t->handler_target=r_ip_funcs_p[0x904u/4u];
            t->state_target=r_ip_funcs_p[0x900u/4u];
            return n;
        }
    }
#endif
    return 4u;
}
void IRAM_ATTR c3_sync_probe_end_exit(unsigned token)
{
#if C3_CIS_RE_PERIODIC_EVENT_TRACE
    if(token<4u) {
        scheduler_end_trace_t *t=&scheduler_end_trace[token];
        aux_clock_read(&t->exit_coarse,&t->exit_fine);
        atomic_fetch_or_explicit(&scheduler_end_ready,1u<<token,memory_order_release);
    }
#else
    (void)token;
#endif
}

/* Read-only first-eight capture; no callback logging or allocation. */
uintptr_t IRAM_ATTR __wrap_r_lld_sync_process_pkt_rx_pkt_check(uintptr_t raw, uintptr_t selector)
{
    unsigned n = PACKET_TRACE_COUNT;
    unsigned program_sequence=atomic_load_explicit(&sync_program_count,memory_order_relaxed);
    bool window=!C3_CIS_RE_PERIODIC_EVENT_TRACE ||
                (program_sequence>=4u && program_sequence<=6u);
    uintptr_t env = raw < (uintptr_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF
        ? ((volatile const uintptr_t *)lld_sync_env)[raw]
        : 0u;
    if (window && env != 0u && selector <= 1u && !(env & 3u) && internal_range(env,101u) &&
        internal_range((uintptr_t)p_lld_env,217u) && r_plf_funcs_p) {
        unsigned cursor = *(volatile const uint8_t *)(p_lld_env+216u);
        uintptr_t mapper = r_plf_funcs_p[188u/sizeof(uintptr_t)];
        if (cursor < 10u && mapper) {
            uintptr_t descriptor = map_offset(mapper,0x1000u)+20u*cursor;
            if (!(descriptor & 1u) && internal_range(descriptor,20u)) {
                n = atomic_fetch_add_explicit(&pkt_chain_count,1u,memory_order_relaxed);
                if (n < PACKET_TRACE_COUNT) {
                    pkt_chain_trace_t *t = &pkt_chain_trace[n];
                    t->caller = (uintptr_t)__builtin_return_address(0);
                    t->cursor=cursor; t->selector=selector;
                    t->program_sequence=program_sequence;
                    t->event=*(volatile const uint16_t *)(env+74u);
                    uintptr_t activity=map_offset(mapper,0x400u)+90u*(unsigned)raw;
                    if(internal_range(activity,90u)) {
                        t->channel=*(volatile const uint16_t *)(activity+22u);
                        t->activity_raw4=*(volatile const uint16_t *)(activity+4u);
                        t->activity_raw26=*(volatile const uint16_t *)(activity+26u);
                        t->activity_raw32=*(volatile const uint16_t *)(activity+32u);
                        t->activity_raw38=*(volatile const uint16_t *)(activity+38u);
                        t->activity_raw40=*(volatile const uint16_t *)(activity+40u);
                        t->activity_raw70=*(volatile const uint16_t *)(activity+70u);
                    }
                    t->before=*(volatile const uint16_t *)(env+98u);
                    /* Native stop reads mode; reset-try reads status. No writes. */
                    t->bb_mode=*(volatile const uint32_t *)0x60031000u;
                    t->bb_status=*(volatile const uint32_t *)0x60031060u;
                    t->irq_status=*(volatile const uint32_t *)0x60031010u;
                    t->irq_indication=*(volatile const uint32_t *)0x600312d8u;
                    aux_clock_read(&t->entry_coarse,&t->entry_fine);
                    for (unsigned i=0;i<10u;++i) t->words[i]=((volatile const uint16_t *)descriptor)[i];
                    unsigned phy=t->words[3]>>14;
                    t->correction_us=((volatile const uint16_t *)lld_exp_sync_pos_tab)[phy];
                    t->timing_valid=(t->words[5]&0xf000u)==0u && (t->words[6]&1023u)<625u;
                    unsigned wire=t->words[2]>>8;
                    unsigned omitted=(t->words[8]&63u)?2u:1u;
                    unsigned length=wire>=omitted?wire-omitted:0u;
                    if (length>16u) length=16u;
                    if (t->words[9] && length) {
                        uintptr_t buffer=map_offset(mapper,t->words[9]);
                        if (internal_range(buffer,length)) {
                            for(unsigned i=0;i<length;++i)t->prefix[i]=((volatile const uint8_t *)buffer)[i];
                            t->copied=length;
                            /* Qualified observed header: only AuxPtr flag, no
                             * preceding fields. ROM40021122 reads descriptor,
                             * constants and stores only destination+0..13.
                             * Keep aligned private output, never env+36. */
                            if(t->words[1]==0x1200u && t->timing_valid &&
                               (t->words[4] || t->words[5]) && length>=3u &&
                               (t->words[8]>>8)==0x10u &&
                               (t->words[8]&63u)>=4u) {
                                uint32_t aux=t->prefix[0]|((uint32_t)t->prefix[1]<<8)|
                                    ((uint32_t)t->prefix[2]<<16);
                                if((aux&63u)<37u && (aux>>21)<=2u &&
                                   ((aux>>8)&8191u)!=0u) {
                                    t->shadow_aux=aux;
                                    t->shadow_result=(uint8_t)__real_r_lld_calc_aux_rx(
                                        (uintptr_t)t->shadow_output,cursor,aux);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    uintptr_t result=__real_r_lld_sync_process_pkt_rx_pkt_check(raw,selector);
    if(n<PACKET_TRACE_COUNT && raw < (uintptr_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF &&
       ((volatile const uintptr_t *)lld_sync_env)[raw]==env) {
        pkt_chain_trace_t *t=&pkt_chain_trace[n];
        aux_clock_read(&t->exit_coarse,&t->exit_fine);
#if C3_CIS_RE_PERIODIC_END_PROBE
        /* One request only; retain native sync/chain policy and real EOF. */
        bool idle=true;
        for(unsigned i=0;i<10u;i++) if(lld_con_env[i]) idle=false;
        if(!periodic_end_requested && idle && !lld_test_env &&
           t->program_sequence==5u && t->shadow_result==1u &&
           (t->channel&0xffc0u)==0xc000u &&
           *(volatile const uint8_t *)(env+91u)==1u) {
            volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
            uint32_t before=*mode;
            if(!(before&0x04000000u)) {
                periodic_end_requested=true;
                t->request_before=before;
                aux_clock_read(&t->request_coarse,&t->request_fine);
                *mode=before|0x04000000u;
                t->request_after=*mode;
                t->end_requested=1u;
            }
        }
#endif
        t->after=*(volatile const uint16_t *)(env+98u);
        t->next_coarse=*(volatile const uint32_t *)(env+36u);
        t->next_fine=*(volatile const uint32_t *)(env+40u);
        atomic_fetch_or_explicit(&pkt_chain_ready,1u<<n,memory_order_release);
    }
    return result;
}

#if C3_CIS_RE_PERIODIC_EVENT_TRACE
uintptr_t IRAM_ATTR __wrap_r_lld_sync_frm_eof_isr(uintptr_t raw,uintptr_t callback_raw,uintptr_t raw2)
{
    unsigned seq=atomic_load_explicit(&sync_program_count,memory_order_relaxed);
    unsigned n=4u;
    uintptr_t env=raw<(uintptr_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF ? ((volatile const uintptr_t *)lld_sync_env)[raw] : 0u;
    if(seq>=4u && seq<=6u && internal_range(env,101u) && !(env&3u) && r_plf_funcs_p) {
        uintptr_t mapper=r_plf_funcs_p[188u/4u];
        uintptr_t record=mapper?map_offset(mapper,0x400u)+90u*(unsigned)raw:0u;
        if(internal_range(record,90u)) {
            n=atomic_fetch_add_explicit(&sync_end_count,1u,memory_order_relaxed);
            if(n<4u) {
                sync_end_trace_t *t=&sync_end_trace[n];
                t->caller=(uintptr_t)__builtin_return_address(0);
                t->callback_raw=callback_raw;t->sequence=seq;
                t->bb_mode=*(volatile const uint32_t *)0x60031000u;
                t->bb_status=*(volatile const uint32_t *)0x60031060u;
                aux_clock_read(&t->coarse,&t->fine);
                t->event=*(volatile const uint16_t *)(env+74u);
                t->channel=*(volatile const uint16_t *)(record+22u);
                t->status=*(volatile const uint16_t *)(record+24u);
                t->chain=*(volatile const uint8_t *)(env+99u);
            }
        }
    }
    uintptr_t result=__real_r_lld_sync_frm_eof_isr(raw,callback_raw,raw2);
    if(n<4u && raw<(uintptr_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF && ((volatile const uintptr_t *)lld_sync_env)[raw]==env) {
        sync_end_trace[n].after_event=*(volatile const uint16_t *)(env+74u);
        sync_end_trace[n].after_chain=*(volatile const uint8_t *)(env+99u);
        atomic_fetch_or_explicit(&sync_end_ready,1u<<n,memory_order_release);
    }
    return result;
}
#endif

uintptr_t IRAM_ATTR __wrap_r_lld_calc_aux_rx(uintptr_t destination,
                                            uintptr_t index, uintptr_t aux)
{
    unsigned n = 4u;
    int sync_id = active_sync_id();
    uintptr_t env = sync_id >= 0 ? ((volatile const uintptr_t *)lld_sync_env)[sync_id] : 0u;
    bool observe = !(env & 3u) && internal_range(env, 101u) &&
                   destination == env + 36u && index < 10u && aux <= 0xffffffu;
    if (observe) n = atomic_fetch_add_explicit(&aux_calc_count, 1u, memory_order_relaxed);
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    uintptr_t result = __real_r_lld_calc_aux_rx(destination, index, aux);
    if (n < 4u) {
        aux_calc_trace_t *t = &aux_calc_trace[n];
        t->caller = caller; t->destination = destination;
        t->index = index; t->aux = aux; t->result = result;
        if (result == 1u)
            for (unsigned i = 0; i < sizeof(t->output); ++i)
                t->output[i] = ((volatile const uint8_t *)destination)[i];
        atomic_fetch_or_explicit(&aux_calc_ready, 1u << n, memory_order_release);
    }
    return result;
}

uintptr_t IRAM_ATTR __wrap_r_lld_sync_trunc_ind(uintptr_t raw)
{
    unsigned n=atomic_fetch_add_explicit(&trunc_trace_count,1u,memory_order_relaxed);
    if(n<8u && raw<10u) {
        uintptr_t env=((volatile const uintptr_t *)lld_sync_env)[raw];
        if(!(env & 3u) && internal_range(env,101u)) {
            trunc_trace_t *t=&trunc_trace[n];
            t->caller=(uintptr_t)__builtin_return_address(0);
            t->env=env;t->activity=(uint32_t)raw;
            aux_clock_read(&t->coarse,&t->fine);
            t->packet_sequence=atomic_load_explicit(&pkt_chain_count,memory_order_relaxed);
            t->duration=*(volatile const uint32_t *)(env+16u);
            t->next_coarse=*(volatile const uint32_t *)(env+36u);
            t->next_fine=*(volatile const uint32_t *)(env+40u);
            t->total=*(volatile const uint16_t *)(env+82u);
            t->state91=*(volatile const uint8_t *)(env+91u);
            t->raw98=*(volatile const uint8_t *)(env+98u);
            t->raw99=*(volatile const uint8_t *)(env+99u);
            t->raw100=*(volatile const uint8_t *)(env+100u);
            t->activity24=0xffffu;
            if(r_plf_funcs_p) {
                uintptr_t mapper=r_plf_funcs_p[188u/sizeof(uintptr_t)];
                if(mapper) {
                    uintptr_t record=map_offset(mapper,0x400u)+90u*raw;
                    if(internal_range(record,90u))
                        t->activity24=*(volatile const uint16_t *)(record+24u);
                }
            }
            atomic_fetch_or_explicit(&trunc_trace_ready,1u<<n,memory_order_release);
        }
    }
    return __real_r_lld_sync_trunc_ind(raw);
}

/* Diagnostic drain task only. The tested one-sync configuration uses activity
 * one. These are raw halfword observations, not a controller declaration. */
static void capture_activity_record_task(void)
{
    bool established = atomic_load_explicit(&sync_is_established,
                                             memory_order_acquire);
    if (!established) {
        activity_was_established = false;
        activity_sample_count = 0;
        return;
    }
    if (!activity_was_established) {
        activity_was_established = true;
        activity_sample_count = 0;
        atomic_store_explicit(&activity_record_logged, false,
                              memory_order_relaxed);
    }
    if (r_plf_funcs_p == NULL)
        return;
    uintptr_t mapper = r_plf_funcs_p[0xbcu / sizeof(uintptr_t)];
    if (mapper == 0)
        return;
    int sync_id = active_sync_id();
    if (sync_id < 0)
        return;
    uintptr_t record = map_offset(mapper, 0x400u) + 90u * (unsigned)sync_id;
    if (!internal_range(record, 90u))
        return;
    if (!atomic_load_explicit(&activity_record_logged, memory_order_relaxed)) {
        static const uint8_t offsets[7] = {12, 14, 16, 18, 22, 34, 80};
        uint16_t raw[7];
        for (unsigned i = 0; i < 7; ++i)
            raw[i] = *(volatile const uint16_t *)(record + offsets[i]);
        atomic_store_explicit(&activity_record_logged, true,
                              memory_order_release);
        ESP_LOGI("c3_sync_probe", "activity%d record=%08" PRIxPTR
                 " raw12=%04x raw14=%04x raw16=%04x raw18=%04x"
                 " raw22=%04x raw34=%04x raw80=%04x",
                 sync_id, record, raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6]);
    }
    if (activity_sample_count < 8) {
        activity_sequence[activity_sample_count][0] =
            *(volatile const uint16_t *)(record + 22u);
        activity_sequence[activity_sample_count][1] =
            *(volatile const uint16_t *)(record + 80u);
        ++activity_sample_count;
        if (activity_sample_count == 8) {
            ESP_LOGI("c3_sync_probe", "activity%d raw22/raw80 sequence:"
                     " %04x/%04x %04x/%04x %04x/%04x %04x/%04x"
                     " %04x/%04x %04x/%04x %04x/%04x %04x/%04x",
                     sync_id,
                     activity_sequence[0][0], activity_sequence[0][1],
                     activity_sequence[1][0], activity_sequence[1][1],
                     activity_sequence[2][0], activity_sequence[2][1],
                     activity_sequence[3][0], activity_sequence[3][1],
                     activity_sequence[4][0], activity_sequence[4][1],
                     activity_sequence[5][0], activity_sequence[5][1],
                     activity_sequence[6][0], activity_sequence[6][1],
                     activity_sequence[7][0], activity_sequence[7][1]);
        }
    }
}
#else
void c3_sync_probe_log_manager_states(void) {}
unsigned IRAM_ATTR c3_sync_probe_end_entry(uintptr_t raw) { (void)raw; return 4u; }
void IRAM_ATTR c3_sync_probe_end_exit(unsigned token) { (void)token; }
#endif

static void IRAM_ATTR capture_periodic_descriptor(unsigned act_id)
{
    if (act_id >= (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF) return;
    unsigned head = atomic_load_explicit(&snapshot_head, memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&snapshot_tail,memory_order_acquire);
    if (head-tail>=SNAPSHOTS) {
        atomic_store_explicit(&snapshot_dropped,atomic_load_explicit(&snapshot_dropped,memory_order_relaxed)+1u,memory_order_relaxed);
        return;
    }
    atomic_store_explicit(&snapshot_stage, 1, memory_order_relaxed);
    uintptr_t env = (uintptr_t)p_lld_env;
    if (!internal_range(env, 258) || r_plf_funcs_p == NULL) return;
    uint8_t cursor = *(volatile uint8_t *)(env + 216u);
    uintptr_t mapper = r_plf_funcs_p[0xbcu / sizeof(uintptr_t)];
    if (cursor >= 10 || mapper == 0) return;
    uintptr_t descriptor = map_offset(mapper, 0x1000u) + cursor * 20u;
    if (!internal_range(descriptor, 20)) return;
    atomic_store_explicit(&snapshot_stage, 2, memory_order_relaxed);
    snapshot_t *sample = &snapshots[head&(SNAPSHOTS-1u)];
    /* Ring reuse cannot inherit validity or payload length from an old packet. */
    sample->copied=0; sample->timing_valid=0; sample->chain_observed=0;
    sample->buffer=0; sample->native_phy=255u;
    sample->timing_correction_us=0; sample->extra_correction_us=0;
    sample->cursor = cursor;
    uintptr_t sync_env = ((volatile const uintptr_t *)lld_sync_env)[act_id];
    if (!(sync_env & 3u) && internal_range(sync_env, 101)) {
        /* Existing RX-check seam runs before the caller parses AuxPtr.
         * Raw offsets corroborated by ROM calculator/scheduler/EOF reads. */
        sample->raw98_before = *(volatile const uint8_t *)(sync_env + 98u);
        sample->raw99_before = *(volatile const uint8_t *)(sync_env + 99u);
        sample->raw100_before = *(volatile const uint8_t *)(sync_env + 100u);
        uintptr_t activity = map_offset(mapper, 0x400u) + 90u * act_id;
        if (!(activity & 1u) && internal_range(activity, 90u)) {
            sample->activity_control = *(volatile const uint16_t *)activity;
            sample->activity_channel = *(volatile const uint16_t *)(activity + 22u);
            sample->activity_status = *(volatile const uint16_t *)(activity + 24u);
            sample->chain_observed = 1u;
        }

        unsigned phy = *(volatile const uint8_t *)(sync_env + 88u);
        if (phy < 4u) {
            sample->native_phy = phy;
            sample->timing_correction_us =
                ((volatile const uint16_t *)lld_exp_sync_pos_tab)[phy];
            sample->extra_correction_us = 0;
            if ((sdk_cfg_priv_opts[60] & 4u) && phy >= 2u)
                sample->extra_correction_us =
                    *(volatile const uint16_t *)(sdk_cfg_priv_opts + 62u);
            sample->timing_valid = 1;
        }
    }
    sample->descriptor = descriptor;
    for (unsigned i = 0; i < 10; ++i)
        sample->words[i] = ((volatile const uint16_t *)descriptor)[i];
    sample->wire_length = (uint8_t)(sample->words[2] >> 8);
    /* Native periodic consumers read ExtHdrLen/flags from descriptor +16.
     * The mapped buffer omits those wire octets (one if ExtHdrLen is zero). */
    unsigned omitted = (sample->words[8] & 0x3fu) ? 2u : 1u;
    sample->length = sample->wire_length >= omitted ?
                     sample->wire_length - omitted : 0;
    uint16_t raw = sample->words[9];
    if (raw != 0) {
        uintptr_t buffer = map_offset(mapper, raw);
        sample->buffer = buffer;
        /* Borrow only bounded prefix; long AdvData must not suppress the
         * extended header/ACAD snapshot. Stock mapped RX pool supports these
         * existing <=64byte reads. Task parser uses copied length, never full
         * wire length, when validating the complete extended header. */
        unsigned copy_length = sample->length < SNAPSHOT_BYTES ?
                               sample->length : SNAPSHOT_BYTES;
        if (copy_length && internal_range(buffer, copy_length)) {
            for (unsigned i = 0; i < copy_length; ++i)
                sample->payload[i] = ((volatile const uint8_t *)buffer)[i];
            sample->copied = (uint8_t)copy_length;
        }
    }
    atomic_store_explicit(&snapshot_head, head + 1, memory_order_release);
}

#if !C3_CIS_RE_LEAN_BUILD
static void IRAM_ATTR publish(unsigned source, uint32_t selector, uint32_t result)
{
    ring_t *ring = &rings[source];
    unsigned head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&ring->tail, memory_order_acquire);
    if (head - tail == DEPTH) {
        atomic_fetch_add_explicit(&ring->dropped, 1, memory_order_relaxed);
        return;
    }
    ring->records[head & (DEPTH - 1)] = (record_t){selector, result};
    atomic_store_explicit(&ring->head, head + 1, memory_order_release);
}

uintptr_t IRAM_ATTR __wrap_r_sch_prog_push(uintptr_t descriptor_raw)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    if (lld_test_env != NULL) return c3_rx_param_program_push(descriptor_raw);
#endif
    /* Only +0 callback word is observed here. Confirmed stock producers use
     * aligned RAM descriptors; invalid pointers are forwarded untouched. */
    uint32_t callback = 0;
    if (descriptor_raw >= 0x3fc80000u && descriptor_raw <= 0x3fcdfffcu &&
        (descriptor_raw & 3u) == 0) {
        callback = *(const volatile uint32_t *)descriptor_raw;
    }
    if (atomic_load_explicit(&sync_program_count,memory_order_relaxed)<8u &&
        internal_range(descriptor_raw,32u) && !(descriptor_raw&3u) &&
        r_ip_funcs_p && r_plf_funcs_p && callback==r_ip_funcs_p[0x148u/4u] &&
        atomic_load_explicit(&sync_is_established,memory_order_acquire)) {
        uint8_t act_id=*(volatile const uint8_t *)(descriptor_raw+24u);
        uintptr_t env=(act_id<(uint8_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF)?lld_sync_env[act_id]:0u;
        uintptr_t mapper=r_plf_funcs_p[0xbcu/4u];
        if (mapper && internal_range(env,101u) && !(env&3u) &&
            *(volatile const uint8_t *)(env+85u)==1u) {
            uintptr_t record=map_offset(mapper,0x400u)+90u*(unsigned)act_id;
            if (internal_range(record,90u) && !(record&1u)) {
                unsigned n=atomic_fetch_add_explicit(&sync_program_count,1u,memory_order_relaxed);
                if (n<8u) {
                    sync_program_trace_t *t=&sync_program_trace[n];
                    t->coarse=*(volatile const uint32_t *)(descriptor_raw+4u);
                    t->fine=*(volatile const uint32_t *)(descriptor_raw+8u);
                    t->duration=*(volatile const uint32_t *)(descriptor_raw+12u);
                    t->control=*(volatile const uint16_t *)record;
                    t->channel_before=*(volatile const uint16_t *)(record+22u);
                    t->status=*(volatile const uint16_t *)(record+24u);
                    t->event=*(volatile const uint16_t *)(record+80u);
                    t->state99=*(volatile const uint8_t *)(env+99u);
                    t->raw4=*(volatile const uint16_t *)(record+4u);
                    t->raw26=*(volatile const uint16_t *)(record+26u);
                    t->raw32=*(volatile const uint16_t *)(record+32u);
                    t->raw38=*(volatile const uint16_t *)(record+38u);
                    t->raw40=*(volatile const uint16_t *)(record+40u);
                    t->raw70=*(volatile const uint16_t *)(record+70u);
                    t->access_address=*(volatile const uint16_t *)(record+12u)|
                        ((uint32_t)*(volatile const uint16_t *)(record+14u)<<16);
                    uint8_t map[5];
                    for(unsigned i=0;i<5u;i++) map[i]=*(volatile const uint8_t *)(record+34u+i);
                    map[4]&=31u;
                    c3_bis_channel_t channel_state;
                    t->prediction_valid=c3_bis_channel_event(&channel_state,map,
                        t->access_address,t->event,&t->predicted_channel);
#if C3_CIS_RE_PERIODIC_CHANNEL_BIT_PROBE
                    /* One change per boot, only on the fifth normal event.
                     * Native insert rewrites +22 on the following event.
                     * No MMIO poke, status-bit clear or software reinsertion. */
                    bool idle=true;
                    for (unsigned i=0;i<10u;i++) if (lld_con_env[i]) idle=false;
                    if (n==4u && idle && !lld_test_env && t->state99==0u &&
                        (t->channel_before&0xffc0u)==0xc000u) {
#if C3_CIS_RE_PERIODIC_EXPLICIT_CHANNEL_PROBE
                        if(t->prediction_valid) {
                            *(volatile uint16_t *)(record+22u)=0x4000u|t->predicted_channel;
                            t->changed=1u;
                        }
#else
                        *(volatile uint16_t *)(record+22u)=t->channel_before&
                            (uint16_t)~(1u<<C3_CIS_RE_PERIODIC_CHANNEL_CLEAR_BIT);
                        t->changed=1u;
#endif
                    }
#endif
                    t->channel_after=*(volatile const uint16_t *)(record+22u);
                    atomic_fetch_or_explicit(&sync_program_ready,1u<<n,memory_order_release);
                }
            }
        }
    }
    uintptr_t result;
#if C3_CIS_RE_RT_SCHED
    if (c3_rt_sched_state()->active) {
        result = c3_rt_sched_prog_push((void *)descriptor_raw) ? 0u : UINTPTR_MAX;
    } else
#endif
    {
        result = __real_r_sch_prog_push(descriptor_raw);
    }
    publish(0, callback, (uint32_t)result);
    return result;
}
#endif

uintptr_t IRAM_ATTR __wrap_r_lld_rxdesc_check_hack(uintptr_t activity_raw)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && !C3_CIS_RE_LEAN_BUILD
    if (lld_test_env != NULL) return c3_dtm_probe_rx_check(activity_raw);
#endif
#if C3_CIS_RE_RX_RING_PROBE && !C3_CIS_RE_LEAN_BUILD
    c3_rx_ring_sample_t ring_before=c3_rx_ring_probe_sample();
#endif
    uintptr_t result = __real_r_lld_rxdesc_check_hack(activity_raw);
#if C3_CIS_RE_RX_RING_PROBE && !C3_CIS_RE_LEAN_BUILD
    c3_rx_ring_probe_record(0u,activity_raw,result,ring_before);
#if C3_CIS_RE_RX_RING_RECHECK
    c3_rx_ring_probe_recheck(activity_raw,result);
#endif
#endif
#if !C3_CIS_RE_LEAN_BUILD
    publish(1, (uint32_t)activity_raw, (uint32_t)result);
#endif
    if (result != 0 && activity_raw < (uintptr_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF &&
        ((volatile const uintptr_t *)lld_sync_env)[activity_raw] != 0u &&
        atomic_load_explicit(&sync_is_established, memory_order_acquire))
        capture_periodic_descriptor((unsigned)activity_raw);
    return result;
}

/* Sole acquisition-task consumer. Publish captured timing before verbose
 * trace output so normal logging cannot delay the next handoff refresh.
 * Keep each slot owned until parsing and its bounded diagnostics finish. */
static void drain_snapshots_task(void)
{
    unsigned tail = atomic_load_explicit(&snapshot_tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&snapshot_head, memory_order_acquire);
    while (tail != head) {
        const snapshot_t *sample = &snapshots[tail&(SNAPSHOTS-1u)];
        if(tail<1u) ESP_LOGI("c3_sync_probe", "descriptor[%u] cursor=%u ptr=%08" PRIx32
                 " buffer=%08" PRIx32 " length=%u status=%04x rawbuf=%04x copied=%u",
                 tail, sample->cursor, sample->descriptor, sample->buffer,
                 sample->length, sample->words[1], sample->words[9], sample->copied);
        if (sample->chain_observed)
            if(tail<1u) ESP_LOGI("c3_sync_probe", "aux preparse[%u] bit9=%u state=%u/%u/%u control=%04x channel=%04x activity24=%04x",
                     tail, (sample->words[1] >> 9) & 1u,
                     sample->raw98_before, sample->raw99_before, sample->raw100_before,
                     sample->activity_control, sample->activity_channel, sample->activity_status);
        if(tail<1u) ESP_LOG_BUFFER_HEX_LEVEL("c3_sync_probe", sample->words,
                                 sizeof(sample->words), ESP_LOG_INFO);
        if (sample->copied)
            if(tail<1u) ESP_LOG_BUFFER_HEX_LEVEL("c3_sync_probe", sample->payload,
                                     sample->copied, ESP_LOG_INFO);
        if (sample->copied) {
            unsigned extlen = sample->words[8] & 0x3fu;
            unsigned flags = sample->words[8] >> 8;
            static const uint8_t widths[7] = {6, 6, 1, 2, 3, 18, 1};
            unsigned offset = 0;
            for (unsigned bit = 0; bit < 7; ++bit)
                if (flags & (1u << bit)) offset += widths[bit];
            if (extlen > 0 && extlen - 1 >= offset &&
                extlen - 1 <= sample->copied) {
                unsigned end = extlen - 1;
                if(tail<1u) ESP_LOGI("c3_sync_probe", "ACAD offset=%u length=%u flags=%02x wire=%u",
                         offset, end - offset, flags, sample->wire_length);
                while (offset < end) {
                    unsigned adlen = sample->payload[offset++];
                    if (adlen == 0) break;
                    if (adlen > end - offset) {
                        if(tail<1u) ESP_LOGW("c3_sync_probe", "truncated ACAD AD structure");
                        break;
                    }
                    if (sample->payload[offset] == 0x2c) {
                        c3_biginfo_t info;
                        c3_biginfo_security_t sec = {0};
                        c3_biginfo_result_t rc = c3_biginfo_security_decode(
                            sample->payload + offset + 1, adlen - 1, &info, &sec);
                        if(tail<1u) ESP_LOGI("c3_sync_probe", "BIGInfo decode=%u bytes=%u enc=%u", rc, adlen - 1, (unsigned)sec.encrypted);
                        if (rc == C3_BIGINFO_OK) {
                            uint32_t aa, crc;
                            c3_biginfo_radio_parameters(info.seed_access_address,
                                info.base_crc_init, 1, &aa, &crc);
                            if(!atomic_load_explicit(&bis_candidate_ready,memory_order_acquire)) {
                                const char *pack="1bis";
                                if (info.num_bis >= 2u && info.nse > 1u) {
                                    pack = ((uint64_t)info.bis_spacing_us >= (uint64_t)info.nse * info.sub_interval_us)
                                        ? "seq" : "ilv";
                                }
                                ESP_LOGI("c3_sync_probe", "BIGInfo BIS=%u ISO=%u NSE=%u BN=%u PHY=%u"
                                     " sub_us=%" PRIu32 " bis_sp_us=%" PRIu32 " pack=%s"
                                     " offset=%u units=%u AA=%08" PRIx32 " CRC=%06" PRIx32,
                                     info.num_bis, info.iso_interval, info.nse, info.bn,
                                     info.phy, info.sub_interval_us, info.bis_spacing_us, pack,
                                     info.offset, info.offset_units, aa, crc);
                            }
                            if(!atomic_load_explicit(&bis_candidate_ready,memory_order_acquire)) ESP_LOGI("c3_sync_probe","BIGInfo channel_map=%02x%02x%02x%02x%02x payload_count=%" PRIu64,
                                info.channel_map[0],info.channel_map[1],info.channel_map[2],
                                info.channel_map[3],info.channel_map[4],info.payload_count);
                            if (info.bn != 0) {
                                c3_bis_channel_t channels;
                                uint8_t ch[3];
                                uint16_t event = (uint16_t)(info.payload_count / info.bn);
                                if (c3_bis_channel_event(&channels, info.channel_map, aa, event, &ch[0]) &&
                                    c3_bis_channel_next(&channels, &ch[1]) &&
                                    c3_bis_channel_next(&channels, &ch[2]))
                                    if(tail<1u) ESP_LOGI("c3_sync_probe", "BIS1 candidate event=%u channels=%u/%u/%u payload_count=%" PRIu64,
                                             event, ch[0], ch[1], ch[2], info.payload_count);
                            }
                            /* Conservative raw descriptor guard: no inferred
                             * CRC/MIC labels. Reject nonzero low status nibble
                             * and malformed recovered clock fields. */
                            if (sample->timing_valid && !(sample->words[1]&15u) &&
                                !(sample->words[5]&0xf000u) && (sample->words[6]&1023u)<625u) {
                                uint32_t coarse = ((uint32_t)sample->words[5] << 16) |
                                                  sample->words[4];
                                int32_t fine = 624 - (sample->words[6] & 0x3ffu) -
                                    2 * (int32_t)(sample->timing_correction_us + sample->extra_correction_us);
                                while (fine < 0) { fine += 625; coarse = (coarse - 1) & 0x0fffffffu; }
                                uint64_t stamp = (uint64_t)coarse * 625 + fine;
                                /* Full clock wraps in HUS, not in coarse ticks. */
                                c3_bis_plan_t plan;
                                bool planned = c3_bis_plan_build(&info, stamp, &plan);
                                if (planned) {
                                    bool published=false;
                                    /* Logger and main task only; never lock from controller callbacks. */
                                    portENTER_CRITICAL(&bis_candidate_mux);
                                    bool have=atomic_load_explicit(&bis_candidate_ready,memory_order_relaxed);
                                    bool same=have && c3_biginfo_same_transport(&bis_candidate_info,&info);
                                    if(!have || !same || c3_biginfo_not_older(&bis_candidate_info,&info)) {
                                        bis_candidate_info=info;
                                        bis_candidate_plan=plan;
                                        bis_candidate_security=sec;
                                        atomic_store_explicit(&bis_candidate_ready,true,memory_order_release);
                                        published=true;
                                    }
                                    portEXIT_CRITICAL(&bis_candidate_mux);
                                    /* Bounded normal-task evidence; no additional
                                     * controller reads or callback work. */
                                    if(tail<8u) ESP_LOGI("c3_sync_probe",
                                        "BIG anchor snapshot=%u published=%u payload_count=%" PRIu64
                                        " rx_hus=%" PRIu64 " anchor_hus=%" PRIu64
                                        " offset=%u units=%u status=%04x correction_us=%u+%u",
                                        tail,published,info.payload_count,stamp,plan.anchor_hus,
                                        info.offset,info.offset_units,sample->words[1],
                                        sample->timing_correction_us,sample->extra_correction_us);
                                }
                                uint64_t anchor = planned ? plan.anchor_hus : 0;
                                if(tail<1u) ESP_LOGI("c3_sync_probe", "stock-corrected RX=(%" PRIu32 ",%" PRId32 ")"
                                         " phy_raw=%u correction_us=%u+%u candidate_BIG=(%" PRIu64 ",%" PRIu64 ")",
                                         coarse, fine, sample->native_phy, sample->timing_correction_us,
                                         sample->extra_correction_us, anchor / 625, anchor % 625);
                                if(tail<1u) ESP_LOGI("c3_sync_probe", "bounded BIS plan accepted=%u count=%u sub_interval_us=%" PRIu32,
                                         planned, planned ? plan.count : 0, info.sub_interval_us);
                                c3_big_control_plan_t control;
                                if (planned && c3_big_control_plan(&info, plan.anchor_hus,
                                        plan.event_counter, &control)) {
                                    if(tail<1u) ESP_LOGI("c3_sync_probe", "logical BIG control offset_us=%" PRIu32
                                        " start=(%" PRIu64 ",%" PRIu64 ") channel=%u AA=%08" PRIx32
                                        " CRC=%06" PRIx32 " bis_spacing_us=%" PRIu32,
                                        control.offset_us, control.start_hus / 625,
                                        control.start_hus % 625, control.channel,
                                        control.access_address, control.crc_init, info.bis_spacing_us);
                                }
                            }
                        }
                    }
                    offset += adlen;
                }
            }
        }
        ++tail;
        atomic_store_explicit(&snapshot_tail,tail,memory_order_release);
    }
    atomic_store_explicit(&snapshot_tail, tail, memory_order_release);
}

#if C3_CIS_RE_CONTROLLER_POLL_PROBE
#include "c3_controller_poll_probe.h"
#endif
#if C3_CIS_RE_ET_QUEUE_OBSERVE && !C3_CIS_RE_LEAN_BUILD
/* Task-only, bounded diagnostic; raw values are not an abort permission. */
static void et_queue_observe(void)
{
    static unsigned samples;
    static int64_t next;
    int64_t now=esp_timer_get_time();
    if(samples>=32u || now<next)return;
    next=now+137000;
    extern uint8_t sch_prog_env[];
    if(!r_plf_funcs_p || !r_plf_funcs_p[47])return;
    uintptr_t base=map_offset(r_plf_funcs_p[47],0);
    if(!internal_range(base,256u))return;
    uint32_t states[2]={0},raw2=0,raw1=0,head=0,ref2=0,callback=0,token=0,valid=0;
    UBaseType_t level=portSET_INTERRUPT_MASK_FROM_ISR();
    unsigned consumer=*(volatile uint8_t *)(sch_prog_env+256u);
    unsigned producer=*(volatile uint8_t *)(sch_prog_env+257u);
    unsigned count=*(volatile uint8_t *)(sch_prog_env+258u);
    if(count<2u || count>16u || consumer>=16u || producer>=16u) {
        portCLEAR_INTERRUPT_MASK_FROM_ISR(level);return;
    }
    for(unsigned j=0;j<16u;++j) {
        unsigned state=(*(volatile uint16_t *)(base+16u*j)>>3)&7u;
        states[j/8u]|=state<<(4u*(j%8u));
        if(state==1u)raw1|=1u<<j;
        if(state==2u){raw2|=1u<<j;ref2=*(volatile uint16_t *)(base+16u*j+8u);}
        if(*(volatile uint8_t *)(sch_prog_env+16u*j+12u))valid|=1u<<j;
    }
    head=*(volatile uint16_t *)(base+16u*consumer)|
        ((uint32_t)*(volatile uint16_t *)(base+16u*consumer+8u)<<16);
    callback=*(volatile uint32_t *)(sch_prog_env+16u*consumer+4u);
    token=*(volatile uint32_t *)(sch_prog_env+16u*consumer+8u);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(level);
    ESP_LOGI("c3_et_queue","n=%u esp_us=%" PRId64 " q=%u/%u/%u valid=%04" PRIx32
        " states=%08" PRIx32 "/%08" PRIx32 " raw1=%04" PRIx32 " raw2=%04" PRIx32
        " head=%08" PRIx32 " ref2=%04" PRIx32 " callback=%08" PRIx32 " token=%08" PRIx32,
        samples++,now,consumer,producer,count,valid,states[0],states[1],raw1,raw2,head,ref2,callback,token);
}
#endif
void c3_sync_probe_drain(void)
{
#if C3_CIS_RE_ET_QUEUE_OBSERVE && !C3_CIS_RE_LEAN_BUILD
    et_queue_observe();
#endif
#if C3_CIS_RE_CONTROLLER_POLL_PROBE
    c3_controller_poll_probe_drain();
#endif
    drain_snapshots_task();
#if !C3_CIS_RE_LEAN_BUILD
#if C3_CIS_RE_PERIODIC_EVENT_TRACE && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    if (bb_error_snapshot[0] == BB_ERROR_SNAPSHOT_MAGIC) {
        uint32_t words[BB_ERROR_WORDS], check = BB_ERROR_SNAPSHOT_MAGIC;
        for (unsigned i = 0; i < BB_ERROR_WORDS; ++i) words[i] = bb_error_snapshot[i];
        for (unsigned i = 1; i < BB_ERROR_CHECKSUM; ++i) check ^= words[i];
        bb_error_snapshot[0] = 0;
        if (check == words[BB_ERROR_CHECKSUM]) {
            ESP_LOGI("c3_sync_probe", "retained BB error irq=%08" PRIx32
                     " status=%08" PRIx32 " mode=%08" PRIx32 " indication=%08" PRIx32
                     " object=%08" PRIx32 " state=%" PRIu32 " active=%08" PRIx32
                     " queue=%06" PRIx32,
                     words[1], words[2], words[3], words[4], words[5], words[6], words[7], words[8]);
            ESP_LOGI("c3_sync_probe","retained programmer indices=%06" PRIx32 "->%06" PRIx32,
                words[8],words[BB_ERROR_QUEUE_AFTER]);
            for (unsigned i = 0; i < BB_ERROR_QUEUE_ENTRIES; ++i) {
                unsigned word = BB_ERROR_QUEUE_FIRST + i * BB_ERROR_QUEUE_ENTRY_WORDS;
                ESP_LOGI("c3_sync_probe","retained programmer entry=%u raw=%08" PRIx32
                    "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32 " matched_token=%08" PRIx32,
                    i,words[word],words[word+1u],words[word+2u],words[word+3u],words[word+4u]);
            }
            ESP_LOGI("c3_sync_probe","retained programmer EMI=%08" PRIx32 "->%08" PRIx32,
                words[BB_ERROR_EM_BEFORE],words[BB_ERROR_EM_AFTER]);
            for (unsigned i = 0; i < BB_ERROR_QUEUE_ENTRIES; ++i) {
                unsigned word = BB_ERROR_EM_FIRST + i * BB_ERROR_EM_WORDS_PER_ENTRY;
                ESP_LOGI("c3_sync_probe","retained programmer hardware=%u raw=%08" PRIx32
                    "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32,
                    i,words[word],words[word+1u],words[word+2u],words[word+3u]);
            }
            ESP_LOGI("c3_sync_probe","retained programmer states=%08" PRIx32 "/%08" PRIx32
                "->%08" PRIx32 "/%08" PRIx32 " indication=%08" PRIx32 "->%08" PRIx32,
                words[BB_ERROR_STATES_BEFORE],words[BB_ERROR_STATES_BEFORE+1u],
                words[BB_ERROR_STATES_AFTER],words[BB_ERROR_STATES_AFTER+1u],
                words[4],words[BB_ERROR_INDICATION_AFTER]);
            if(words[68]==0xc3b15001u) {
                ESP_LOGI("c3_sync_probe","retained single expected_object=%08" PRIx32 " callback=%08" PRIx32 " token=%08" PRIx32 " flags=%02" PRIx32 " active=%08" PRIx32,
                    words[69],words[70],words[71],words[72],words[73]);
                ESP_LOGI("c3_sync_probe","retained single queue=%06" PRIx32 " callback=%08" PRIx32 " token=%08" PRIx32 " valid=%" PRIu32,
                    words[74],words[75],words[76],words[77]);
                ESP_LOGI("c3_sync_probe","retained single deadline=%" PRIu32 "/%" PRIu32 " last=%" PRIu32 ",%" PRIu32 " ownership=%02" PRIx32,
                    words[78],words[79],words[80],words[81],words[82]);
                ESP_LOGI("c3_sync_probe","retained single frame status=%" PRIu32 " token=%08" PRIx32 " time=%" PRIu32 ",%" PRIu32 " anchor=%" PRIu32 ",%" PRIu32 " remove=%" PRIu32 " packets=%" PRIu32 "/%" PRIu32,
                    words[83],words[84],words[85],words[86],words[87],words[88],words[89],words[90],words[91]);
            } else if(words[68]==0xc3b15002u) {
                ESP_LOGI("c3_sync_probe","retained rx obj=%08" PRIx32 " tok=%08" PRIx32 " flags=%08" PRIx32 " alarms/stops/frames/st=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
                    words[69],words[70],words[71],words[72],words[73],words[74],words[75]);
                ESP_LOGI("c3_sync_probe","retained rx stop_ref=%" PRIu32 " arb=%08" PRIx32 " exp=%08" PRIx32 " q=%06" PRIx32 " rmt_def=%08" PRIx32 " chain_def=%08" PRIx32 " rmt_st=%08" PRIx32 " rmt_dl=%" PRIu32,
                    words[76],words[77],words[78],words[79],words[80],words[81],words[82],words[83]);
                ESP_LOGI("c3_sync_probe","retained rt ins/rem/st/can=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 " push/end/skip/flt=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%08" PRIx32,
                    words[84],words[85],words[86],words[87],words[88],words[89],words[90],words[91]);
            }
            ESP_LOGI("c3_sync_probe", "retained owner cancel=%" PRIu32 " bad=%" PRIu32
                     " queue_job=%" PRIu32 " queue_other=%" PRIu32 " other_callback=%08" PRIx32,
                     words[20], words[21], words[22], words[23], words[24]);
            ESP_LOGI("c3_sync_probe", "retained RX cursor=%" PRIu32, words[25]);
            for (unsigned i = 0; i < 10u; ++i)
                ESP_LOGI("c3_sync_probe", "retained RX%u status_header=%08" PRIx32
                         " activity_buffer=%08" PRIx32, i, words[26u+i], words[36u+i]);
            ESP_LOGI("c3_sync_probe", "retained RX before_indices=%06" PRIx32, words[56]);
            for (unsigned i = 0; i < 5u; ++i)
                ESP_LOGI("c3_sync_probe", "retained RX ready_pair%u before=%08" PRIx32
                         " fault=%08" PRIx32 " before_status=%08" PRIx32,
                         i, words[51u+i], words[46u+i], words[57u+i]);
            ESP_LOGI("c3_sync_probe", "retained job token=%" PRIu32 " state=%" PRIu32
                     " rx=%" PRIu32 " claimed=%" PRIu32 " retired=%" PRIu32 " bad=%" PRIu32,
                     words[62], words[63], words[64], words[65], words[66], words[67]);
            ESP_LOGI("c3_sync_probe", "retained end request valid=%" PRIu32
                     " event=%" PRIu32 " time=%" PRIu32 ",%" PRIu32
                     " before=%08" PRIx32 " error_before=%08" PRIx32
                     " object_time=%" PRIu32 ",%" PRIu32 " flags=%04" PRIx32
                     " callback_time=%" PRIu32 ",%" PRIu32,
                     words[9], words[10], words[11], words[12], words[13], words[14],
                     words[15], words[16], words[17], words[18], words[19]);
        }
    }
#endif
    unsigned program_ready=atomic_load_explicit(&sync_program_ready,memory_order_acquire);
    while(sync_program_logged<8u && (program_ready&(1u<<sync_program_logged))) {
        const sync_program_trace_t *t=&sync_program_trace[sync_program_logged++];
        ESP_LOGI("c3_sync_probe","sync program seq=%u clock=%" PRIu32 ",%" PRIu32
                 " duration=%" PRIu32 " control=%04x channel=%04x->%04x status=%04x event=%u chain=%u changed=%u",
                 sync_program_logged,t->coarse,t->fine,t->duration,t->control,
                 t->channel_before,t->channel_after,t->status,t->event,t->state99,t->changed);
        ESP_LOGI("c3_sync_probe","sync channel seq=%u aa=%08" PRIx32 " predicted=%u valid=%u",
                 sync_program_logged,t->access_address,t->predicted_channel,t->prediction_valid);
        ESP_LOGI("c3_sync_probe","sync fields seq=%u raw4=%04x raw26=%04x raw32=%04x raw38=%04x raw40=%04x raw70=%04x",
                 sync_program_logged,t->raw4,t->raw26,t->raw32,t->raw38,t->raw40,t->raw70);
    }
    unsigned pkt_ready=atomic_load_explicit(&pkt_chain_ready,memory_order_acquire);
    while(pkt_chain_logged<PACKET_TRACE_COUNT && (pkt_ready&(1u<<pkt_chain_logged))) {
        const pkt_chain_trace_t *t=&pkt_chain_trace[pkt_chain_logged++];
        ESP_LOGI("c3_sync_probe","pkt chain caller=%08" PRIxPTR " cursor=%u selector=%u status=%04x ext=%04x state=%04x->%04x next=%" PRIu32 ",%" PRIu32,
                 t->caller,t->cursor,t->selector,t->words[1],t->words[8],t->before,t->after,t->next_coarse,t->next_fine);
        ESP_LOGI("c3_sync_probe","pkt timing seq=%u rx_raw=%u,%u correction_us=%u valid=%u entry=%" PRIu32 ",%" PRIu32 " exit=%" PRIu32 ",%" PRIu32,
                 pkt_chain_logged, ((uint32_t)t->words[5]<<16)|t->words[4],
                 t->words[6]&1023u,t->correction_us,t->timing_valid,
                 t->entry_coarse,t->entry_fine,t->exit_coarse,t->exit_fine);
        if(t->copied) ESP_LOG_BUFFER_HEX_LEVEL("c3_sync_probe",t->prefix,t->copied,ESP_LOG_INFO);
        ESP_LOGI("c3_sync_probe","pkt event program=%" PRIu32 " event=%u channel=%04x",
                 t->program_sequence,t->event,t->channel);
        ESP_LOGI("c3_sync_probe","pkt activity seq=%u raw4=%04x raw26=%04x raw32=%04x raw38=%04x raw40=%04x raw70=%04x",
                 pkt_chain_logged,t->activity_raw4,t->activity_raw26,
                 t->activity_raw32,t->activity_raw38,t->activity_raw40,t->activity_raw70);
        ESP_LOGI("c3_sync_probe","pkt hardware seq=%u mode=%08" PRIx32 " status=%08" PRIx32,
                 pkt_chain_logged,t->bb_mode,t->bb_status);
        ESP_LOGI("c3_sync_probe","pkt irq seq=%u status=%08" PRIx32 " indication=%08" PRIx32,
                 pkt_chain_logged,t->irq_status,t->irq_indication);
        if(t->end_requested) ESP_LOGI("c3_sync_probe",
            "periodic end request program=%" PRIu32 " clock=%" PRIu32 ",%" PRIu32
            " mode=%08" PRIx32 "->%08" PRIx32,
            t->program_sequence,t->request_coarse,t->request_fine,
            t->request_before,t->request_after);
        if(t->shadow_result) ESP_LOGI("c3_sync_probe",
            "aux shadow seq=%u aux=%06" PRIx32 " result=%u start=%" PRIu32 ",%" PRIu32
            " window_hus=%" PRIu32 " channel=%u rate=%u",
            pkt_chain_logged,t->shadow_aux,t->shadow_result,t->shadow_output[0],
            t->shadow_output[1],t->shadow_output[2],
            ((const uint8_t *)t->shadow_output)[12],((const uint8_t *)t->shadow_output)[13]);
    }
#if C3_CIS_RE_PERIODIC_EVENT_TRACE
    unsigned bb_ready=atomic_load_explicit(&bb_irq_ready,memory_order_acquire);
    while(bb_irq_logged<8u && (bb_ready&(1u<<bb_irq_logged))) {
        const ble_irq_trace_t *t=&bb_irq_trace[bb_irq_logged++];
        ESP_LOGI("c3_sync_probe","IRQ entry seq=%u program=%" PRIu32
                 " entry=%" PRIu32 ",%" PRIu32 " exit=%" PRIu32 ",%" PRIu32
                 " status=%08" PRIx32 " ble=%08" PRIx32 " indication=%08" PRIx32,
                 bb_irq_logged,t->sequence,t->entry_coarse,t->entry_fine,
                 t->exit_coarse,t->exit_fine,t->status,t->ble_status,t->indication);
        ESP_LOGI("c3_sync_probe","IRQ activity seq=%u raw70=%04x",
                 bb_irq_logged,t->activity_raw70);
    }
    unsigned irq_ready=atomic_load_explicit(&ble_irq_ready,memory_order_acquire);
    while(ble_irq_logged<8u && (irq_ready&(1u<<ble_irq_logged))) {
        const ble_irq_trace_t *t=&ble_irq_trace[ble_irq_logged++];
        ESP_LOGI("c3_sync_probe","BLE irq seq=%u program=%" PRIu32
                 " entry=%" PRIu32 ",%" PRIu32 " exit=%" PRIu32 ",%" PRIu32
                 " status=%08" PRIx32 " indication=%08" PRIx32,
                 ble_irq_logged,t->sequence,t->entry_coarse,t->entry_fine,
                 t->exit_coarse,t->exit_fine,t->status,t->indication);
    }
    unsigned scheduler_ready=atomic_load_explicit(&scheduler_end_ready,memory_order_acquire);
    while(scheduler_end_logged<4u && (scheduler_ready&(1u<<scheduler_end_logged))) {
        const scheduler_end_trace_t *t=&scheduler_end_trace[scheduler_end_logged++];
        ESP_LOGI("c3_sync_probe","scheduler end program=%" PRIu32 " raw=%08" PRIxPTR
                 " entry=%" PRIu32 ",%" PRIu32 " exit=%" PRIu32 ",%" PRIu32
                 " targets=%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR,
                 t->sequence,t->raw,t->entry_coarse,t->entry_fine,t->exit_coarse,t->exit_fine,
                 t->reset_target,t->handler_target,t->state_target);
        ESP_LOGI("c3_sync_probe","scheduler irq program=%" PRIu32 " mode=%u status=%08" PRIx32 " indication=%08" PRIx32,
                 t->sequence,t->indication_mode,t->irq_status,t->irq_indication);
    }
    unsigned end_ready=atomic_load_explicit(&sync_end_ready,memory_order_acquire);
    while(sync_end_logged<4u && (end_ready&(1u<<sync_end_logged))) {
        const sync_end_trace_t *t=&sync_end_trace[sync_end_logged++];
        ESP_LOGI("c3_sync_probe","sync end program=%" PRIu32 " caller=%08" PRIxPTR
                 " callback_raw=%08" PRIxPTR " clock=%" PRIu32 ",%" PRIu32
                 " event=%u->%u channel=%04x status=%04x chain=%u->%u",
                 t->sequence,t->caller,t->callback_raw,t->coarse,t->fine,t->event,
                 t->after_event,t->channel,t->status,t->chain,t->after_chain);
        ESP_LOGI("c3_sync_probe","end hardware program=%" PRIu32 " mode=%08" PRIx32 " status=%08" PRIx32,
                 t->sequence,t->bb_mode,t->bb_status);
    }
#endif

    unsigned aux_ready = atomic_load_explicit(&aux_calc_ready, memory_order_acquire);
    while (aux_calc_logged < 4u && (aux_ready & (1u << aux_calc_logged))) {
        const aux_calc_trace_t *t = &aux_calc_trace[aux_calc_logged++];
        ESP_LOGI("c3_sync_probe", "aux calc caller=%08" PRIxPTR " dest=%08" PRIxPTR
                 " index=%" PRIuPTR " aux=%06" PRIxPTR " result=%" PRIuPTR,
                 t->caller, t->destination, t->index, t->aux, t->result);
        if (t->result == 1u)
            ESP_LOG_BUFFER_HEX_LEVEL("c3_sync_probe", t->output, sizeof(t->output), ESP_LOG_INFO);
    }

#if C3_CIS_RE_PERIODIC_CHAIN_RESERVE
    static uint32_t last_reservations;
    if(last_reservations!=chain_reservations) {
        last_reservations=chain_reservations;
        ESP_LOGI("c3_sync_probe","periodic5ms reservations=%" PRIu32,last_reservations);
    }
#endif
    unsigned trunc_ready = atomic_load_explicit(&trunc_trace_ready, memory_order_acquire);
    while (trunc_trace_logged < 8u && (trunc_ready & (1u << trunc_trace_logged))) {
        const trunc_trace_t *t = &trunc_trace[trunc_trace_logged++];
        ESP_LOGI("c3_sync_probe", "trunc trace caller=%08" PRIxPTR " activity=%" PRIu32
            " env=%08" PRIxPTR " duration=%" PRIu32 " next=%" PRIu32 ",%" PRIu32
            " total82=%u activity24=%04x raw91/98/99/100=%u/%u/%u/%u",
            t->caller,t->activity,t->env,t->duration,t->next_coarse,t->next_fine,
            t->total,t->activity24,t->state91,t->raw98,t->raw99,t->raw100);
        ESP_LOGI("c3_sync_probe","trunc timing packet_seq=%" PRIu32 " clock=%" PRIu32 ",%" PRIu32,
                 t->packet_sequence,t->coarse,t->fine);
    }
    static uint32_t calls[SOURCES], nonzero[SOURCES], last[SOURCES];
    static int64_t next_log;
    capture_activity_record_task();
    for (unsigned source = 0; source < SOURCES; ++source) {
        ring_t *ring = &rings[source];
        unsigned tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
        unsigned head = atomic_load_explicit(&ring->head, memory_order_acquire);
        while (tail != head) {
            record_t record = ring->records[tail & (DEPTH - 1)];
            ++calls[source];
            nonzero[source] += record.result != 0;
            last[source] = record.selector;
            ++tail;
        }
        atomic_store_explicit(&ring->tail, tail, memory_order_release);
    }
    int64_t now = esp_timer_get_time();
    if (now < next_log) return;
    next_log = now + 1000000;
#if C3_CIS_RE_RX_RING_PROBE && !C3_CIS_RE_ACL_IDENTITY_PROBE
    c3_rx_ring_probe_log();
#endif
#if C3_CIS_RE_SPLIT_RESERVATIONS
    c3_split_radio_log();
#endif
    ESP_LOGI("c3_sync_probe", "cumulative push=%" PRIu32 " callback=0x%08" PRIx32
             " check=%" PRIu32 " nonzero=%" PRIu32 " activity=%" PRIu32
             " dropped=%u/%u snap=%u stage=%u snapshot_dropped=%u", calls[0], last[0], calls[1],
             nonzero[1], last[1], atomic_load(&rings[0].dropped),
             atomic_load(&rings[1].dropped), atomic_load(&snapshot_head),
             atomic_load(&snapshot_stage),atomic_load(&snapshot_dropped));
#endif
}
#else
unsigned c3_sync_probe_end_entry(uintptr_t raw) { (void)raw; return 4u; }
void c3_sync_probe_end_exit(unsigned token) { (void)token; }
void c3_sync_probe_drain(void) {}
bool c3_sync_probe_snapshots_drained(void) { return false; }
bool c3_sync_probe_reset_candidate(void) { return false; }
void c3_sync_probe_set_established(bool established) { (void)established; }
bool c3_sync_probe_get_bis_candidate(c3_biginfo_t *info, c3_bis_plan_t *plan)
{ (void)info; (void)plan; return false; }
bool c3_sync_probe_get_bis_candidate_security(c3_biginfo_t *info, c3_bis_plan_t *plan, c3_biginfo_security_t *security)
{ (void)info; (void)plan; (void)security; return false; }
bool c3_sync_probe_activity_released(void) { return false; }
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *address)
{ (void)states;if(address)*address=0;return 0; }
bool c3_sync_probe_retained_scan_idle(void) { return false; }
bool c3_sync_probe_controller_idle(void) { return false; }
void c3_sync_probe_log_manager_states(void) {}
#endif
