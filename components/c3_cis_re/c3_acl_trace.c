#include "sdkconfig.h"

#if CONFIG_C3_CIS_RE_ACL_TRACE

#include "c3_acl_trace.h"
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
#include "c3_acl_bis_single.h"
#define ORDER(k,a,b) c3_acl_bis_transition(k,a,b)
#define BUDGET_START(e) c3_acl_bis_budget_start(e)
#define BUDGET_PREPARED(e) c3_acl_bis_budget_prepared(e)
#define BUDGET_FRAME(a,b,c) c3_acl_bis_budget_frame(a,b,c)
#else
#define ORDER(k,a,b) ((void)0)
#define BUDGET_START(e) ((void)0)
#define BUDGET_PREPARED(e) ((void)0)
#define BUDGET_FRAME(a,b,c) ((void)0)
#endif

#include <inttypes.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if C3_CIS_RE_ACL_EPOCH_OBSERVE
#include "c3_acl_epoch.h"
#define EPOCH_BEGIN() c3_acl_epoch_transition_begin()
#define EPOCH_END() c3_acl_epoch_transition_end()
#else
#define EPOCH_BEGIN() ((void)0)
#define EPOCH_END() ((void)0)
#endif

#define ACL_TRACE_DEPTH 8u
#define ACL_TRACE_MASK (ACL_TRACE_DEPTH - 1u)
#define ARB_INSERT_SUMMARY_SLOTS 4u
/* ESP_LOGI's formatted UART path needs more than the probe task's compact
 * stack. Keep this static so trace logging never allocates at runtime. */
#define ACL_TRACE_TASK_STACK_BYTES 2048u

/*
 * Register shapes and the callback installation stores are documented in
 * notes/acl_lifecycle.md and notes/controller_abi.md. These declarations are
 * local machine-call shims: a0 is the connection environment for event start,
 * a0/a1/a2 are forwarded by the frame callback, and the TX/RX entry takes the
 * internal connection slot in a0. Return values are preserved as raw a0.
 */
extern uintptr_t __real_r_lld_con_evt_start_cbk_eco(uintptr_t connection_env);
extern uintptr_t __real_r_lld_con_frm_cbk(uintptr_t arg0,
                                          uintptr_t arg1,
                                          uintptr_t arg2);
extern uintptr_t __real_r_lld_con_tx_prog(uintptr_t link_id);
extern uintptr_t __real_r_lld_con_rx(uintptr_t link_id);
/* Sampled diagnostic field reads IP+0x860 (r_sch_arb_insert_hook); note that
 * rev3 ROM r_lld_con_frm_cbk actually loads lw t1,860(a5) = IP+0x35c
 * (r_lld_con_frm_isr) for statuses 0 and 1. Read-only, without modifying the table. */
extern uintptr_t *r_ip_funcs_p;
/* sch_arb.o passes its computed coarse/fine HUS deadline in a0/a1 to the
 * modules_funcs slot relocated as r_rwip_timer_hus_set. The caller does not
 * consume a return value. This local shim records the raw arguments only. */
extern void __real_r_rwip_timer_hus_set(uint32_t coarse_raw,
                                         uint32_t fine_raw);
/* Archive callsites pass the candidate object in a0 and test the returned
 * low byte. The raw object fields read here are listed in scheduler_layout.md;
 * this is a local machine-call shim, not a public declaration. */
extern uintptr_t __real_r_sch_arb_insert(uintptr_t candidate_raw);
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
/* sch_prog.o consumes a0 as a descriptor pointer, reading words at
 * +0/+4/+8/+12/+16. Stock LLD event-start callers submit through IP +0x6c8.
 * Preserve raw a0 on return; no source-level status meaning is inferred. */
extern uintptr_t __real_r_sch_prog_push(uintptr_t descriptor_raw);
#endif
/* The ISR dispatcher uses the IP-table entries recovered in
 * scheduler_layout.md. These wrappers preserve their only observed input
 * register and raw a0 result; each handler owns a separate SPSC ring because
 * the entries may be invoked from interrupt context. */
extern uintptr_t __real_r_sch_prog_rx_isr(uintptr_t arg0_raw);
extern uintptr_t __real_r_sch_prog_tx_isr(uintptr_t arg0_raw);
extern uintptr_t __real_r_sch_prog_skip_isr(uintptr_t arg0_raw);
extern uintptr_t __real_r_sch_prog_end_isr_hack(uintptr_t arg0_raw);
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
/* The archive's remove callers put target/mode in a0/a1 and consume raw a0. */
extern uintptr_t __real_r_sch_arb_remove(uintptr_t target_raw,
                                         uintptr_t mode_raw);
#endif

typedef struct {
    uint32_t env_address;
    uint32_t schedule_coarse_raw;
    uint32_t schedule_fine_raw;
    uint32_t duration_raw;
    uint16_t event_counter_before;
    uint16_t event_counter_after;
    uint8_t connection_selector_raw;
    uint8_t reserved[3];
} event_start_record_t;

typedef struct {
    uint32_t arg0_raw;
    uint32_t arg1_raw;
    uint32_t arg2_raw;
    uint32_t table_base_raw;
    uint32_t hook_target_raw;
    uint32_t return_a0_raw;
} frame_record_t;

/* The ordinary frame ring is intentionally small and can overflow under an
 * ACL connection. Keep loss-resistant aggregate observations outside it so
 * rare raw statuses (especially 1) are not hidden by ring pressure. These
 * fields are diagnostic only; no callback argument or controller state is
 * changed. The target/result fields are independent snapshots, not a
 * multiword atomic transaction. */
typedef struct {
    atomic_uint status_count[3]; /* raw 0, raw 1, all other raw values */
    atomic_uint last_arg0[2];
    atomic_uint last_arg1[2];
    atomic_uint last_table_base[2];
    atomic_uint last_target[2];
    atomic_uint last_return[2];
} frame_status_observation_t;

typedef struct {
    uint32_t link_id_raw;
    uint32_t return_a0_raw;
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    uint32_t control_before;
    uint32_t control_after;
    uint16_t flags_before;
    uint16_t flags_after;
    uint8_t count_before;
    uint8_t count_after;
    uint8_t isr;
    uint8_t valid;
    uint32_t descriptor_base;
    uint16_t descriptor_raw[2][3];
    uint8_t activity;
    uint8_t retire_index;
    uint8_t producer_index;
    uint8_t descriptor_valid;
#endif
} lld_entry_record_t;

