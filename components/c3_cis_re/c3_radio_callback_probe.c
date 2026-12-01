#if C3_CIS_RE_ACL_EPOCH_OBSERVE
#include "c3_acl_epoch.h"
#endif
#include "c3_rx_ring_probe.h"
#include "c3_split_radio.h"
#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#else
#include "c3_sched_program_guard.h"
#endif
#include "c3_radio_callback_probe.h"
#include "c3_radio_jobs.h"
#include "c3_radio_group.h"
#include "c3_rx_param_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <inttypes.h>
#include <stdatomic.h>

extern uint8_t *lld_test_env, *p_lld_env;
/* Byte loads at offsets12/13 are evidenced in native frame ISR. */
extern const uint8_t rwip_priority[];
/* ROM linker symbol; event-start stores the dispatched object at byte+8,
 * remove(mode1) clears that word only when it matches the supplied object.
 * See scheduler_layout.md. No native structure declaration or writes. */
extern uint8_t sch_arb_env[];
static DRAM_ATTR c3_radio_jobs_t s_pool;
static DRAM_ATTR uintptr_t s_native_callback;
static DRAM_ATTR uint32_t s_current_token;
static DRAM_ATTR uint32_t s_rx, s_eof, s_skip, s_released, s_rejected;
static DRAM_ATTR uint32_t s_claimed, s_retired, s_retire_bad;
static portMUX_TYPE s_free_mux=portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR bool s_remove_ok;
static DRAM_ATTR bool s_dispatch_cleared;
static DRAM_ATTR uint32_t s_remove_transition, s_remove_no_transition;
static DRAM_ATTR bool s_in_callback;
static DRAM_ATTR uint32_t s_drained, s_drain_limit;
static DRAM_ATTR uint32_t s_eof_polls, s_eof_drained;
static DRAM_ATTR uintptr_t s_object;
static DRAM_ATTR uint32_t s_owned_eof, s_requeued, s_terminal, s_completion_bad;
static DRAM_ATTR c3_radio_packet_metadata_t s_metadata[C3_RADIO_JOB_CAPACITY];
static DRAM_ATTR uint32_t s_metadata_reads, s_metadata_bad;
static DRAM_ATTR uint32_t s_queue_retired, s_queue_bad;
#if C3_CIS_RE_ISO_PUBLICATION_GATE
static DRAM_ATTR uint32_t s_publication_slot_token[16];
static DRAM_ATTR uint8_t s_publication_slot_activity[16];
static DRAM_ATTR uint32_t s_publication_activity_busy[8];
static DRAM_ATTR uint32_t s_publication_backing_refused;
static DRAM_ATTR uint32_t s_publication_slots_retired;
#endif
#if C3_CIS_RE_RX_GROUP_PAIR
static DRAM_ATTR c3_radio_group_t s_group;
#define NATIVE_JOB_COUNT (C3_CIS_RE_DUAL_BIS_RECOVERY ? 7u : C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 4u : C3_CIS_RE_RX_GROUP_TRIPLE ? 3u : 2u)
static DRAM_ATTR uint32_t s_tail_program[NATIVE_JOB_COUNT-1u][8];
static DRAM_ATTR uint8_t s_active_job_index;
static DRAM_ATTR uint32_t s_groups, s_group_bad;
static DRAM_ATTR uintptr_t s_group_status;
static DRAM_ATTR c3_radio_queue_snapshot_t s_first_before;
extern uintptr_t __real_r_sch_prog_push(uintptr_t descriptor);
#endif
static DRAM_ATTR atomic_bool s_stop_requested, s_stop_retired;
#if C3_CIS_RE_RX_OWNED_RETIREMENT
extern uintptr_t lld_con_env[];
static DRAM_ATTR bool s_stop_not_requeued;
static DRAM_ATTR uint32_t s_retire_checks,s_retire_rejected,s_retire_with_acl;
static bool IRAM_ATTR owned_retirement(void)
{
    ++s_retire_checks;
    bool dispatch_retired=s_dispatch_cleared;
#if C3_CIS_RE_SPLIT_RESERVATIONS
    if(c3_split_radio_running(s_object))dispatch_retired=c3_split_radio_retired(s_object);
#endif
    bool retired=c3_radio_group_stop_retired(&s_group,&s_pool,
        dispatch_retired,s_stop_not_requeued);
    uintptr_t active=*(volatile uint32_t *)(sch_arb_env+8u);
    if(retired && !active)return true;
    /* Only a positively identified native ACL may be the unrelated active
     * owner in this experiment. No dereference of an arbitrary scheduler node. */
    if(retired && active!=s_object && active>=0x3fc80000u &&
       active<=0x3fce0000u-143u && !(active&1u)) {
        for(unsigned id=0;id<10u;id++)if(((volatile uintptr_t *)lld_con_env)[id]==active &&
            *(volatile uint8_t *)(active+142u)==id) {
            ++s_retire_with_acl;return true;
        }
    }
    ++s_retire_rejected;return false;
}
#endif

void c3_radio_callback_probe_request_stop(void)
{
    atomic_store_explicit(&s_stop_retired, false, memory_order_relaxed);
    atomic_store_explicit(&s_stop_requested, true, memory_order_release);
}

bool IRAM_ATTR c3_radio_callback_probe_stop_retired(void)
{
    return atomic_load_explicit(&s_stop_retired, memory_order_acquire);
}

bool IRAM_ATTR c3_radio_callback_probe_owner_begin(void)
{
    if (!c3_radio_jobs_reusable(&s_pool)) return false;
#if C3_CIS_RE_SPLIT_RESERVATIONS
    if(!c3_split_radio_reset())return false;
#endif
#if C3_CIS_RE_RX_OWNED_RETIREMENT
    s_stop_not_requeued=false;
    s_retire_checks=s_retire_rejected=s_retire_with_acl=0u;
#endif
    atomic_store_explicit(&s_stop_requested, false, memory_order_release);
    atomic_store_explicit(&s_stop_retired, false, memory_order_release);
    return true;
}

bool IRAM_ATTR c3_radio_callback_probe_owns_activity(uintptr_t activity)
{
    return s_in_callback && s_current_token != 0u && (s_current_token & C3_RADIO_TOKEN_MASK)<s_pool.active_count &&
        activity == s_pool.jobs[s_current_token & C3_RADIO_TOKEN_MASK].spec.activity;
}

static bool IRAM_ATTR parent_dispatch_matches(uintptr_t parent)
{
    uintptr_t active=*(volatile uint32_t *)(sch_arb_env+8u);
    if(active==parent)return true;
#if C3_CIS_RE_SPLIT_RESERVATIONS
    return c3_split_radio_active(parent,active);
#else
    return false;
#endif
}