typedef struct {
    uint32_t coarse_raw;
    uint32_t fine_raw;
} hus_timer_record_t;

typedef struct {
    uint32_t object_raw;
    uint32_t coarse_before;
    uint32_t fine_before;
    uint32_t duration_before;
    uint32_t coarse_after;
    uint32_t fine_after;
    uint32_t duration_after;
    uint32_t start_cb_raw;
    uint32_t cancel_cb_raw;
    uint32_t return_a0_raw;
    uint16_t flags_before;
    uint16_t flags_after;
    uint8_t priority_before;
    uint8_t priority_after;
    uint8_t reserved[2];
} arb_insert_record_t;

#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
/* Our trace record, not a declaration of the controller descriptor layout. */
typedef struct {
    uint32_t pointer_raw;
    uint32_t input_words[5];
    uint32_t sequence;
    uint8_t slot, producer_after, count_before, count_after;
    bool published;
    uint32_t return_a0_raw;
} program_record_t;
static DRAM_ATTR uint32_t s_program_sequence;
static DRAM_ATTR uint32_t s_program_slot_sequence[16];
#endif

typedef struct {
    uint32_t arg0_raw;
    uint32_t return_a0_raw;
    uint8_t slot, consumer_after, count_before, count_after;
    bool head_retired;
    uint32_t sequence;
} program_isr_record_t;

#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
typedef struct {
    uint32_t target_raw;
    uint32_t mode_raw;
    uint32_t return_a0_raw;
} arb_remove_record_t;
#endif

#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
/* Raw register forwarding: reset relocation installs TX ECO at IP+0x3b8;
 * ROM TX ISR passes link index in a0. No source return meaning inferred. */
extern uintptr_t __real_r_lld_con_tx_eco(uintptr_t link_id);
typedef struct {
    uint32_t link_id;
    uint32_t return_a0;
    uint16_t flags[2];
    uint8_t count[2];
    uint8_t retire[2];
    uint8_t producer[2];
    uint8_t activity[2];
    uint8_t valid;
    uint8_t isr;
} retirement_record_t;
#endif

typedef union {
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    retirement_record_t retirement;
#endif
    event_start_record_t event_start;
    frame_record_t frame;
    lld_entry_record_t lld_entry;
    hus_timer_record_t hus_timer;
    arb_insert_record_t arb_insert;
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
    program_record_t program;
#endif
    program_isr_record_t program_isr;
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
    arb_remove_record_t arb_remove;
#endif
    uint32_t words[12];
} trace_record_t;

/* Single consumer; producers are serialized by a bounded local interrupt
 * mask on this single-core C3. Task enqueue and TX ISR share the TX entry. */
typedef struct {
    atomic_uint head;
    atomic_uint tail;
    atomic_uint dropped;
    trace_record_t records[ACL_TRACE_DEPTH];
} trace_ring_t;

static const char *TAG = "c3_acl_trace";
static DRAM_ATTR frame_status_observation_t s_frame_status_observation;
static DRAM_ATTR trace_ring_t s_event_start_ring;
static DRAM_ATTR trace_ring_t s_frame_ring;
static DRAM_ATTR trace_ring_t s_tx_ring;
static DRAM_ATTR trace_ring_t s_rx_ring;
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
static DRAM_ATTR trace_ring_t s_retirement_ring;
_Static_assert(sizeof(trace_record_t) == 48u, "Keep trace records fixed");
#endif
static DRAM_ATTR trace_ring_t s_hus_timer_ring;
static DRAM_ATTR trace_ring_t s_arb_insert_ring;
static DRAM_ATTR _Atomic uint32_t s_insert_forwarder_calls;
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
static DRAM_ATTR trace_ring_t s_program_ring;
#endif
static DRAM_ATTR trace_ring_t s_prog_rx_isr_ring;
static DRAM_ATTR trace_ring_t s_prog_tx_isr_ring;
static DRAM_ATTR trace_ring_t s_prog_skip_isr_ring;
static DRAM_ATTR trace_ring_t s_prog_end_isr_ring;
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
static DRAM_ATTR trace_ring_t s_arb_remove_ring;
#endif
static StaticTask_t s_trace_task_tcb;
static StackType_t s_trace_task_stack[ACL_TRACE_TASK_STACK_BYTES / sizeof(StackType_t)];
static TaskHandle_t s_trace_task;

static inline IRAM_ATTR __attribute__((always_inline)) void
copy_bytes(uint8_t *dst, const uint8_t *src, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        dst[i] = src[i];
    }
}

static inline IRAM_ATTR __attribute__((always_inline)) void
ring_push(trace_ring_t *ring, const trace_record_t *record)
{
    UBaseType_t irq_level = portSET_INTERRUPT_MASK_FROM_ISR();
    unsigned head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&ring->tail, memory_order_acquire);

    if ((unsigned)(head - tail) >= ACL_TRACE_DEPTH) {
        unsigned dropped = atomic_load_explicit(&ring->dropped,
                                               memory_order_relaxed);
        atomic_store_explicit(&ring->dropped, dropped + 1u,
                              memory_order_relaxed);
        portCLEAR_INTERRUPT_MASK_FROM_ISR(irq_level);
        return;
    }

    copy_bytes((uint8_t *)&ring->records[head & ACL_TRACE_MASK],
               (const uint8_t *)record, sizeof(*record));
    atomic_store_explicit(&ring->head, head + 1u, memory_order_release);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq_level);
}

static bool
ring_pop(trace_ring_t *ring, trace_record_t *record)
{
    unsigned tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&ring->head, memory_order_acquire);

    if (tail == head) {
        return false;
    }

    *record = ring->records[tail & ACL_TRACE_MASK];
    atomic_store_explicit(&ring->tail, tail + 1u, memory_order_release);
    return true;
}

static IRAM_ATTR uintptr_t
trace_event_start(uintptr_t connection_env)
{
    uintptr_t result;
    if (connection_env == 0u) {
        return __real_r_lld_con_evt_start_cbk_eco(connection_env);
    }

    volatile const uint8_t *env = (volatile const uint8_t *)connection_env;
    trace_record_t record = {0};
    event_start_record_t *event = &record.event_start;

    event->env_address = (uint32_t)connection_env;
    event->schedule_coarse_raw = *(volatile const uint32_t *)(env + 4u);
    event->schedule_fine_raw = *(volatile const uint32_t *)(env + 8u);
    event->duration_raw = *(volatile const uint32_t *)(env + 16u);
    event->event_counter_before = *(volatile const uint16_t *)(env + 124u);
    event->connection_selector_raw = env[142u];

    BUDGET_START(connection_env);
    ORDER(1u,connection_env,0);
    result = __real_r_lld_con_evt_start_cbk_eco(connection_env);
    BUDGET_PREPARED(connection_env);
    ORDER(2u,connection_env,result);

    event->event_counter_after = *(volatile const uint16_t *)(env + 124u);
    ring_push(&s_event_start_ring, &record);
    return result;
}

IRAM_ATTR uintptr_t
__wrap_r_lld_con_evt_start_cbk_eco(uintptr_t connection_env)
{
    EPOCH_BEGIN();
    uintptr_t result=trace_event_start(connection_env);
    EPOCH_END();return result;
}

IRAM_ATTR uintptr_t
__wrap_r_lld_con_frm_cbk(uintptr_t arg0, uintptr_t arg1, uintptr_t arg2)
{
    EPOCH_BEGIN();
    ORDER(3u,arg1,arg2);
    uintptr_t table_base = 0u;
    uintptr_t hook_target = 0u;
    if (arg2 <= 1u && r_ip_funcs_p != NULL) {
        table_base = (uintptr_t)r_ip_funcs_p;
        hook_target = *(volatile const uintptr_t *)
            (table_base + 0x860u);
    }
    uintptr_t result = __real_r_lld_con_frm_cbk(arg0, arg1, arg2);
    BUDGET_FRAME(arg0,arg1,arg2);
    ORDER(4u,arg1,arg2);
    EPOCH_END();

    UBaseType_t irq_level = portSET_INTERRUPT_MASK_FROM_ISR();
    if (arg2 <= 1u) {
        const unsigned status = (unsigned)arg2;
        atomic_store_explicit(&s_frame_status_observation.last_arg0[status],
                              (unsigned)arg0, memory_order_relaxed);
        atomic_store_explicit(&s_frame_status_observation.last_arg1[status],
                              (unsigned)arg1, memory_order_relaxed);
        atomic_store_explicit(&s_frame_status_observation.last_table_base[status],
                              (unsigned)table_base, memory_order_relaxed);
        atomic_store_explicit(&s_frame_status_observation.last_target[status],
                              (unsigned)hook_target, memory_order_relaxed);
        atomic_store_explicit(&s_frame_status_observation.last_return[status],
                              (unsigned)result, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_frame_status_observation.status_count[status],
                                  1u, memory_order_relaxed);
    } else {
        atomic_fetch_add_explicit(&s_frame_status_observation.status_count[2],
                                  1u, memory_order_relaxed);
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq_level);

    trace_record_t record = {0};

    record.frame.arg0_raw = (uint32_t)arg0;
    record.frame.arg1_raw = (uint32_t)arg1;
    record.frame.arg2_raw = (uint32_t)arg2;
    record.frame.table_base_raw = (uint32_t)table_base;
    record.frame.hook_target_raw = (uint32_t)hook_target;
    record.frame.return_a0_raw = (uint32_t)result;
    ring_push(&s_frame_ring, &record);
    return result;
}

#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
/* One a0 offset input/a0 mapped-address output: ROM completion 4001a3fe
 * and archive new-packet 40384368. Same register shim as sync probe.
 * Only controller-task entries call this additional diagnostic accessor. */
static inline uintptr_t IRAM_ATTR __attribute__((always_inline))
trace_map_offset(uintptr_t fn, uintptr_t offset)
{
    register uintptr_t a0_value __asm__("a0") = offset;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(a0_value) : "r"(fn)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return a0_value;
}

static void IRAM_ATTR trace_descriptors(uintptr_t env, lld_entry_record_t *record, uint8_t count)
{
    extern uintptr_t *r_plf_funcs_p;
    record->activity = *(const volatile uint8_t *)(env + 142u);
    record->retire_index = *(const volatile uint8_t *)(env + 144u);
    record->producer_index = *(const volatile uint8_t *)(env + 145u);
    if (record->isr || count == 0u ||
        count > 2u || record->activity >= 10u ||
        record->retire_index > 1u || record->producer_index > 1u ||
        r_plf_funcs_p == NULL) return;
    uintptr_t mapper = r_plf_funcs_p[188u / sizeof(uintptr_t)];
    if (mapper == 0u) return;
    uintptr_t base = trace_map_offset(mapper, 0x1400u);
    uintptr_t first = base + 14u * (uint8_t)(9u * record->activity);
    /* Reject addresses outside internal RAM before reading raw halfwords.
     * Do not dereference descriptor +4 as a packet pointer. */
    if (first < 0x3fc80000u || first > 0x3fce0000u - 28u || (first & 1u)) return;
    record->descriptor_base = (uint32_t)first;
    for (unsigned i = 0; i < 2u; ++i)
        for (unsigned j = 0; j < 3u; ++j)
            record->descriptor_raw[i][j] =
                *(const volatile uint16_t *)(first + 14u * i + 2u * j);
    record->descriptor_valid = 1u;
}
#endif

IRAM_ATTR uintptr_t
__wrap_r_lld_con_tx_prog(uintptr_t link_id)
{
    trace_record_t record = {0};
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    extern uintptr_t lld_con_env[];
    record.lld_entry.isr = xPortInIsrContext() ? 1u : 0u;
    /* Raw offsets recovered in ROM programmer/completion. Do not follow the
     * control pointer or retain environment pointers across the stock call. */
    UBaseType_t irq_level = portSET_INTERRUPT_MASK_FROM_ISR();
    uintptr_t env = link_id < 10u ? lld_con_env[link_id] : 0u;
    if (env != 0u) {
        record.lld_entry.control_before = *(const volatile uint32_t *)(env + 36u);
        record.lld_entry.flags_before = *(const volatile uint16_t *)(env + 132u);
        record.lld_entry.count_before = *(const volatile uint8_t *)(env + 146u);
        record.lld_entry.valid = 1u;
        trace_descriptors(env, &record.lld_entry, record.lld_entry.count_before);
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq_level);
#endif
    uintptr_t result = __real_r_lld_con_tx_prog(link_id);
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    irq_level = portSET_INTERRUPT_MASK_FROM_ISR();
    env = link_id < 10u ? lld_con_env[link_id] : 0u;
    if (env != 0u) {
        record.lld_entry.control_after = *(const volatile uint32_t *)(env + 36u);
        record.lld_entry.flags_after = *(const volatile uint16_t *)(env + 132u);
        record.lld_entry.count_after = *(const volatile uint8_t *)(env + 146u);
        record.lld_entry.valid |= 2u;
        if (record.lld_entry.control_before != 0u &&
            record.lld_entry.control_after == 0u && !record.lld_entry.isr) {
            record.lld_entry.descriptor_valid = 0u;
            trace_descriptors(env, &record.lld_entry, record.lld_entry.count_after);
            if (record.lld_entry.descriptor_valid)
                record.lld_entry.descriptor_valid = 2u; /* after consumption */
        }
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq_level);
#endif

    record.lld_entry.link_id_raw = (uint32_t)link_id;
    record.lld_entry.return_a0_raw = (uint32_t)result;
    ring_push(&s_tx_ring, &record);
    return result;
}