extern uint8_t sch_prog_env[];
static void frame_callback(uintptr_t coarse, uintptr_t token, uintptr_t status);
/* Read-only ownership gate for a global hardware end request. The public
 * event label alone cannot prove which native queue entry is active. */
static bool IRAM_ATTR queue_head_owned(uint32_t event, uint32_t expected_token)
{
    if (!event || !s_object || s_object != (uintptr_t)lld_test_env ||
        !parent_dispatch_matches(s_object)) return false;
    uint8_t consumer = *(volatile uint8_t *)(sch_prog_env + 256u);
    uint8_t outstanding = *(volatile uint8_t *)(sch_prog_env + 258u);
    if (consumer >= 16u || !outstanding || outstanding>16u) return false;
    volatile uint32_t *entry = (volatile uint32_t *)(sch_prog_env + consumer * 16u);
    if (!*(volatile uint8_t *)((uintptr_t)entry + 12u) ||
        entry[1] != (uintptr_t)frame_callback) return false;
    /* A skipped tail callback can be the last callback while the first job
     * remains active. Native queue head, not last callback token, owns deadline. */
    uint32_t token=entry[2];
    if (!token || (expected_token && token != expected_token) ||
        (token & C3_RADIO_TOKEN_MASK)>=s_pool.active_count) return false;
    c3_radio_head_observation_t head = {
        .owner=s_object,.environment=(uintptr_t)lld_test_env,
        .active=parent_dispatch_matches(s_object)?s_object:*(volatile uint32_t *)(sch_arb_env+8u),
        .callback=entry[1],.expected_callback=(uintptr_t)frame_callback,
        .token=token,.event=s_metadata[token&C3_RADIO_TOKEN_MASK].event,
        .consumer=consumer,.outstanding=outstanding,
        .valid=*(volatile uint8_t *)((uintptr_t)entry+12u)};
    return c3_radio_jobs_head_owned(&s_pool,&head,event,expected_token);
}

bool IRAM_ATTR c3_radio_callback_probe_deadline_owned(uint32_t event)
{
    return queue_head_owned(event, 0u);
}

bool IRAM_ATTR c3_radio_callback_probe_packet_end_allowed(void)
{
    if (!s_in_callback || !s_current_token || (s_current_token & C3_RADIO_TOKEN_MASK)>=s_pool.active_count) return false;
    const c3_radio_job_t *job = &s_pool.jobs[s_current_token & C3_RADIO_TOKEN_MASK];
    return job->token == s_current_token && job->state == C3_RADIO_JOB_QUEUED &&
        queue_head_owned(s_metadata[s_current_token & C3_RADIO_TOKEN_MASK].event,
                         s_current_token);
}

bool IRAM_ATTR c3_radio_callback_probe_metadata(uintptr_t activity,
                                               c3_radio_packet_metadata_t *metadata)
{
    if (!metadata || !c3_radio_callback_probe_owns_activity(activity) ||
        s_pool.rx_owner_token != s_current_token) {
        ++s_metadata_bad;
        return false;
    }
    const c3_radio_packet_metadata_t *source = &s_metadata[s_current_token & C3_RADIO_TOKEN_MASK];
    if (source->activity != activity) { ++s_metadata_bad; return false; }
    *metadata = *source;
    ++s_metadata_reads;
    return true;
}

static void owned_rxdesc_free(void);