#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
static void IRAM_ATTR retirement_snapshot(uintptr_t index,
                                         retirement_record_t *record,
                                         unsigned phase)
{
    extern uintptr_t lld_con_env[];
    UBaseType_t irq_level = portSET_INTERRUPT_MASK_FROM_ISR();
    uintptr_t env = index < 10u ? lld_con_env[index] : 0u;
    if (env >= 0x3fc80000u && env <= 0x3fce0000u - 147u) {
        record->flags[phase] = *(const volatile uint16_t *)(env + 132u);
        record->activity[phase] = *(const volatile uint8_t *)(env + 142u);
        record->retire[phase] = *(const volatile uint8_t *)(env + 144u);
        record->producer[phase] = *(const volatile uint8_t *)(env + 145u);
        record->count[phase] = *(const volatile uint8_t *)(env + 146u);
        record->valid |= (uint8_t)(1u << phase);
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq_level);
}

IRAM_ATTR uintptr_t __wrap_r_lld_con_tx_eco(uintptr_t link_id)
{
    trace_record_t record = {0};
    record.retirement.link_id = (uint32_t)link_id;
    record.retirement.isr = xPortInIsrContext() ? 1u : 0u;
    retirement_snapshot(link_id, &record.retirement, 0u);
    uintptr_t result = __real_r_lld_con_tx_eco(link_id);
    /* Re-fetch environment, preserving stock call outside interrupt mask. */
    retirement_snapshot(link_id, &record.retirement, 1u);
    record.retirement.return_a0 = (uint32_t)result;
    ring_push(&s_retirement_ring, &record);
    return result;
}
#endif

IRAM_ATTR uintptr_t
__wrap_r_lld_con_rx(uintptr_t link_id)
{
    uintptr_t result = __real_r_lld_con_rx(link_id);
    trace_record_t record = {0};

    record.lld_entry.link_id_raw = (uint32_t)link_id;
    record.lld_entry.return_a0_raw = (uint32_t)result;
    ring_push(&s_rx_ring, &record);
    return result;
}

IRAM_ATTR void
__wrap_r_rwip_timer_hus_set(uint32_t coarse_raw, uint32_t fine_raw)
{
    /* Run the stock setter first; append the compact observation afterward. */
    __real_r_rwip_timer_hus_set(coarse_raw, fine_raw);

    trace_record_t record = {0};
    record.hus_timer.coarse_raw = coarse_raw;
    record.hus_timer.fine_raw = fine_raw;
    ring_push(&s_hus_timer_ring, &record);
}

static IRAM_ATTR void
capture_arbiter_object(uintptr_t candidate_raw, arb_insert_record_t *out)
{
    volatile const uint8_t *object = (volatile const uint8_t *)candidate_raw;
    out->object_raw = (uint32_t)candidate_raw;
    out->coarse_before = *(volatile const uint32_t *)(object + 4u);
    out->fine_before = *(volatile const uint32_t *)(object + 8u);
    out->duration_before = *(volatile const uint32_t *)(object + 16u);
    out->flags_before = *(volatile const uint16_t *)(object + 20u);
    out->priority_before = object[22u];
    out->start_cb_raw = *(volatile const uint32_t *)(object + 24u);
    out->cancel_cb_raw = *(volatile const uint32_t *)(object + 32u);
}

IRAM_ATTR uintptr_t
__wrap_r_sch_arb_insert(uintptr_t candidate_raw)
{
    trace_record_t record = {0};
    arb_insert_record_t *insert = &record.arb_insert;
    uintptr_t result;

    if (candidate_raw != 0u) {
        capture_arbiter_object(candidate_raw, insert);
    }

    EPOCH_BEGIN();
    result = __real_r_sch_arb_insert(candidate_raw);
    EPOCH_END();

    if (candidate_raw != 0u) {
        volatile const uint8_t *object =
            (volatile const uint8_t *)candidate_raw;
        insert->coarse_after = *(volatile const uint32_t *)(object + 4u);
        insert->fine_after = *(volatile const uint32_t *)(object + 8u);
        insert->duration_after = *(volatile const uint32_t *)(object + 16u);
        insert->flags_after = *(volatile const uint16_t *)(object + 20u);
        insert->priority_after = object[22u];
    }
    insert->return_a0_raw = (uint32_t)result;
    ring_push(&s_arb_insert_ring, &record);
    return result;
}

/* Diagnostic replacement entry for one live IP-table route. Keep this
 * intentionally narrow: it records reachability and forwards the original
 * raw candidate/result without changing arbitration or object contents. */
IRAM_ATTR uintptr_t
c3_acl_trace_insert_forwarder(uintptr_t candidate_raw)
{
    atomic_fetch_add_explicit(&s_insert_forwarder_calls, 1u,
                              memory_order_relaxed);
    return __real_r_sch_arb_insert(candidate_raw);
}

uint32_t
c3_acl_trace_insert_forwarder_calls(void)
{
    return atomic_load_explicit(&s_insert_forwarder_calls,
                                memory_order_relaxed);
}

#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
IRAM_ATTR uintptr_t
__wrap_r_sch_prog_push(uintptr_t descriptor_raw)
{
    trace_record_t record = {0};
    record.program.pointer_raw = (uint32_t)descriptor_raw;
    if (descriptor_raw != 0u) {
        const volatile uint32_t *words =
            (const volatile uint32_t *)descriptor_raw;
        for (unsigned i = 0; i < 5u; ++i) {
            record.program.input_words[i] = words[i];
        }
    }
    extern uint8_t sch_prog_env[];
    const volatile uint8_t *queue = sch_prog_env;
    const uint8_t consumer = queue[256];
    const uint8_t slot = queue[257];
    const uint8_t count = queue[258];
    const uint8_t valid = slot < 16u ? queue[16u * slot + 12u] : UINT8_MAX;
    uintptr_t result = __real_r_sch_prog_push(descriptor_raw);
    record.program.return_a0_raw = (uint32_t)result;
    record.program.slot = slot;
    record.program.producer_after = queue[257];
    record.program.count_before = count;
    record.program.count_after = queue[258];
    record.program.published = slot < 16u && count < 16u && valid == 0u &&
        queue[256] == consumer && record.program.producer_after == ((slot + 1u) & 15u) &&
        record.program.count_after == count + 1u && queue[16u * slot + 12u] == 1u;
    if (record.program.published) {
        if (++s_program_sequence == 0u) {
            ++s_program_sequence;
        }
        record.program.sequence = s_program_sequence;
        s_program_slot_sequence[slot] = s_program_sequence;
    } else if (slot < 16u && valid == 0u) {
        s_program_slot_sequence[slot] = 0;
    }
    ring_push(&s_program_ring, &record);
    return result;
}
#endif

static IRAM_ATTR uintptr_t
trace_program_isr(uintptr_t arg0_raw,
                  uintptr_t (*stock_handler)(uintptr_t),
                  trace_ring_t *ring)
{
    uintptr_t result = stock_handler(arg0_raw);
    trace_record_t record = {0};
    record.program_isr.arg0_raw = (uint32_t)arg0_raw;
    record.program_isr.return_a0_raw = (uint32_t)result;
    ring_push(ring, &record);
    return result;
}

IRAM_ATTR uintptr_t
__wrap_r_sch_prog_rx_isr(uintptr_t arg0_raw)
{
    return trace_program_isr(arg0_raw, __real_r_sch_prog_rx_isr,
                             &s_prog_rx_isr_ring);
}

IRAM_ATTR uintptr_t
__wrap_r_sch_prog_tx_isr(uintptr_t arg0_raw)
{
    return trace_program_isr(arg0_raw, __real_r_sch_prog_tx_isr,
                             &s_prog_tx_isr_ring);
}

IRAM_ATTR uintptr_t
__wrap_r_sch_prog_skip_isr(uintptr_t arg0_raw)
{
    return trace_program_isr(arg0_raw, __real_r_sch_prog_skip_isr,
                             &s_prog_skip_isr_ring);
}

IRAM_ATTR uintptr_t
__wrap_r_sch_prog_end_isr_hack(uintptr_t arg0_raw)
{
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
    extern uint8_t sch_prog_env[];
    const volatile uint8_t *queue = sch_prog_env;
    const uint8_t slot = queue[256], producer = queue[257], count = queue[258];
    const uint8_t valid = slot < 16u ? queue[16u * slot + 12u] : UINT8_MAX;
    const uint32_t sequence = slot < 16u && valid == 1u
        ? s_program_slot_sequence[slot] : 0;
    const uintptr_t result = __real_r_sch_prog_end_isr_hack(arg0_raw);
    trace_record_t record = {0};
    program_isr_record_t *end = &record.program_isr;
    end->arg0_raw = arg0_raw;
    end->return_a0_raw = result;
    end->slot = slot;
    end->consumer_after = queue[256];
    end->count_before = count;
    end->count_after = queue[258];
    end->head_retired = slot < 16u && count > 0u && count <= 16u && valid == 1u &&
        queue[257] == producer && end->consumer_after == ((slot + 1u) & 15u) &&
        end->count_after == count - 1u && queue[16u * slot + 12u] == 0u;
    if (end->head_retired && s_program_slot_sequence[slot] == sequence) {
        end->sequence = sequence;
        s_program_slot_sequence[slot] = 0;
    }
    ring_push(&s_prog_end_isr_ring, &record);
    return result;
#else
    return trace_program_isr(arg0_raw, __real_r_sch_prog_end_isr_hack,
                             &s_prog_end_isr_ring);
#endif
}

#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
IRAM_ATTR uintptr_t
__wrap_r_sch_arb_remove(uintptr_t target_raw, uintptr_t mode_raw)
{
    EPOCH_BEGIN();
    uintptr_t result = __real_r_sch_arb_remove(target_raw, mode_raw);
    EPOCH_END();
    trace_record_t record = {0};
    record.arb_remove.target_raw = (uint32_t)target_raw;
    record.arb_remove.mode_raw = (uint32_t)mode_raw;
    record.arb_remove.return_a0_raw = (uint32_t)result;
    ring_push(&s_arb_remove_ring, &record);
    return result;
}
#endif

typedef struct {
    uint32_t object_raw;
    uint32_t count;
    uint32_t coarse_raw;
    uint32_t fine_raw;
    uint32_t duration_raw;
    uint32_t start_cb_raw;
    uint32_t cancel_cb_raw;
    uint16_t flags_raw;
    uint8_t priority_raw;
    uint8_t reserved;
} arb_insert_summary_t;

/* Keep the distribution task-side; controller wrappers still publish only
 * the compact raw insertion record to their existing SPSC ring. */
typedef struct {
    arb_insert_summary_t objects[ARB_INSERT_SUMMARY_SLOTS];
    uint32_t overflow_count;
    uint8_t object_count;
    uint8_t reserved[3];
} arb_insert_distribution_t;

typedef struct {
    event_start_record_t last_event;
    frame_record_t last_frame;
    lld_entry_record_t last_tx;
    lld_entry_record_t last_rx;
    hus_timer_record_t last_hus_timer;
    arb_insert_record_t last_arb_insert;
    arb_insert_distribution_t arb_insert_distribution;
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
    program_record_t last_program;
    uint32_t program_count;
#endif
    program_isr_record_t last_prog_rx_isr;
    program_isr_record_t last_prog_tx_isr;
    program_isr_record_t last_prog_skip_isr;
    program_isr_record_t last_prog_end_isr;
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
    arb_remove_record_t last_arb_remove;
#endif
    uint32_t event_count;
    uint32_t frame_count;
    uint32_t tx_count;
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    uint32_t tx_task_count;
    uint32_t tx_isr_count;
    uint32_t tx_full_count;
    uint32_t tx_full_control_count;
    lld_entry_record_t last_full_tx;
    uint32_t tx_control_consumed;
    uint32_t retirement_calls;
    uint32_t retirement_changed;
    uint32_t retirement_task;
    uint32_t retirement_isr;
    retirement_record_t last_retirement;
    uint32_t descriptor_samples;
    lld_entry_record_t last_descriptor;
    uint32_t frame_status_count[5];
    uint32_t frame_status_unknown;
#endif
    uint32_t rx_count;
    uint32_t hus_timer_count;
    uint32_t arb_insert_count;
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
    uint32_t arb_remove_count;
#endif
    uint32_t prog_rx_isr_count;
    uint32_t prog_tx_isr_count;
    uint32_t prog_skip_isr_count;
    uint32_t prog_end_isr_count;
} trace_window_t;