static void IRAM_ATTR drain_rx(uintptr_t activity)
{
    /* Same check/free sequence as native DTM RX ISR, with our job identity.
     * Ten descriptors is the recovered native ring extent. */
    for (unsigned i = 0; i < 10u; ++i) {
        register uintptr_t av0 __asm__("a0") = activity;
        __asm__ volatile("call c3_dtm_probe_rx_check" : "+r"(av0) : :
            "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
            "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
        if (!av0) return;
        owned_rxdesc_free();
        ++s_drained;
        if (s_pool.rx_owner_token) return;
    }
    ++s_drain_limit;
}

static inline bool IRAM_ATTR cursor_read(uint8_t *cursor)
{
    uintptr_t env = (uintptr_t)p_lld_env;
    if (env < 0x3fc80000u || env > 0x3fce0000u - 217u) return false;
    *cursor = *(volatile uint8_t *)(env + 216u);
    return *cursor < 10u;
}

#if C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL
static DRAM_ATTR uint32_t s_control_preserved, s_control_nonzero, s_control_last;
#endif

static bool IRAM_ATTR completion_control(void)
{
    /* A global clear may only belong to our currently dispatched arbiter.
     * Check BEFORE the MMIO write, not just the later remove receipt. */
    if (!s_object || s_object != (uintptr_t)lld_test_env ||
        !parent_dispatch_matches(s_object)) {
        ++s_completion_bad;
        return false;
    }
#if C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL
    uint32_t value = *(volatile uint32_t *)0x600310d0u;
    ++s_control_preserved;
    if (value) ++s_control_nonzero;
    s_control_last = value;
#else
    *(volatile uint32_t *)0x600310d0u = 0u;
#endif
    return true;
}

static bool IRAM_ATTR complete_owned(uint32_t token, uintptr_t status)
{
    /* Normal RX EOF only. Stop-state2 stays with the qualified native handler.
     * Raw offsets/order recovered from r_lld_test_frm_isr[_hack]. */
    if (s_pool.rx_owner_token || s_object != (uintptr_t)lld_test_env ||
        s_object < 0x3fc80000u || s_object > 0x3fce0000u - 44u ||
        *(volatile uint8_t *)(s_object + 42u) != 1u) {
        ++s_completion_bad;
        return false;
    }
    if (!completion_control()) return false;
    register uintptr_t av0 __asm__("a0") = s_object;
    register uintptr_t av1 __asm__("a1") = 1u;
    __asm__ volatile("call __wrap_r_sch_arb_remove" : "+r"(av0), "+r"(av1) : :
        "ra", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    if (av0 || !c3_radio_jobs_released(&s_pool, token, s_dispatch_cleared)) {
        ++s_completion_bad;
        return false;
    }
    ++s_released;
    ++s_owned_eof;
    if (atomic_load_explicit(&s_stop_requested, memory_order_acquire)) {
        /* Keep backing ownership until the separate queue retirement hook. */
        *(volatile uint8_t *)(s_object + 42u) = 0u;
        return true;
    }
    uint8_t increment = rwip_priority[13];
    volatile uint8_t *priority = (volatile uint8_t *)(s_object + 22u);
    *priority = status ? (uint8_t)(*priority + increment) : rwip_priority[12];
    *(volatile uint16_t *)(s_object + 20u) = 0x6000u | (increment & 15u);
    av0 = s_object;
    /* Retain the qualified wrapper's BIG timing/channel plan for now. */
    __asm__ volatile("call __wrap_r_sch_arb_insert" : "+r"(av0) : :
        "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    if (av0) { ++s_completion_bad; return false; }
    *(volatile uint8_t *)(s_object + 42u) = 0u;
    ++s_requeued;
    return true;
}

static void IRAM_ATTR frame_callback(uintptr_t coarse, uintptr_t token, uintptr_t status)
{
    c3_radio_job_action_t action;
    /* Active count is explicitly prepared before native publication. */
    if (!token || (token & C3_RADIO_TOKEN_MASK)>=s_pool.active_count) { ++s_rejected; return; }
#if C3_CIS_RE_RX_GROUP_PAIR
    if (token && s_pool.jobs[token & C3_RADIO_TOKEN_MASK].token == token &&
        s_pool.jobs[token & C3_RADIO_TOKEN_MASK].state == C3_RADIO_JOB_QUEUED)
        s_current_token = (uint32_t)token;
#endif
    if (token != s_current_token ||
        !c3_radio_jobs_frame(&s_pool, token, status, &action)) {
        ++s_rejected;
        return;
    }
    if (status == 2u) ++s_rx;
    else if (status == 4u) ++s_skip;
    else ++s_eof;
    s_remove_ok = false;
    s_dispatch_cleared = false;
    s_in_callback = true;
    if (status == 2u) {
        drain_rx(action.activity);
        s_in_callback = false;
        return;
    }
    if (status == 4u) {
#if C3_CIS_RE_RX_GROUP_PAIR
#if C3_CIS_RE_RX_SKIP_RETIRE
        if (!c3_radio_group_skipped(&s_group, &s_pool, token, status)) {
            ++s_group_bad; ++s_completion_bad;
        }
        s_in_callback=false;
        return;
#else
        (void)c3_radio_group_eof(&s_group, &s_pool, token, status);
        ++s_group_bad;
#endif
#endif
        /* Native DTM callback accepts only0/1/2; delegating skip4 asserts.
         * No qualified skip-release receipt exists yet. Keep FINISHING and
         * native_pending ownership rather than requeue or free this object.
         * Counters are drained by the task logger. */
        ++s_completion_bad;
        ++s_rejected;
        s_in_callback = false;
        return;
    }
    if (action.poll_rx) {
        /* EOF also requests a final matching-descriptor drain. The core has
         * entered FINISHING and still owns backing/queue state. Native free
         * must advance the shared cursor before release can succeed. */
        uint32_t before = s_drained;
        drain_rx(action.activity);
        ++s_eof_polls;
        s_eof_drained += s_drained - before;
    }
#if C3_CIS_RE_RX_GROUP_PAIR
    if (status <= 1u && s_group.reservation_owned) {
        if (c3_radio_group_eof(&s_group, &s_pool, token, status)) {
            ++s_released; ++s_owned_eof;
            s_group_status = status;
        } else { ++s_group_bad; ++s_rejected; }
        s_in_callback = false;
        return;
    }
#endif
    if (status <= 1u && s_object == (uintptr_t)lld_test_env &&
        s_object >= 0x3fc80000u && s_object <= 0x3fce0000u - 44u &&
        *(volatile uint8_t *)(s_object + 42u) != 2u) {
        if (!complete_owned((uint32_t)token, status)) ++s_rejected;
        s_in_callback = false;
        return;
    }
    /* Terminal shutdown keeps native HCI message/destructor ownership.
     * Context token is ours; original DTM consumer context was zero. */
    ++s_terminal;
    register uintptr_t av0 __asm__("a0") = coarse;
    register uintptr_t av1 __asm__("a1") = 0;
    register uintptr_t av2 __asm__("a2") = status;
    __asm__ volatile("jalr ra, %3, 0" : "+r"(av0), "+r"(av1), "+r"(av2)
        : "r"(s_native_callback) : "ra", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    s_in_callback = false;
    if (action.finish) {
        if (c3_radio_jobs_released(&s_pool, token, s_remove_ok)) ++s_released;
        else ++s_rejected;
    }
}

bool IRAM_ATTR c3_radio_callback_probe_prepare(uintptr_t descriptor, uint8_t channel)
{
    if (descriptor < 0x3fc80000u || descriptor > 0x3fce0000u - 32u ||
        (descriptor & 3u) || channel > 36u) return false;
    volatile uint32_t *words = (volatile uint32_t *)descriptor;
    volatile uint8_t *bytes = (volatile uint8_t *)descriptor;
    uint8_t activity = bytes[24];
    if (activity < 1u || activity > 2u || !words[0] || words[2] >= 625u) return false;
    uint8_t subevent = c3_rx_param_probe_bis_subevent();
    if (subevent != 0u && subevent != 2u) return false;
    unsigned selected = subevent / 2u;
    c3_radio_job_spec_t specs[C3_RADIO_JOB_CAPACITY] = {
        {.coarse=words[1], .fine=words[2], .bis_counter=c3_rx_param_probe_bis_counter(),
         .activity=selected == 0u ? activity : (uint8_t)(3u - activity),
         .subevent=0, .channel=selected == 0u ? channel : 0u},
        {.coarse=words[1], .fine=words[2], .bis_counter=c3_rx_param_probe_bis_counter(),
         .activity=selected == 1u ? activity : (uint8_t)(3u - activity),
         .subevent=2, .channel=selected == 1u ? channel : 0u}
    };
    uint64_t payload_count;
    if(c3_rx_param_probe_payload_count(&payload_count)) for(unsigned i=0;i<2u;++i) {
        specs[i].payload_count=payload_count;specs[i].payload_count_valid=true;
    }
#if C3_CIS_RE_RX_GROUP_PAIR
#if C3_CIS_RE_DUAL_BIS_RECOVERY
    if(selected!=0u || activity!=c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,0u) || !c3_rx_param_probe_dual_specs(specs))return false;
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    if (!c3_radio_jobs_backing_available(specs, 7u, s_publication_activity_busy)) {
        ++s_publication_backing_refused;
        return false;
    }
#endif
    if (!c3_rx_param_probe_dual_backing(specs)) return false;
#else
    if (selected != 0u || activity != 1u ||
#if C3_CIS_RE_RX_GROUP_TRIPLE
        !c3_rx_param_probe_triple_specs(specs) ||
        !c3_rx_param_probe_third_backing(specs[2].channel) ||
#if C3_CIS_RE_BIG_CONTROL_FOUR_JOBS
        !c3_rx_param_probe_control_spec(&specs[3]) ||
        !c3_rx_param_probe_control_backing(specs[3].channel) ||
#endif
#else
        !c3_rx_param_probe_pair_specs(specs) ||
#endif
        !c3_rx_param_probe_pair_backing(specs[0].channel, specs[1].channel)) return false;
#endif
#endif
#if C3_CIS_RE_DUAL_BIS_RECOVERY
    uint16_t mapped_mask=0;
    for(unsigned i=0;i<NATIVE_JOB_COUNT;i++)mapped_mask|=(uint16_t)(1u<<specs[i].activity);
    if(!c3_radio_jobs_prepare_mapped(&s_pool,specs,NATIVE_JOB_COUNT,mapped_mask)) { ++s_rejected;return false; }
#elif C3_CIS_RE_RX_GROUP_TRIPLE
    if (!c3_radio_jobs_prepare_set(&s_pool,specs,NATIVE_JOB_COUNT)) { ++s_rejected; return false; }
#elif C3_CIS_RE_RX_ADJACENT_PAIR
    if (!c3_radio_jobs_prepare_adjacent(&s_pool, specs)) { ++s_rejected; return false; }
#else
    if (!c3_radio_jobs_prepare(&s_pool, specs)) { ++s_rejected; return false; }
#endif
#if C3_CIS_RE_SPLIT_RESERVATIONS
    if(c3_split_radio_running((uintptr_t)lld_test_env) &&
       !c3_split_radio_bind((uintptr_t)lld_test_env,&s_pool)){++s_group_bad;return false;}
#endif
    /* A later stream may reuse the constructor's address after HCI cleanup. */
    if (atomic_load_explicit(&s_stop_retired, memory_order_acquire)) {
        atomic_store_explicit(&s_stop_requested, false, memory_order_release);
        atomic_store_explicit(&s_stop_retired, false, memory_order_release);
    }
    /* Prepare the entire group before its first native publication. */
#if C3_CIS_RE_RX_GROUP_PAIR
#if C3_CIS_RE_RX_GROUP_TRIPLE
    bool group_begun = c3_radio_group_begin(&s_group,&s_pool);
#elif C3_CIS_RE_RX_ADJACENT_PAIR
    bool group_begun = c3_radio_group_begin_adjacent(&s_group, &s_pool);
#else
    bool group_begun = c3_radio_group_begin(&s_group, &s_pool);
#endif
    if (!group_begun ||
        !c3_radio_group_acquire(&s_group,
            parent_dispatch_matches((uintptr_t)lld_test_env))) {
        ++s_group_bad;
        return false;
    }
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    unsigned first=0u;
    if(c3_split_radio_running((uintptr_t)lld_test_env)) {
        first=c3_split_radio_first((uintptr_t)lld_test_env);
        if(!c3_split_radio_omit_unsubmitted((uintptr_t)lld_test_env,&s_pool,&s_group)) {
            ++s_group_bad;return false;
        }
    }
#endif
#if C3_CIS_RE_RX_OWNED_RETIREMENT
    s_stop_not_requeued=false;
#endif
#else
    (void)c3_radio_jobs_discard_prepared(&s_pool, s_pool.jobs[selected ^ 1u].token);
#endif
    s_native_callback = words[0];
    s_object = (uintptr_t)lld_test_env;
    s_current_token = s_pool.jobs[selected].token;
    c3_radio_packet_metadata_t *metadata = &s_metadata[s_current_token & C3_RADIO_TOKEN_MASK];
    metadata->event = c3_rx_param_probe_event_number();
    metadata->applied_hus = c3_rx_param_probe_bis_correction();
    metadata->bis_counter = c3_rx_param_probe_bis_counter();
    metadata->payload_count=specs[selected].payload_count;
    metadata->payload_count_valid=specs[selected].payload_count_valid;
    metadata->subevent = c3_rx_param_probe_bis_subevent();
    metadata->bis_index=specs[selected].bis_index;metadata->copy_index=specs[selected].copy_index;
    metadata->activity = activity;
    metadata->channel = specs[selected].channel;
    c3_rx_param_probe_bis_anchor(&metadata->anchor_coarse, &metadata->anchor_fine,
                                &metadata->uncertainty_hus);
#if C3_CIS_RE_RX_GROUP_PAIR
    s_active_job_index=0u;
    for (unsigned job=1u;job<NATIVE_JOB_COUNT;++job) {
        c3_radio_packet_metadata_t *tail=&s_metadata[job];
        *tail=*metadata;
        tail->event=metadata->event+job;
        tail->activity=specs[job].activity;
        tail->subevent=specs[job].subevent; tail->channel=specs[job].channel;
        tail->bis_index=specs[job].bis_index;tail->copy_index=specs[job].copy_index;
        uint32_t *program=s_tail_program[job-1u];
        for(unsigned i=0;i<8u;++i) program[i]=0u;
        volatile uint8_t *raw_tail=(volatile uint8_t *)program;
        program[0]=(uintptr_t)frame_callback;
        program[1]=specs[job].coarse; program[2]=specs[job].fine;
        program[3]=2u*c3_rx_param_probe_window_us();
        program[4]=s_pool.jobs[job].token;
        raw_tail[20]=bytes[20]; raw_tail[23]=15u;
        raw_tail[24]=specs[job].activity; raw_tail[26]=1u;
    }
    words[3] = 2u * c3_rx_param_probe_window_us();
#endif
    words[0] = (uintptr_t)frame_callback;
    words[4] = s_current_token;
#if C3_CIS_RE_ISO_SCHED_DISPATCH
    if(first) {
        /* Group/backing/metadata are prepared exactly once from the original
         * BIG anchor. Publish the first eligible tail rather than slot0. */
        for(unsigned i=0;i<8u;++i)words[i]=s_tail_program[first-1u][i];
        s_active_job_index=(uint8_t)first;s_current_token=s_group.token[first];
        c3_rx_param_probe_job_activate(specs[first].coarse,specs[first].fine,
            specs[first].subevent,s_metadata[first].event);
    }
#endif
    return true;
}

uint32_t IRAM_ATTR c3_radio_callback_probe_queue_token(uintptr_t callback, uintptr_t context)
{
    if (callback != (uintptr_t)frame_callback || !context || context > UINT32_MAX ||
        (context & C3_RADIO_TOKEN_MASK)>=s_pool.active_count)
        return 0u;
    const c3_radio_job_t *job = &s_pool.jobs[context & C3_RADIO_TOKEN_MASK];
    return job->token == context && job->state == C3_RADIO_JOB_QUEUED ? (uint32_t)context : 0u;
}

void IRAM_ATTR c3_radio_callback_probe_queue_retired(uint32_t token, unsigned slot, bool confirmed)
{
    if (!token) return;
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    if (!confirmed || slot>=16u || s_publication_slot_token[slot]!=token ||
        *(volatile const uint8_t *)(sch_prog_env+slot*16u+12u)) __builtin_trap();
#else
    (void)slot;
#endif
#if C3_CIS_RE_RX_GROUP_PAIR
    if (!c3_radio_group_retire(&s_group, &s_pool, token, confirmed)) {
#if C3_CIS_RE_ISO_PUBLICATION_GATE
        __builtin_trap();
#endif
        ++s_queue_bad; ++s_group_bad; return;
    }
#else
    if (!c3_radio_jobs_native_retired(&s_pool, token, confirmed)) {
        ++s_queue_bad;
        return;
    }
#endif
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    unsigned activity=s_publication_slot_activity[slot];
    s_publication_activity_busy[activity>>5]&=~(1u<<(activity&31u));
    s_publication_slot_token[slot]=0;
    ++s_publication_slots_retired;
#endif
#if C3_CIS_RE_SPLIT_RESERVATIONS
    if(c3_split_radio_running(s_object) && !c3_split_radio_retire(s_object,token)) {
        ++s_queue_bad;++s_group_bad;return;
    }
#endif
    ++s_queue_retired;
#if C3_CIS_RE_RX_GROUP_PAIR
    if ((token&C3_RADIO_TOKEN_MASK)==s_active_job_index) {
        for(unsigned next=s_active_job_index+1u;next<s_group.count;++next) {
            if(!s_pool.jobs[next].native_pending ||
               s_pool.jobs[next].state!=C3_RADIO_JOB_QUEUED) continue;
            s_active_job_index=(uint8_t)next;
            s_current_token=s_group.token[next];
            c3_rx_param_probe_job_activate(s_pool.jobs[next].spec.coarse,
                s_pool.jobs[next].spec.fine,s_pool.jobs[next].spec.subevent,
                s_metadata[next].event);
            break;
        }
    }
    if (c3_radio_group_can_release(&s_group, &s_pool)) {
        /* Both native entries and RX claims have retired. Shared release is
         * deliberately deferred until AFTER the native end handler. */
        s_dispatch_cleared = false;
        s_in_callback = true;
        if (!completion_control()) {
            ++s_group_bad; s_in_callback = false; return;
        }
        uintptr_t remove_result=0u;
        bool reservation_retired=false;
#if C3_CIS_RE_SPLIT_RESERVATIONS
        if(c3_split_radio_running(s_object)) {
            reservation_retired=c3_split_radio_retired(s_object);
            remove_result=reservation_retired?0u:1u;
        } else
#endif
        {
            register uintptr_t av0 __asm__("a0") = s_object;
            register uintptr_t av1 __asm__("a1") = 1u;
            __asm__ volatile("call __wrap_r_sch_arb_remove" : "+r"(av0), "+r"(av1) : :
                "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
            remove_result=av0;
            reservation_retired=s_dispatch_cleared;
        }
        s_in_callback = false;
        if (remove_result || !c3_radio_group_released(&s_group, &s_pool, reservation_retired)) {
            ++s_group_bad; return;
        }
        ++s_groups;
        if (!atomic_load_explicit(&s_stop_requested, memory_order_acquire)) {
            uint8_t increment = rwip_priority[13];
            volatile uint8_t *priority = (volatile uint8_t *)(s_object + 22u);
            *priority = s_group_status ? (uint8_t)(*priority + increment) : rwip_priority[12];
            *(volatile uint16_t *)(s_object + 20u) = 0x6000u | (increment & 15u);
            register uintptr_t av0 __asm__("a0") = s_object;
            __asm__ volatile("call __wrap_r_sch_arb_insert" : "+r"(av0) : :
                "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
            if (av0) { ++s_group_bad; return; }
            ++s_requeued;
        }
#if C3_CIS_RE_RX_OWNED_RETIREMENT
        else s_stop_not_requeued=true;
#endif
        *(volatile uint8_t *)(s_object + 42u) = 0u;
    }
#endif
    if (atomic_load_explicit(&s_stop_requested, memory_order_acquire) &&
        token == s_current_token && c3_radio_jobs_reusable(&s_pool) &&
        s_object == (uintptr_t)lld_test_env &&
        *(volatile uint8_t *)(s_object + 42u) == 0u &&
#if C3_CIS_RE_RX_OWNED_RETIREMENT
        owned_retirement()) {
#else
        *(volatile uint32_t *)(sch_arb_env + 8u) == 0u) {
#endif
        atomic_store_explicit(&s_stop_retired, true, memory_order_release);
    }
}

#if C3_CIS_RE_ISO_SUBMIT_TIMING
typedef struct {
    uint32_t samples, late, invalid;
    int32_t min_hus, max_hus;
} submit_timing_t;
static DRAM_ATTR submit_timing_t s_submit_timing[7];

static void IRAM_ATTR record_submit_timing(uint32_t token, uint32_t coarse, uint32_t fine)
{
    unsigned slot = token & C3_RADIO_TOKEN_MASK;
    if (slot >= 7u) return;
    submit_timing_t *timing = &s_submit_timing[slot];
    const c3_radio_job_t *job = &s_pool.jobs[slot];
    const uint32_t raw = (job->spec.coarse - coarse) & 0x0fffffffu;
    const int32_t ticks = raw >= 0x08000000u ? (int32_t)raw - 0x10000000 : (int32_t)raw;
    if (job->token != token || fine >= 625u || job->spec.fine >= 625u ||
        coarse > 0x0fffffffu || job->spec.coarse > 0x0fffffffu ||
        ticks < -32768 || ticks > 32768) {
        ++timing->invalid;
        return;
    }
    const int32_t lead = ticks * 625 + (int32_t)job->spec.fine - (int32_t)fine;
    if (!timing->samples || lead < timing->min_hus) timing->min_hus = lead;
    if (!timing->samples || lead > timing->max_hus) timing->max_hus = lead;
    ++timing->samples;
    if (lead < 0) ++timing->late;
}
#endif

#if C3_CIS_RE_ISO_SUBMIT_TIMING
static DRAM_ATTR uint32_t s_publication_identity_match,s_publication_identity_mismatch;
static DRAM_ATTR uint32_t s_publication_hw_match,s_publication_hw_mismatch,s_publication_hw_unavailable;

static bool IRAM_ATTR observe_publication_identity(unsigned slot,uint32_t token,const uint32_t *descriptor)
{
    volatile const uint32_t *entry=(volatile const uint32_t *)(sch_prog_env+slot*16u);
    bool software_ok=entry[0]==descriptor[1] && entry[1]==descriptor[0] &&
        entry[2]==token && descriptor[4]==token && ((entry[3]&0xffu)!=0u);
    if(software_ok)
        ++s_publication_identity_match;
    else ++s_publication_identity_mismatch;

    /* Offset zero uses EMI selector zero on the pinned ECO3 ROM. */
    volatile const uint32_t *selector=(volatile const uint32_t *)0x60031204u;
    uint32_t map=*selector;
    uintptr_t base=0x3fc00000u+((map<<2)&0x000ffffcu);
    if((map>>18)!=0u || base<0x3fc80000u || base>0x3fce0000u-256u) {
        ++s_publication_hw_unavailable;
        return false;
    }
    volatile const uint16_t *hardware=(volatile const uint16_t *)(base+slot*16u);
    uint16_t low=hardware[1],high=hardware[2],fine=hardware[3],backing=hardware[4];
    uint8_t activity=((const uint8_t *)descriptor)[24];
    if(*selector!=map) {
        ++s_publication_hw_unavailable;
        return false;
    }
    if(((uint32_t)high<<16|low)==descriptor[1] && descriptor[2]<625u &&
            fine==624u-descriptor[2] && backing==(0x400u+90u*activity)/2u)
    {
        ++s_publication_hw_match;
        return software_ok;
    }
    ++s_publication_hw_mismatch;
    return false;
}
#endif

#if C3_CIS_RE_ISO_PUBLICATION_GATE
static DRAM_ATTR uint32_t s_publication_committed_with_readback;
static DRAM_ATTR uint32_t s_publication_admitted,s_publication_refused;

static bool IRAM_ATTR publication_slot_available(c3_radio_queue_snapshot_t before,uint8_t activity)
{
    if(before.producer>=16u || before.outstanding>=16u ||
       s_publication_slot_token[before.producer] ||
       *(volatile const uint8_t *)(sch_prog_env+before.producer*16u+12u)) {
        ++s_publication_refused;
        return false;
    }
    if(s_publication_activity_busy[activity>>5]&(1u<<(activity&31u))) {
        ++s_publication_backing_refused;
        return false;
    }
    return true;
}

static void IRAM_ATTR require_publication_readback(c3_radio_queue_snapshot_t before,
    c3_radio_queue_snapshot_t after,uint32_t token,const uint32_t *descriptor)
{
    /* The native push has already run. A failed receipt must stop before
     * committing the job, retrying the push, or releasing its backing. */
    if(before.producer>=16u || before.outstanding>=16u ||
       after.producer!=((before.producer+1u)&15u) ||
       after.outstanding!=before.outstanding+1u ||
       s_publication_slot_token[before.producer] ||
       !observe_publication_identity(before.producer,token,descriptor)) __builtin_trap();
    unsigned activity=((const uint8_t *)descriptor)[24];
    uint32_t bit=1u<<(activity&31u);
    if(s_publication_activity_busy[activity>>5]&bit) __builtin_trap();
    s_publication_activity_busy[activity>>5]|=bit;
    s_publication_slot_activity[before.producer]=(uint8_t)activity;
    s_publication_slot_token[before.producer]=token;
}
#endif

static bool IRAM_ATTR publish_tail_job(unsigned job)
{
#if C3_CIS_RE_RX_GROUP_PAIR
    if(!job || job>=s_group.count)return false;
    uint32_t token = s_group.token[job];
    uint32_t *program=s_tail_program[job-1u];
    c3_radio_queue_snapshot_t before = {
        *(volatile uint8_t *)(sch_prog_env + 257u),
        *(volatile uint8_t *)(sch_prog_env + 258u)};
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    if (!publication_slot_available(before,((const uint8_t *)program)[24])) { ++s_group_bad; return false; }
#endif
    if (!c3_radio_jobs_publication_begin(&s_pool, token)) { ++s_group_bad; return false; }
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    ++s_publication_admitted;
#endif
#if C3_CIS_RE_RX_SUBMIT_TRACE
    c3_rx_param_probe_submit_begin(program, token);
#endif
#if C3_CIS_RE_RT_SCHED
    bool guard = !c3_rt_sched_prog_push(program);
#elif C3_CIS_RE_SCHED_PROGRAM_GUARD
    c3_sched_guard_push_result_t guard = c3_sched_program_guard_submit(program);
    if (guard == C3_SCHED_PUSH_UNBOUND)
#endif
#if !C3_CIS_RE_RT_SCHED
    {
        register uintptr_t av0 __asm__("a0") = (uintptr_t)program;
        __asm__ volatile("call __real_r_sch_prog_push" : "+r"(av0) : :
                         "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    }
#endif
#if C3_CIS_RE_RX_SUBMIT_TRACE
    c3_rx_param_probe_submit_end();
#endif
#if C3_CIS_RE_RT_SCHED
    if (guard) {
        ++s_group_bad;
        return false;
    }
#elif C3_CIS_RE_SCHED_PROGRAM_GUARD
    if (guard == C3_SCHED_PUSH_REFUSED) {
        ++s_group_bad;
        return false;
    }
#endif
    c3_radio_queue_snapshot_t after = {
        *(volatile uint8_t *)(sch_prog_env + 257u),
        *(volatile uint8_t *)(sch_prog_env + 258u)};
#if C3_CIS_RE_ISO_SUBMIT_TIMING
    uint32_t submitted_coarse, submitted_fine;
    c3_rx_param_probe_time(&submitted_coarse, &submitted_fine);
#endif
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    require_publication_readback(before,after,token,program);
#endif
    if (!c3_radio_jobs_publication_confirm(&s_pool, token, before, after)) {
#if C3_CIS_RE_ISO_PUBLICATION_GATE
        __builtin_trap();
#endif
        ++s_group_bad; return false;
    }
#if C3_CIS_RE_ISO_SUBMIT_TIMING
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    ++s_publication_committed_with_readback;
#else
    observe_publication_identity(before.producer,token,program);
#endif
    record_submit_timing(token, submitted_coarse, submitted_fine);
#endif
#else
    (void)job;
#endif
    return true;
}

bool IRAM_ATTR c3_radio_callback_probe_publish_pair_tail(void)
{
#if C3_CIS_RE_RX_GROUP_PAIR
#if C3_CIS_RE_SPLIT_DEFERRED_PUBLISH
    if(c3_split_radio_running(s_object))return true;
#endif
    for(unsigned job=1u;job<s_group.count;++job)
        if(!publish_tail_job(job))return false;
#endif
    return true;
}
#if C3_CIS_RE_SPLIT_DEFERRED_PUBLISH
bool IRAM_ATTR c3_radio_callback_probe_publish_slot(unsigned slot)
{
    if(!c3_split_radio_running(s_object) || !parent_dispatch_matches(s_object) ||
       !slot || slot>=s_group.count || !s_group.reservation_owned || s_group.blocked ||
       !c3_split_radio_dispatch_matches(s_object,slot,s_group.token[slot]) ||
       !publish_tail_job(slot))return false;
    /* A child start can precede the previous PDU EOF. Keep its deadline
     * metadata until queue retirement advances to this newly published tail. */
    for(unsigned i=0;i<slot;i++)if(s_pool.jobs[i].native_pending)return true;
    s_active_job_index=(uint8_t)slot;s_current_token=s_group.token[slot];
    c3_rx_param_probe_job_activate(s_pool.jobs[slot].spec.coarse,
        s_pool.jobs[slot].spec.fine,s_pool.jobs[slot].spec.subevent,s_metadata[slot].event);
    return true;
}
#endif

void IRAM_ATTR c3_radio_callback_probe_commit(bool published, uintptr_t descriptor)
{
    (void)descriptor;
    /* Backend excludes callbacks across queue publication and this commit. */
#if C3_CIS_RE_RX_GROUP_PAIR
    c3_radio_queue_snapshot_t after = {
        *(volatile uint8_t *)(sch_prog_env + 257u),
        *(volatile uint8_t *)(sch_prog_env + 258u)};
#if C3_CIS_RE_ISO_SUBMIT_TIMING
    uint32_t submitted_coarse, submitted_fine;
    c3_rx_param_probe_time(&submitted_coarse, &submitted_fine);
#endif
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    if(!published) __builtin_trap();
    require_publication_readback(s_first_before,after,s_current_token,(const uint32_t *)descriptor);
#endif
    if (!published || !c3_radio_jobs_publication_confirm(&s_pool, s_current_token,
                                                         s_first_before, after)) {
#if C3_CIS_RE_ISO_PUBLICATION_GATE
        __builtin_trap();
#endif
        ++s_rejected; ++s_group_bad;
    }
#if C3_CIS_RE_ISO_SUBMIT_TIMING
    else {
#if C3_CIS_RE_ISO_PUBLICATION_GATE
        ++s_publication_committed_with_readback;
#else
        observe_publication_identity(s_first_before.producer,s_current_token,(const uint32_t *)descriptor);
#endif
        record_submit_timing(s_current_token, submitted_coarse, submitted_fine);
    }
#endif
#else
    if (!published || !c3_radio_jobs_queued(&s_pool, s_current_token)) ++s_rejected;
#endif
}

bool IRAM_ATTR c3_radio_callback_probe_publication_begin(uintptr_t descriptor)
{
    (void)descriptor;
#if C3_CIS_RE_RX_GROUP_PAIR
    s_first_before.producer = *(volatile uint8_t *)(sch_prog_env + 257u);
    s_first_before.outstanding = *(volatile uint8_t *)(sch_prog_env + 258u);
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    if(!publication_slot_available(s_first_before,((const uint8_t *)descriptor)[24])) return false;
#endif
    if(!c3_radio_jobs_publication_begin(&s_pool, s_current_token)) return false;
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    ++s_publication_admitted;
#endif
    return true;
#else
    return true;
#endif
}

void IRAM_ATTR c3_radio_callback_probe_claim(uint8_t cursor, uint8_t activity)
{
    if (!s_in_callback) return;
    if (c3_radio_jobs_rx_claim(&s_pool, s_current_token, cursor, activity)) ++s_claimed;
    else ++s_retire_bad;
}

#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "c3_sched_remove_native.h"
#endif
static uintptr_t IRAM_ATTR c3_epoch_r_sch_arb_remove_body(uintptr_t object, uintptr_t mode)
{
    bool observed = s_in_callback && object == (uintptr_t)lld_test_env && mode == 1u;
    uintptr_t active_before = observed ? *(volatile uint32_t *)(sch_arb_env + 8u) : 0u;
#if C3_CIS_RE_RT_SCHED
    const uintptr_t av0 = c3_rt_sched_remove(object, (uint32_t)mode);
#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    const uintptr_t av0 = c3_sched_remove_native_dispatch((uint32_t)object, (uint32_t)mode);
#else
    register uintptr_t av0 __asm__("a0") = object;
    register uintptr_t av1 __asm__("a1") = mode;
    __asm__ volatile("call __real_r_sch_arb_remove" : "+r"(av0), "+r"(av1)
        : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#endif
    if (observed) {
        uintptr_t active_after = *(volatile uint32_t *)(sch_arb_env + 8u);
        /* Terminal native teardown retains its existing result observation;
         * normal owned EOF requires the independently observed slot clear. */
        if (av0 == 0u) s_remove_ok = true;
        if (av0 == 0u && active_before == object && active_after == 0u) {
            s_dispatch_cleared = true;
            ++s_remove_transition;
        } else
            ++s_remove_no_transition;
    }
    return av0;
}
uintptr_t IRAM_ATTR __wrap_r_sch_arb_remove(uintptr_t object, uintptr_t mode)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_begin();
#endif
    uintptr_t result=c3_epoch_r_sch_arb_remove_body(object,mode);
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_end();
#endif
    return result;
}


void IRAM_ATTR __wrap_r_lld_rxdesc_free(void)
{
    /* Every native caller retains native free behavior. A foreign free never
     * changes component claim/receipt state, even while a BIS claim is pending. */
#if C3_CIS_RE_RX_RING_PROBE
    c3_rx_ring_sample_t ring_before=c3_rx_ring_probe_sample();
#endif
    __asm__ volatile("call __real_r_lld_rxdesc_free" : : : "ra", "a0", "a1",
        "a2", "a3", "a4", "a5", "a6", "a7", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#if C3_CIS_RE_RX_RING_PROBE
    c3_rx_ring_probe_record(1u,0u,0u,ring_before);
#endif
}

static void IRAM_ATTR owned_rxdesc_free(void)
{
    /* Receipt lives at the owned drain call site, not the global native hook.
     * Serialize its snapshot/free/receipt so another IRQ cannot lend it a
     * cursor advancement. Native list critical sections support nesting. */
    portENTER_CRITICAL(&s_free_mux);
    uint32_t token=s_pool.rx_owner_token;
    uint8_t before=0,after=0;
    bool observed=token && cursor_read(&before) &&
        c3_radio_jobs_rx_free_owned(&s_pool,token,s_current_token,s_in_callback,before);
    __wrap_r_lld_rxdesc_free();
    if(token) {
        if(observed && cursor_read(&after) && c3_radio_jobs_rx_retired(&s_pool,token,after))
            ++s_retired;
        else ++s_retire_bad;
    }
    portEXIT_CRITICAL(&s_free_mux);
}

/* Error-only component state; no controller helpers or allocation. */
void IRAM_ATTR c3_radio_callback_probe_fault_observation(uint32_t out[6])
{
    if (!out) return;
    uint32_t token = s_current_token;
    out[0] = token;
    out[1] = token && (token & C3_RADIO_TOKEN_MASK)<s_pool.active_count ? s_pool.jobs[token & C3_RADIO_TOKEN_MASK].state : UINT32_MAX;
    out[2] = s_rx; out[3] = s_claimed;
    out[4] = s_retired; out[5] = s_retire_bad;
}

void c3_radio_callback_probe_control_log(void)
{
#if C3_CIS_RE_SPLIT_RESERVATIONS
    c3_split_radio_log();
#endif
#if C3_CIS_RE_RX_OWNED_RETIREMENT
    ESP_LOGI("c3_radio_jobs","owned retirement checks=%" PRIu32 " rejected=%" PRIu32
        " other_acl=%" PRIu32,s_retire_checks,s_retire_rejected,s_retire_with_acl);
#endif
#if C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL
    ESP_LOGI("c3_radio_jobs", "control clear omitted=%" PRIu32
             " nonzero=%" PRIu32 " last=%08" PRIx32,
             s_control_preserved, s_control_nonzero, s_control_last);
#endif
}

void c3_radio_callback_probe_queue_log(void)
{
    ESP_LOGI("c3_radio_jobs", "matched queue retired=%" PRIu32 " bad=%" PRIu32,
             s_queue_retired, s_queue_bad);
#if C3_CIS_RE_ISO_SUBMIT_TIMING
    ESP_LOGI("c3_iso_submit","publication match=%" PRIu32 " mismatch=%" PRIu32,
        s_publication_identity_match,s_publication_identity_mismatch);
#if C3_CIS_RE_ISO_PUBLICATION_GATE
    ESP_LOGI("c3_iso_submit","gated publication committed=%" PRIu32 " slot_retired=%" PRIu32,
        s_publication_committed_with_readback,s_publication_slots_retired);
    ESP_LOGI("c3_iso_submit","publication admission accepted=%" PRIu32 " refused=%" PRIu32,
        s_publication_admitted,s_publication_refused);
    unsigned backing_held=0;
    for(unsigned i=0;i<8u;++i) backing_held+=s_publication_activity_busy[i]!=0;
    ESP_LOGI("c3_iso_submit","publication backing refused=%" PRIu32 " held_words=%u",
        s_publication_backing_refused,backing_held);
#endif
    ESP_LOGI("c3_iso_submit","hardware publication match=%" PRIu32 " mismatch=%" PRIu32 " unavailable=%" PRIu32,
        s_publication_hw_match,s_publication_hw_mismatch,s_publication_hw_unavailable);
    for (unsigned slot = 0; slot < 7u; ++slot) {
        const submit_timing_t *timing = &s_submit_timing[slot];
        ESP_LOGI("c3_iso_submit", "slot=%u confirmed=%" PRIu32 " late=%" PRIu32
                 " invalid=%" PRIu32 " lead_hus=%" PRId32 "/%" PRId32,
                 slot, timing->samples, timing->late, timing->invalid,
                 timing->min_hus, timing->max_hus);
    }
#endif
}

void c3_radio_callback_probe_log(void)
{
    c3_radio_callback_probe_control_log();
    ESP_LOGI("c3_radio_jobs","scheduled BIS labels=%u/%u/%u/%u active=%u",
        s_pool.jobs[0].spec.bis_index,s_pool.jobs[1].spec.bis_index,
        s_pool.jobs[2].spec.bis_index,s_pool.jobs[3].spec.bis_index,s_pool.active_count);
#if C3_CIS_RE_RX_GROUP_PAIR
    ESP_LOGI("c3_radio_jobs", "paired groups=%" PRIu32 " bad=%" PRIu32
             " owned=%u eof_mask=%u retired_mask=%u blocked=%u",
             s_groups, s_group_bad, (unsigned)s_group.reservation_owned,
             s_group.eof_mask, s_group.retired_mask, (unsigned)s_group.blocked);
#endif
    ESP_LOGI("c3_radio_jobs", "single job rx=%" PRIu32 " eof=%" PRIu32 " skip=%" PRIu32
             " released=%" PRIu32 " rejected=%" PRIu32 " claimed=%" PRIu32
             " retired=%" PRIu32 " retire_bad=%" PRIu32,
             s_rx, s_eof, s_skip, s_released, s_rejected, s_claimed, s_retired, s_retire_bad);
    ESP_LOGI("c3_radio_jobs", "owned RX drained=%" PRIu32 " limit=%" PRIu32,
             s_drained, s_drain_limit);
    ESP_LOGI("c3_radio_jobs", "EOF RX polls=%" PRIu32 " descriptors=%" PRIu32,
             s_eof_polls, s_eof_drained);
    ESP_LOGI("c3_radio_jobs", "owned EOF=%" PRIu32 " requeued=%" PRIu32
             " native_terminal=%" PRIu32 " completion_bad=%" PRIu32,
             s_owned_eof, s_requeued, s_terminal, s_completion_bad);
    ESP_LOGI("c3_radio_jobs", "job metadata reads=%" PRIu32 " bad=%" PRIu32,
             s_metadata_reads, s_metadata_bad);
    ESP_LOGI("c3_radio_jobs", "arbiter dispatch cleared=%" PRIu32 " unconfirmed=%" PRIu32,
             s_remove_transition, s_remove_no_transition);
    c3_radio_callback_probe_queue_log();
}

#if C3_CIS_RE_SPLIT_RESERVATION_PROBE
bool c3_radio_callback_probe_retired_specs(c3_radio_job_spec_t specs[7])
{
    if(!specs || xPortInIsrContext() || !c3_radio_callback_probe_stop_retired() ||
       s_pool.active_count!=7u || !c3_radio_jobs_reusable(&s_pool))return false;
    for(unsigned i=0;i<7u;i++)specs[i]=s_pool.jobs[i].spec;
    return true;
}
#endif

#if C3_CIS_RE_SPLIT_CANCEL_COPIES
static portMUX_TYPE s_cancel_mux=portMUX_INITIALIZER_UNLOCKED;
void c3_split_radio_accept(uint32_t event,uint16_t counter,uint32_t anchor_coarse,
    uint32_t anchor_fine,uint8_t bis,uint8_t copy)
{
    if(!event || !bis || bis>2u || copy>1u || xPortInIsrContext())return;
    portENTER_CRITICAL(&s_cancel_mux);
    unsigned source=(bis-1u)*3u+copy;
    const c3_radio_packet_metadata_t *m=&s_metadata[source];
    if(c3_split_radio_running(s_object) && s_group.count==7u &&
       m->event==event && m->bis_counter==counter && m->bis_index==bis && m->copy_index==copy &&
       m->anchor_coarse==anchor_coarse && m->anchor_fine==anchor_fine) {
        uint8_t mask=c3_radio_group_cancel_candidates(&s_group,&s_pool,s_group.token[source]);
        for(unsigned i=0;i<6u;i++)if(mask&(1u<<i))
            if(!c3_split_radio_cancel(s_object,s_group.token[i],&s_pool,&s_group))break;
    }
    portEXIT_CRITICAL(&s_cancel_mux);
}
#endif