static void
summarize_arb_insert(arb_insert_distribution_t *distribution,
                     const arb_insert_record_t *record)
{
    for (uint8_t i = 0u; i < distribution->object_count; ++i) {
        arb_insert_summary_t *summary = &distribution->objects[i];
        if (summary->object_raw == record->object_raw) {
            ++summary->count;
            return;
        }
    }

    if (distribution->object_count >= ARB_INSERT_SUMMARY_SLOTS) {
        ++distribution->overflow_count;
        return;
    }

    arb_insert_summary_t *summary =
        &distribution->objects[distribution->object_count++];
    summary->object_raw = record->object_raw;
    summary->count = 1u;
    summary->coarse_raw = record->coarse_before;
    summary->fine_raw = record->fine_before;
    summary->duration_raw = record->duration_before;
    summary->start_cb_raw = record->start_cb_raw;
    summary->cancel_cb_raw = record->cancel_cb_raw;
    summary->flags_raw = record->flags_before;
    summary->priority_raw = record->priority_before;
}

static void
drain_records(trace_window_t *window)
{
    trace_record_t record;

    while (ring_pop(&s_event_start_ring, &record)) {
        window->last_event = record.event_start;
        ++window->event_count;
    }
    while (ring_pop(&s_frame_ring, &record)) {
        window->last_frame = record.frame;
        ++window->frame_count;
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
        if (record.frame.arg2_raw < 5u)
            ++window->frame_status_count[record.frame.arg2_raw];
        else ++window->frame_status_unknown;
#endif
    }
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    while (ring_pop(&s_retirement_ring, &record)) {
        const retirement_record_t *r = &record.retirement;
        ++window->retirement_calls;
        if (r->isr) ++window->retirement_isr;
        else ++window->retirement_task;
        if (r->valid == 3u &&
            (r->count[0] != r->count[1] || r->retire[0] != r->retire[1])) {
            ++window->retirement_changed;
            window->last_retirement = *r;
        }
    }
#endif
    while (ring_pop(&s_tx_ring, &record)) {
        window->last_tx = record.lld_entry;
        ++window->tx_count;
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
        const lld_entry_record_t *tx = &record.lld_entry;
        if (tx->descriptor_valid &&
            (tx->descriptor_valid == 2u || tx->count_before == 2u ||
             (tx->descriptor_raw[tx->retire_index][1] & 3u) == 3u)) {
            ++window->descriptor_samples;
            window->last_descriptor = *tx;
        }
        if (tx->isr) ++window->tx_isr_count;
        else ++window->tx_task_count;
        if ((tx->valid & 1u) && tx->count_before == 2u) {
            ++window->tx_full_count;
            window->last_full_tx = *tx;
            if (tx->control_before != 0u) ++window->tx_full_control_count;
        }
        if (tx->valid == 3u && tx->control_before != 0u && tx->control_after == 0u)
            ++window->tx_control_consumed;
#endif
    }
    while (ring_pop(&s_rx_ring, &record)) {
        window->last_rx = record.lld_entry;
        ++window->rx_count;
    }
    while (ring_pop(&s_hus_timer_ring, &record)) {
        window->last_hus_timer = record.hus_timer;
        ++window->hus_timer_count;
    }
    while (ring_pop(&s_arb_insert_ring, &record)) {
        window->last_arb_insert = record.arb_insert;
        ++window->arb_insert_count;
        summarize_arb_insert(&window->arb_insert_distribution,
                             &record.arb_insert);
    }
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
    while (ring_pop(&s_program_ring, &record)) {
        window->last_program = record.program;
        ++window->program_count;
    }
#endif
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
    while (ring_pop(&s_arb_remove_ring, &record)) {
        window->last_arb_remove = record.arb_remove;
        ++window->arb_remove_count;
    }
#endif
    while (ring_pop(&s_prog_rx_isr_ring, &record)) {
        window->last_prog_rx_isr = record.program_isr;
        ++window->prog_rx_isr_count;
    }
    while (ring_pop(&s_prog_tx_isr_ring, &record)) {
        window->last_prog_tx_isr = record.program_isr;
        ++window->prog_tx_isr_count;
    }
    while (ring_pop(&s_prog_skip_isr_ring, &record)) {
        window->last_prog_skip_isr = record.program_isr;
        ++window->prog_skip_isr_count;
    }
    while (ring_pop(&s_prog_end_isr_ring, &record)) {
        window->last_prog_end_isr = record.program_isr;
        ++window->prog_end_isr_count;
    }
}

static void
log_window(const trace_window_t *window)
{
    ESP_LOGI(TAG,
             "frame_status raw0=%u last=(%08x,%08x,%08x,%08x,%08x) raw1=%u last=(%08x,%08x,%08x,%08x,%08x) other=%u",
             atomic_load_explicit(&s_frame_status_observation.status_count[0], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_arg0[0], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_arg1[0], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_table_base[0], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_target[0], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_return[0], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.status_count[1], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_arg0[1], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_arg1[1], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_table_base[1], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_target[1], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.last_return[1], memory_order_relaxed),
             atomic_load_explicit(&s_frame_status_observation.status_count[2], memory_order_relaxed));
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
    /* Focused task-side summaries reduce time spent printing unrelated
     * arbiter records while the consumer needs to drain frame/TX rings. */
    const lld_entry_record_t *tx = &window->last_tx;
    ESP_LOGI(TAG, "tx_coverage task=%" PRIu32 " isr=%" PRIu32 " full_before=%" PRIu32
             " control_consumed=%" PRIu32, window->tx_task_count,
             window->tx_isr_count, window->tx_full_count, window->tx_control_consumed);
    if (window->tx_count != 0u)
        ESP_LOGI(TAG, "tx_state isr=%u valid=%u control=%08" PRIx32 "->%08" PRIx32
                 " flags=%04x->%04x count=%u->%u",
                 tx->isr, tx->valid, tx->control_before, tx->control_after,
                 tx->flags_before, tx->flags_after, tx->count_before, tx->count_after);
    if (window->tx_full_count != 0u) {
        const lld_entry_record_t *full = &window->last_full_tx;
        ESP_LOGI(TAG, "full_tx n=%" PRIu32 " pending_control=%" PRIu32
                 " isr=%u valid=%u control=%08" PRIx32 "->%08" PRIx32
                 " flags=%04x->%04x count=%u->%u",
                 window->tx_full_count, window->tx_full_control_count,
                 full->isr, full->valid, full->control_before, full->control_after,
                 full->flags_before, full->flags_after, full->count_before, full->count_after);
    }
    if (window->descriptor_samples != 0u) {
        const lld_entry_record_t *d = &window->last_descriptor;
        ESP_LOGI(TAG, "tx_desc n=%" PRIu32 " base=%08" PRIx32
                 " phase=%u activity=%u retire=%u producer=%u count=%u"
                 " raw=%04x/%04x/%04x,%04x/%04x/%04x",
                 window->descriptor_samples, d->descriptor_base, d->descriptor_valid, d->activity,
                 d->retire_index, d->producer_index, d->count_before,
                 d->descriptor_raw[0][0], d->descriptor_raw[0][1],
                 d->descriptor_raw[0][2], d->descriptor_raw[1][0],
                 d->descriptor_raw[1][1], d->descriptor_raw[1][2]);
    }
    if (window->retirement_calls != 0u) {
        const retirement_record_t *r = &window->last_retirement;
        ESP_LOGI(TAG, "tx_retire calls=%" PRIu32 " changed=%" PRIu32
                 " task=%" PRIu32 " isr=%" PRIu32 " count=%u->%u"
                 " retire=%u->%u producer=%u->%u flags=%04x->%04x drops=%u",
                 window->retirement_calls, window->retirement_changed,
                 window->retirement_task, window->retirement_isr,
                 r->count[0], r->count[1], r->retire[0], r->retire[1],
                 r->producer[0], r->producer[1], r->flags[0], r->flags[1],
                 atomic_load_explicit(&s_retirement_ring.dropped, memory_order_relaxed));
    }
    ESP_LOGI(TAG, "frame_status n=%" PRIu32 " raw0=%" PRIu32 " raw1=%" PRIu32
             " raw2=%" PRIu32 " raw3=%" PRIu32 " raw4=%" PRIu32 " unknown=%" PRIu32,
             window->frame_count, window->frame_status_count[0],
             window->frame_status_count[1], window->frame_status_count[2],
             window->frame_status_count[3], window->frame_status_count[4],
             window->frame_status_unknown);
    ESP_LOGI(TAG, "focused drops tx=%u frame=%u",
             atomic_load_explicit(&s_tx_ring.dropped, memory_order_relaxed),
             atomic_load_explicit(&s_frame_ring.dropped, memory_order_relaxed));
    return;
#endif
    if (window->event_count != 0u) {
        const event_start_record_t *event = &window->last_event;
        ESP_LOGI(TAG,
                 "event_start n=%" PRIu32 " env=%08" PRIx32 " selector=%u time=(%08" PRIx32 ",%08" PRIx32 ") duration=%" PRIu32 " counter=%u->%u",
                 window->event_count, event->env_address,
                 (unsigned)event->connection_selector_raw,
                 event->schedule_coarse_raw, event->schedule_fine_raw,
                 event->duration_raw, (unsigned)event->event_counter_before,
                 (unsigned)event->event_counter_after);
    }
    if (window->frame_count != 0u) {
        const frame_record_t *frame = &window->last_frame;
        ESP_LOGI(TAG,
                 "frame_cb n=%" PRIu32 " last=(%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32 ") table=%08" PRIx32 " hook=%08" PRIx32 " ->%08" PRIx32,
                 window->frame_count, frame->arg0_raw, frame->arg1_raw,
                 frame->arg2_raw, frame->table_base_raw, frame->hook_target_raw,
                 frame->return_a0_raw);
    }
    if (window->tx_count != 0u) {
        ESP_LOGI(TAG, "tx_prog n=%" PRIu32 " link_id=%" PRIu32 " return_a0=%08" PRIx32,
                 window->tx_count, window->last_tx.link_id_raw,
                 window->last_tx.return_a0_raw);
#if CONFIG_C3_CIS_RE_TX_STATE_TRACE
        const lld_entry_record_t *tx = &window->last_tx;
        ESP_LOGI(TAG, "tx_state isr=%u valid=%u control=%08" PRIx32 "->%08" PRIx32
                 " flags=%04x->%04x count=%u->%u",
                 tx->isr, tx->valid, tx->control_before, tx->control_after,
                 tx->flags_before, tx->flags_after, tx->count_before, tx->count_after);
        ESP_LOGI(TAG, "tx_coverage task=%" PRIu32 " isr=%" PRIu32 " full_before=%" PRIu32
                 " control_consumed=%" PRIu32, window->tx_task_count,
                 window->tx_isr_count, window->tx_full_count, window->tx_control_consumed);
#endif
    }
    if (window->rx_count != 0u) {
        ESP_LOGI(TAG, "rx n=%" PRIu32 " link_id=%" PRIu32 " return_a0=%08" PRIx32,
                 window->rx_count, window->last_rx.link_id_raw,
                 window->last_rx.return_a0_raw);
    }
    if (window->hus_timer_count != 0u) {
        ESP_LOGI(TAG,
                 "hus_timer_set n=%" PRIu32 " deadline_raw=(%08" PRIx32 ",%08" PRIx32 ")",
                 window->hus_timer_count, window->last_hus_timer.coarse_raw,
                 window->last_hus_timer.fine_raw);
    }
    if (window->arb_insert_count != 0u) {
        const arb_insert_record_t *insert = &window->last_arb_insert;
        ESP_LOGI(TAG,
                 "arb_insert n=%" PRIu32 " obj=%08" PRIx32 " time=%08" PRIx32 ":%03" PRIu32 "->%08" PRIx32 ":%03" PRIu32 " dur=%" PRIu32 "->%" PRIu32 " flags=%04x->%04x prio=%u->%u cb=%08" PRIx32 "/%08" PRIx32 " ret=%08" PRIx32,
                 window->arb_insert_count, insert->object_raw,
                 insert->coarse_before, insert->fine_before,
                 insert->coarse_after, insert->fine_after,
                 insert->duration_before, insert->duration_after,
                 (unsigned)insert->flags_before,
                 (unsigned)insert->flags_after,
                 (unsigned)insert->priority_before,
                 (unsigned)insert->priority_after,
                 insert->start_cb_raw, insert->cancel_cb_raw,
                 insert->return_a0_raw);

        const arb_insert_distribution_t *distribution =
            &window->arb_insert_distribution;
        for (uint8_t i = 0u; i < distribution->object_count; ++i) {
            const arb_insert_summary_t *object = &distribution->objects[i];
            ESP_LOGI(TAG,
                     "arb_object slot=%u n=%" PRIu32 " ptr=%08" PRIx32 " time=%08" PRIx32 ":%03" PRIu32 " dur=%" PRIu32 " flags=%04x prio=%u cb=%08" PRIx32 "/%08" PRIx32,
                     (unsigned)i, object->count, object->object_raw,
                     object->coarse_raw, object->fine_raw,
                     object->duration_raw, (unsigned)object->flags_raw,
                     (unsigned)object->priority_raw, object->start_cb_raw,
                     object->cancel_cb_raw);
        }
        if (distribution->overflow_count != 0u) {
            ESP_LOGW(TAG, "arb_insert unique-object overflow=%" PRIu32,
                     distribution->overflow_count);
        }
    }
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
    if (window->program_count != 0u) {
        const program_record_t *program = &window->last_program;
        ESP_LOGI(TAG,
                 "program_push n=%u ptr=%08x words=%08x/%08x/%08x/%08x/%08x ret=%08x slot=%u producer=%u count=%u->%u published=%u seq=%" PRIu32 " drops=%u",
                 (unsigned)window->program_count, (unsigned)program->pointer_raw,
                 (unsigned)program->input_words[0], (unsigned)program->input_words[1],
                 (unsigned)program->input_words[2], (unsigned)program->input_words[3],
                 (unsigned)program->input_words[4], (unsigned)program->return_a0_raw,
                 program->slot, program->producer_after, program->count_before,
                 program->count_after, program->published, program->sequence,
                 (unsigned)atomic_load_explicit(&s_program_ring.dropped,
                                                memory_order_relaxed));
    }
#endif
    if (window->prog_rx_isr_count != 0u) {
        ESP_LOGI(TAG, "program_rx_isr n=%" PRIu32 " arg0=%08" PRIx32 " ret=%08" PRIx32,
                 window->prog_rx_isr_count, window->last_prog_rx_isr.arg0_raw,
                 window->last_prog_rx_isr.return_a0_raw);
    }
    if (window->prog_tx_isr_count != 0u) {
        ESP_LOGI(TAG, "program_tx_isr n=%" PRIu32 " arg0=%08" PRIx32 " ret=%08" PRIx32,
                 window->prog_tx_isr_count, window->last_prog_tx_isr.arg0_raw,
                 window->last_prog_tx_isr.return_a0_raw);
    }
    if (window->prog_skip_isr_count != 0u) {
        ESP_LOGI(TAG, "program_skip_isr n=%" PRIu32 " arg0=%08" PRIx32 " ret=%08" PRIx32,
                 window->prog_skip_isr_count, window->last_prog_skip_isr.arg0_raw,
                 window->last_prog_skip_isr.return_a0_raw);
    }
    if (window->prog_end_isr_count != 0u) {
        ESP_LOGI(TAG, "program_end_isr n=%" PRIu32 " arg0=%08" PRIx32 " ret=%08" PRIx32,
                 window->prog_end_isr_count, window->last_prog_end_isr.arg0_raw,
                 window->last_prog_end_isr.return_a0_raw);
#if CONFIG_C3_CIS_RE_PROGRAM_TRACE
        const program_isr_record_t *end = &window->last_prog_end_isr;
        ESP_LOGI(TAG, "program_end_queue slot=%u consumer=%u count=%u->%u head_retired=%u seq=%" PRIu32,
                 end->slot, end->consumer_after, end->count_before,
                 end->count_after, end->head_retired, end->sequence);
#endif
    }
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
    if (window->arb_remove_count != 0u) {
        const arb_remove_record_t *remove = &window->last_arb_remove;
        ESP_LOGI(TAG,
                 "arb_remove n=%" PRIu32 " target=%08" PRIx32 " mode=%08" PRIx32 " ret=%08" PRIx32,
                 window->arb_remove_count, remove->target_raw,
                 remove->mode_raw, remove->return_a0_raw);
    }
#endif
#if CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE
    ESP_LOGI(TAG,
             "ring drops event=%u frame=%u tx=%u rx=%u hus_timer=%u arb_insert=%u arb_remove=%u prog_rx=%u prog_tx=%u prog_skip=%u prog_end=%u",
             atomic_load_explicit(&s_event_start_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_frame_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_tx_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_rx_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_hus_timer_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_arb_insert_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_arb_remove_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_rx_isr_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_tx_isr_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_skip_isr_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_end_isr_ring.dropped,
                                  memory_order_relaxed));
#else
    ESP_LOGI(TAG,
             "ring drops event=%u frame=%u tx=%u rx=%u hus_timer=%u arb_insert=%u prog_rx=%u prog_tx=%u prog_skip=%u prog_end=%u",
             atomic_load_explicit(&s_event_start_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_frame_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_tx_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_rx_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_hus_timer_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_arb_insert_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_rx_isr_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_tx_isr_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_skip_isr_ring.dropped,
                                  memory_order_relaxed),
             atomic_load_explicit(&s_prog_end_isr_ring.dropped,
                                  memory_order_relaxed));
#endif
}

static void
trace_task(void *arg)
{
    (void)arg;
    uint32_t summary_ticks = 0;
    trace_window_t window = {0};
    ESP_LOGI(TAG, "static ACL trace task started; stock callbacks are forwarded");

    for (;;) {
        drain_records(&window);
        if (++summary_ticks >= 100u) {
            summary_ticks = 0;
            log_window(&window);
            ESP_LOGI(TAG, "trace minimum free stack=%u bytes",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
            window = (trace_window_t){0};
        }
        /* Delay one full RTOS tick so IDLE and the BLE host can run. */
        vTaskDelay(1);
    }
}

void
c3_acl_trace_task_start(void)
{
    if (s_trace_task != NULL) {
        return;
    }

    s_trace_task = xTaskCreateStatic(trace_task, "c3_acl_trace",
                                     sizeof(s_trace_task_stack), NULL,
                                     tskIDLE_PRIORITY + 1,
                                     s_trace_task_stack,
                                     &s_trace_task_tcb);
    if (s_trace_task == NULL) {
        ESP_LOGE(TAG, "static task creation failed");
    }
}

#endif /* CONFIG_C3_CIS_RE_ACL_TRACE */
