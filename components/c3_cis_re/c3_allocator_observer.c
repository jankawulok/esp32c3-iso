#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include "sdkconfig.h"
#include "c3_allocator_observer.h"
#include "c3_task_handoff.h"
#include "c3_llcp_record.h"
#include "c3_llcp_tx_route.h"

#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Raw register signatures: malloc preserves a0=size/a1=selector and returns
 * its pointer in a0; free consumes a0=pointer. Preserve free's return register
 * too; no source-language return contract is claimed. Module relocations and
 * the ROM bodies are documented in notes/llcp_sender_context.md. */
typedef uintptr_t (*raw_malloc_fn)(uint32_t size, uint32_t selector);
typedef uintptr_t (*raw_free_fn)(uintptr_t pointer);
extern uint32_t *r_modules_funcs_p;
extern void __real_ble_con_funcs_reset(void);
#if CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD || CONFIG_C3_CIS_RE_NATIVE_REJECT
extern uint32_t *r_ip_funcs_p;
extern uintptr_t llc_env[];
extern uintptr_t r_llc_llcp_tx_check_hack(uint32_t index);
#endif

static DRAM_ATTR raw_malloc_fn s_malloc;
static DRAM_ATTR raw_free_fn s_free;
static DRAM_ATTR atomic_uint s_installed;
static DRAM_ATTR atomic_uint s_malloc_calls;
static DRAM_ATTR atomic_uint s_free_calls;
static DRAM_ATTR atomic_uint s_llcp_size_calls;
static StaticTask_t s_log_tcb;
static StackType_t s_log_stack[1152u / sizeof(StackType_t)];

#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
/* 24 bytes match the stock allocator's rounding of a 21-byte request.
 * This is application storage, not a reconstructed controller structure. */
static DRAM_ATTR _Alignas(4) uint8_t s_guarded_record[32];
static DRAM_ATTR atomic_uint s_armed_task;
static DRAM_ATTR atomic_uint s_record_owned;
static DRAM_ATTR atomic_uint s_fixed_allocs;
static DRAM_ATTR atomic_uint s_fixed_frees;
static DRAM_ATTR atomic_uint s_selftest_result;
static DRAM_ATTR atomic_uint s_record_role;
static DRAM_ATTR atomic_uint s_record_index;
#if CONFIG_C3_CIS_RE_NATIVE_ABORT_AFTER_PROGRAM
static atomic_uint s_programmed_abort_result;
#endif
static DRAM_ATTR atomic_uint s_ack_seen;
static DRAM_ATTR atomic_uint s_queue_acks;
static DRAM_ATTR atomic_uint s_queue_completed;
static DRAM_ATTR atomic_uint s_queue_cancelled;
static DRAM_ATTR atomic_uint s_last_fixed_free_caller;
static DRAM_ATTR atomic_uint s_local_queue_result;
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
static DRAM_ATTR atomic_uint s_tx_metadata_address;
static DRAM_ATTR atomic_uint s_rsp_permission;

static bool tx_metadata_probe(void)
{
    uint32_t address;
    if (!c3_llcp_tx_route_table((const void *)(uintptr_t)r_llc_llcp_tx_check_hack,
                               0x84u, &address)) return false;
    const volatile uint8_t *table = (const volatile uint8_t *)(uintptr_t)address;
    const unsigned opcodes[] = {2u, 8u, 11u};
    const uint8_t lengths[] = {2u, 9u, 1u};
    const uint8_t masks[] = {0x0fu, 1u, 5u};
    for (unsigned i = 0u; i < 3u; ++i) {
        unsigned offset = opcodes[i] * 12u;
        if (table[offset + 8u] != lengths[i] || table[offset + 9u] != 0u ||
            table[offset + 10u] != masks[i]) return false;
    }
    for (unsigned i = 0u; i < 12u; ++i) {
        uint8_t value = table[0x20u * 12u + i];
        if (i == 10u ? value > 1u : value != 0u) return false;
    }
    atomic_store_explicit(&s_tx_metadata_address, address, memory_order_relaxed);
    atomic_store_explicit(&s_rsp_permission, table[0x20u * 12u + 10u], memory_order_release);
    return true;
}
#endif
static DRAM_ATTR uint32_t s_local_list[2];
static DRAM_ATTR _Alignas(4) uint8_t s_local_rsp[24];
static DRAM_ATTR uint32_t s_local_second[2];
/* ECO3 ROM bodies 40003a98/40003b82 and stock sender call sites:
 * a0=list, a1=node for push; a0=list -> a0=node for pop.
 * Preserve raw register return for push; callers do not interpret it. */
typedef uintptr_t (*raw_list_push_fn)(uintptr_t list, uintptr_t node);
typedef uintptr_t (*raw_list_pop_fn)(uintptr_t list);

static bool local_queue_selftest(uint32_t *table)
{
    const c3_cis_rsp_params_t params = {0x123456u, 0xabcdefu, 0x789au};
    if (table[68u / 4u] != UINT32_C(0x40000c60) ||
        table[64u / 4u] != UINT32_C(0x40000c5c) ||
        !c3_llcp_build_rsp_record(&params, 0u, s_local_rsp, sizeof(s_local_rsp))) {
        return false;
    }
    raw_list_push_fn push = (raw_list_push_fn)(uintptr_t)table[68u / 4u];
    raw_list_pop_fn pop = (raw_list_pop_fn)(uintptr_t)table[64u / 4u];
    s_local_list[0] = 0u;
    s_local_list[1] = 0u;
    s_local_second[0] = UINT32_MAX;
    s_local_second[1] = UINT32_C(0xa55aa55a);
    (void)push((uintptr_t)s_local_list, (uintptr_t)s_local_rsp);
    (void)push((uintptr_t)s_local_list, (uintptr_t)s_local_second);
    if (s_local_list[0] != (uintptr_t)s_local_rsp ||
        s_local_list[1] != (uintptr_t)s_local_second ||
        s_local_second[0] != 0u ||
        pop((uintptr_t)s_local_list) != (uintptr_t)s_local_rsp ||
        pop((uintptr_t)s_local_list) != (uintptr_t)s_local_second ||
        pop((uintptr_t)s_local_list) != 0u ||
        s_local_list[0] != 0u || s_local_list[1] != 0u ||
        s_local_second[1] != UINT32_C(0xa55aa55a)) {
        return false;
    }
    /* The list owns only offset zero. Response bytes must survive unchanged. */
    const uint8_t expected[14] = {
        0, 0, 0, 0, 9, 0x20, 0x56, 0x34, 0x12,
        0xef, 0xcd, 0xab, 0x9a, 0x78,
    };
    for (unsigned i = 0u; i < sizeof(expected); ++i) {
        if (s_local_rsp[4u + i] != expected[i]) return false;
    }
    return true;
}
#if CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD
typedef uintptr_t (*raw_tx_check_fn)(uint32_t index);
/* Archive hack body has the same observed index-only register ABI. */
static DRAM_ATTR raw_tx_check_fn s_tx_check;
static DRAM_ATTR atomic_uint s_hold_installed;
static DRAM_ATTR atomic_uint s_hold_calls;
static DRAM_ATTR atomic_uint s_hold_candidate;

static IRAM_ATTR uintptr_t hold_reserved_head(uint32_t index)
{
    if (index < 10u &&
        atomic_load_explicit(&s_record_owned, memory_order_acquire) != 0u &&
        atomic_load_explicit(&s_record_role, memory_order_relaxed) == 1u) {
        uintptr_t env = llc_env[index];
        if (env != 0u && *(const volatile uintptr_t *)(env + 40u) ==
                          (uintptr_t)(s_guarded_record + 4u)) {
            atomic_fetch_add_explicit(&s_hold_calls, 1u, memory_order_relaxed);
            return 0u; /* Inspected sender/confirmation callers ignore result. */
        }
    }
    return s_tx_check(index);
}
#endif

static IRAM_ATTR bool reserve_record(void)
{
    if (xPortInIsrContext() ||
        atomic_load_explicit(&s_record_owned, memory_order_acquire) != 0u ||
        atomic_load_explicit(&s_armed_task, memory_order_acquire) != 0u) {
        return false;
    }
    atomic_store_explicit(&s_armed_task,
                          (uint32_t)(uintptr_t)xTaskGetCurrentTaskHandle(),
                          memory_order_release);
    return true;
}
#endif

static IRAM_ATTR uintptr_t observe_malloc(uint32_t size, uint32_t selector)
{
#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
    uint32_t armed_task = atomic_load_explicit(&s_armed_task, memory_order_acquire);
    if (armed_task != 0u && !xPortInIsrContext() &&
        armed_task == (uint32_t)(uintptr_t)xTaskGetCurrentTaskHandle() &&
        selector == 2u &&
        ((atomic_load_explicit(&s_record_role, memory_order_relaxed) == 0u && size == 21u) ||
         (atomic_load_explicit(&s_record_role, memory_order_relaxed) == 1u &&
          (size == 14u || size == 15u)))) {
        atomic_store_explicit(&s_armed_task, 0u, memory_order_release);
        atomic_store_explicit(&s_record_owned, 1u, memory_order_release);
        atomic_fetch_add_explicit(&s_fixed_allocs, 1u, memory_order_relaxed);
        return (uintptr_t)(s_guarded_record + 4u);
    }
#endif
    uintptr_t result = s_malloc(size, selector);
    atomic_fetch_add_explicit(&s_malloc_calls, 1u, memory_order_relaxed);
    if (size == 21u && selector == 2u) {
        atomic_fetch_add_explicit(&s_llcp_size_calls, 1u, memory_order_relaxed);
    }
    return result;
}

static IRAM_ATTR uintptr_t observe_free(uintptr_t pointer)
{
#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
    if (pointer == (uintptr_t)(s_guarded_record + 4u)) {
        atomic_store_explicit(&s_last_fixed_free_caller,
                              (uint32_t)(uintptr_t)__builtin_return_address(0),
                              memory_order_relaxed);
        /* Never send application storage to the stock heap, even on error. */
        if (atomic_load_explicit(&s_record_owned, memory_order_acquire) != 1u) {
            atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
        } else {
            for (unsigned i = 0u; i < 4u; ++i) {
                if (s_guarded_record[i] != 0xa5u || s_guarded_record[28u + i] != 0xa5u) {
                    atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
                }
            }
            if (atomic_load_explicit(&s_record_role, memory_order_relaxed) != 0u) {
                atomic_fetch_add_explicit(
                    atomic_load_explicit(&s_ack_seen, memory_order_relaxed)
                        ? &s_queue_completed : &s_queue_cancelled,
                    1u, memory_order_relaxed);
            }
            atomic_fetch_add_explicit(&s_fixed_frees, 1u, memory_order_relaxed);
            atomic_store_explicit(&s_record_owned, 0u, memory_order_release);
        }
        return 0u;
    }
#endif
    atomic_fetch_add_explicit(&s_free_calls, 1u, memory_order_relaxed);
    return s_free(pointer);
}

void __wrap_ble_con_funcs_reset(void)
{
    uint32_t *table;
    __real_ble_con_funcs_reset();
    table = r_modules_funcs_p;
    if (table == NULL || table[0x120u / 4u] == 0u || table[0x110u / 4u] == 0u) {
        atomic_store_explicit(&s_installed, 0u, memory_order_release);
        return;
    }
    /* ECO3 linker entries, verified in the linked ELF. Refuse any unexpected
     * replacement instead of assuming its calling convention or ownership. */
    if ((table[0x120u / 4u] != UINT32_C(0x40000e14) &&
         table[0x120u / 4u] != (uint32_t)(uintptr_t)observe_malloc) ||
        (table[0x110u / 4u] != UINT32_C(0x40000e04) &&
         table[0x110u / 4u] != (uint32_t)(uintptr_t)observe_free)) {
        atomic_store_explicit(&s_installed, 0u, memory_order_release);
        return;
    }
    if (table[0x120u / 4u] != (uint32_t)(uintptr_t)observe_malloc) {
        s_malloc = (raw_malloc_fn)(uintptr_t)table[0x120u / 4u];
    }
    if (table[0x110u / 4u] != (uint32_t)(uintptr_t)observe_free) {
        s_free = (raw_free_fn)(uintptr_t)table[0x110u / 4u];
    }
    table[0x120u / 4u] = (uint32_t)(uintptr_t)observe_malloc;
    table[0x110u / 4u] = (uint32_t)(uintptr_t)observe_free;
    atomic_store_explicit(&s_installed, 1u, memory_order_release);
#if CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD
    atomic_store_explicit(&s_hold_candidate,
                          r_ip_funcs_p == NULL ? 0u : r_ip_funcs_p[0x5b8u / 4u],
                          memory_order_relaxed);
    if (r_ip_funcs_p != NULL &&
        (r_ip_funcs_p[0x5b8u / 4u] == UINT32_C(0x40000f58) ||
         r_ip_funcs_p[0x5b8u / 4u] == (uint32_t)(uintptr_t)r_llc_llcp_tx_check_hack)) {
        s_tx_check = (raw_tx_check_fn)(uintptr_t)r_ip_funcs_p[0x5b8u / 4u];
        r_ip_funcs_p[0x5b8u / 4u] = (uint32_t)(uintptr_t)hold_reserved_head;
        atomic_store_explicit(&s_hold_installed, 1u, memory_order_release);
    } else if (r_ip_funcs_p == NULL || r_ip_funcs_p[0x5b8u / 4u] !=
               (uint32_t)(uintptr_t)hold_reserved_head) {
        atomic_store_explicit(&s_hold_installed, 0u, memory_order_release);
    }
#endif
}

static void log_task(void *arg)
{
    (void)arg;
#if CONFIG_C3_CIS_RE_NATIVE_CANCEL_PROBE || CONFIG_C3_CIS_RE_NATIVE_ABORT_PROBE
    uint32_t observed_generation = 0u;
    uint32_t requested_generation = 0u;
    TickType_t first_observed = 0u;
#endif
    for (;;) {
#if CONFIG_C3_CIS_RE_NATIVE_ABORT_AFTER_PROGRAM
        ESP_LOGI("c3_fixed_record", "programmed_abort_result=%u",
                 (unsigned)atomic_load_explicit(&s_programmed_abort_result, memory_order_acquire));
#endif
#if CONFIG_C3_CIS_RE_NATIVE_CANCEL_PROBE || CONFIG_C3_CIS_RE_NATIVE_ABORT_PROBE
        uint32_t generation = atomic_load_explicit(&s_fixed_allocs, memory_order_acquire);
        if (atomic_load_explicit(&s_record_owned, memory_order_acquire) == 1u &&
            atomic_load_explicit(&s_record_role, memory_order_relaxed) == 1u &&
            atomic_load_explicit(&s_hold_calls, memory_order_relaxed) != 0u) {
            if (generation != observed_generation) {
                observed_generation = generation;
                first_observed = xTaskGetTickCount();
            } else if (generation != requested_generation &&
                       (TickType_t)(xTaskGetTickCount() - first_observed) >= pdMS_TO_TICKS(5000)) {
#if CONFIG_C3_CIS_RE_NATIVE_ABORT_PROBE
                if (c3_task_handoff_abort_acl(
#else
                if (c3_task_handoff_cancel_pending(
#endif
                        atomic_load_explicit(&s_record_index, memory_order_relaxed), generation)) {
                    requested_generation = generation;
                }
            }
        }
#endif
#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
        if (atomic_load_explicit(&s_selftest_result, memory_order_acquire) == 2u) {
            ESP_LOGE("c3_fixed_record", "selftest failed; stop for analysis");
            abort();
        }
        ESP_LOGI("c3_fixed_record", "selftest=%u alloc=%u free=%u owned=%u armed=%u",
                 (unsigned)atomic_load_explicit(&s_selftest_result, memory_order_acquire),
                 (unsigned)atomic_load_explicit(&s_fixed_allocs, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_fixed_frees, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_record_owned, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_armed_task, memory_order_relaxed));
        ESP_LOGI("c3_fixed_record", "queue_ack=%u completed=%u cancelled=%u free_caller=0x%08x",
                 (unsigned)atomic_load_explicit(&s_queue_acks, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_queue_completed, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_queue_cancelled, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_last_fixed_free_caller, memory_order_relaxed));
        ESP_LOGI("c3_fixed_record", "local_queue=%u",
                 (unsigned)atomic_load_explicit(&s_local_queue_result, memory_order_acquire));
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
        ESP_LOGI("c3_fixed_record", "tx_metadata=0x%08x rsp_permission=%u",
                 (unsigned)atomic_load_explicit(&s_tx_metadata_address, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_rsp_permission, memory_order_acquire));
#endif
#if CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD
        ESP_LOGI("c3_fixed_record", "hold_installed=%u held=%u candidate=0x%08x",
                 (unsigned)atomic_load_explicit(&s_hold_installed, memory_order_acquire),
                 (unsigned)atomic_load_explicit(&s_hold_calls, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_hold_candidate, memory_order_relaxed));
#endif
#endif
        ESP_LOGI("c3_alloc_observe", "installed=%u malloc=%u free=%u size21_selector2=%u stack_free=%u",
                 (unsigned)atomic_load_explicit(&s_installed, memory_order_acquire),
                 (unsigned)atomic_load_explicit(&s_malloc_calls, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_free_calls, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_llcp_size_calls, memory_order_relaxed),
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

#if CONFIG_C3_CIS_RE_FIXED_RECORD_REJECT
/* Same raw builder ABI already validated in c3_llcp_hook.c. */
extern void r_llc_ll_reject_ind_pdu_send(uint32_t index, uint32_t opcode,
                                         uint32_t error, uintptr_t callback);

static void fixed_reject_ack(uint32_t index, uint32_t opcode)
{
    (void)index;
    uint32_t role = atomic_load_explicit(&s_record_role, memory_order_relaxed);
    if ((role == 1u && opcode != 0x11u && opcode != 0x0du) ||
        (role == 2u && opcode != 0x20u) || (role != 1u && role != 2u)) {
        atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
        return;
    }
    atomic_store_explicit(&s_ack_seen, 1u, memory_order_relaxed);
    atomic_fetch_add_explicit(&s_queue_acks, 1u, memory_order_relaxed);
}
#endif

bool c3_allocator_fixed_reject(uint32_t llc_index)
{
#if CONFIG_C3_CIS_RE_FIXED_RECORD_REJECT
#if CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD
    if (atomic_load_explicit(&s_hold_installed, memory_order_acquire) != 1u) {
        atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
        return false;
    }
#endif
    if (xPortInIsrContext() ||
        (uintptr_t)xTaskGetCurrentTaskHandle() != c3_task_handoff_probe_task_handle() ||
        atomic_load_explicit(&s_selftest_result, memory_order_acquire) != 1u ||
        atomic_load_explicit(&s_record_owned, memory_order_acquire) != 0u ||
        atomic_load_explicit(&s_armed_task, memory_order_acquire) != 0u) {
        return false;
    }
    for (unsigned i = 0u; i < sizeof(s_guarded_record); ++i) {
        s_guarded_record[i] = 0xa5u;
    }
    atomic_store_explicit(&s_record_role, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_ack_seen, 0u, memory_order_relaxed);
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
    uint32_t *table = r_modules_funcs_p;
    uint32_t *ip = r_ip_funcs_p;
    if (llc_index >= 10u || llc_env[llc_index] == 0u || table == NULL || ip == NULL ||
        table[68u / 4u] != UINT32_C(0x40000c60) ||
        table[0x110u / 4u] != (uint32_t)(uintptr_t)observe_free) {
        return false;
    }
    uintptr_t tx = ip[0x5b8u / 4u];
#if CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD
    if (tx != (uintptr_t)hold_reserved_head) return false;
#else
    if (tx != (uintptr_t)r_llc_llcp_tx_check_hack) return false;
#endif
    /* The baseline's observed normal selector is zero. Other states need
     * their own ownership/timing evidence before native submission. */
    uintptr_t env = llc_env[llc_index];
    if ((*(const volatile uint8_t *)(env + 68u) & 0x0cu) != 0u) return false;
    uint8_t *record = s_guarded_record + 4u;
    for (unsigned i = 0u; i < 15u; ++i) record[i] = 0u;
    uint32_t ack = (uint32_t)(uintptr_t)fixed_reject_ack;
    for (unsigned i = 0u; i < 4u; ++i) record[4u + i] = (uint8_t)(ack >> (8u * i));
    /* Controlled peer advertises Extended Reject Indication; the prior
     * stock builder selected this same three-byte response. Legacy reject
     * was acknowledged but did not terminate this peer's CIS procedure. */
    record[8] = 3u;
    record[9] = 0x11u;
    record[10] = 0x1fu;
    record[11] = 0x1au;
    atomic_store_explicit(&s_record_index, llc_index, memory_order_relaxed);
    atomic_fetch_add_explicit(&s_fixed_allocs, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_record_owned, 1u, memory_order_release);
    (void)((raw_list_push_fn)(uintptr_t)table[68u / 4u])(env + 40u, (uintptr_t)record);
    (void)((uintptr_t (*)(uint32_t))tx)(llc_index);
#if CONFIG_C3_CIS_RE_NATIVE_ABORT_AFTER_PROGRAM
    uint32_t generation = atomic_load_explicit(&s_fixed_allocs, memory_order_relaxed);
    if (atomic_load_explicit(&s_record_owned, memory_order_acquire) == 1u &&
        (*(const volatile uint16_t *)(env + 66u) & 2u) != 0u) {
        bool requested = c3_allocator_native_abort_acl(llc_index, generation);
        atomic_store_explicit(&s_programmed_abort_result, requested ? 1u : 2u,
                              memory_order_release);
    } else {
        /* TX-check did not transfer ownership, or completion already won. */
        atomic_store_explicit(&s_programmed_abort_result, 3u, memory_order_release);
    }
#endif
    return true;
#else
    if (!reserve_record()) {
        return false;
    }
    r_llc_ll_reject_ind_pdu_send(llc_index, 0x1fu, 0x1au,
                                (uintptr_t)fixed_reject_ack);
    if (atomic_load_explicit(&s_armed_task, memory_order_acquire) != 0u) {
        atomic_store_explicit(&s_armed_task, 0u, memory_order_release);
        atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
        return false;
    }
    return true;
#endif
#else
    (void)llc_index;
    return false;
#endif
}

bool c3_allocator_native_cancel_pending(uint32_t llc_index, uint32_t generation)
{
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
    uint32_t *table = r_modules_funcs_p;
    if (xPortInIsrContext() || llc_index >= 10u || table == NULL ||
        (uintptr_t)xTaskGetCurrentTaskHandle() != c3_task_handoff_probe_task_handle() ||
        atomic_load_explicit(&s_selftest_result, memory_order_acquire) != 1u ||
        atomic_load_explicit(&s_record_owned, memory_order_acquire) != 1u ||
        atomic_load_explicit(&s_fixed_allocs, memory_order_relaxed) != generation ||
        atomic_load_explicit(&s_record_index, memory_order_relaxed) != llc_index ||
        atomic_load_explicit(&s_record_role, memory_order_relaxed) == 0u ||
        table[64u / 4u] != UINT32_C(0x40000c5c) ||
        table[0x110u / 4u] != (uint32_t)(uintptr_t)observe_free ||
        llc_env[llc_index] == 0u) return false;
    uintptr_t env = llc_env[llc_index];
    uintptr_t record = (uintptr_t)(s_guarded_record + 4u);
    if ((*(const volatile uint16_t *)(env + 66u) & 2u) != 0u ||
        *(const volatile uintptr_t *)(env + 40u) != record ||
        *(const volatile uintptr_t *)(env + 44u) != record ||
        *(const volatile uintptr_t *)record != 0u) return false;
    uintptr_t popped = ((raw_list_pop_fn)(uintptr_t)table[64u / 4u])(env + 40u);
    if (popped != record) {
        atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
        return false;
    }
    (void)((raw_free_fn)(uintptr_t)table[0x110u / 4u])(popped);
    return atomic_load_explicit(&s_record_owned, memory_order_acquire) == 0u;
#else
    (void)llc_index; (void)generation;
    return false;
#endif
}

bool c3_allocator_native_abort_acl(uint32_t llc_index, uint32_t generation)
{
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
    uint32_t *ip = r_ip_funcs_p;
    if (xPortInIsrContext() || llc_index >= 10u || ip == NULL ||
        (uintptr_t)xTaskGetCurrentTaskHandle() != c3_task_handoff_probe_task_handle() ||
        atomic_load_explicit(&s_selftest_result, memory_order_acquire) != 1u ||
        atomic_load_explicit(&s_record_owned, memory_order_acquire) != 1u ||
        atomic_load_explicit(&s_fixed_allocs, memory_order_relaxed) != generation ||
        atomic_load_explicit(&s_record_index, memory_order_relaxed) != llc_index ||
        atomic_load_explicit(&s_record_role, memory_order_relaxed) == 0u ||
        ip[0x55cu / 4u] != UINT32_C(0x40000ed0) || llc_env[llc_index] == 0u)
        return false;
    uintptr_t env = llc_env[llc_index];
    uintptr_t record = (uintptr_t)(s_guarded_record + 4u);
    if (*(const volatile uint8_t *)(env + 73u) != 0u ||
        *(const volatile uintptr_t *)(env + 40u) != record ||
        *(const volatile uintptr_t *)(env + 44u) != record ||
        *(const volatile uintptr_t *)record != 0u) return false;
    /* llc_hci.o:lld_acl_rx_ind_handler_hack uses a0=index,a1=MIC failure,
     * a2=1. ROM 4000d86c forwards a2 to IP+0x3b4 (LLD stop), retains
     * reason at env+70, marks env+73 and updates LLC state. Return ignored.
     * Use LL response timeout for this deliberate expiry experiment. */
    ((void (*)(uint32_t, uint32_t, uint32_t))(uintptr_t)ip[0x55cu / 4u])(
        llc_index, 0x22u, 1u);
    return true;
#else
    (void)llc_index; (void)generation;
    return false;
#endif
}

bool c3_allocator_native_rsp(uint32_t llc_index,
                             const c3_cis_req_params_t *request,
                             const c3_cis_rsp_params_t *response,
                             uint32_t conn_interval_us)
{
#if CONFIG_C3_CIS_RE_NATIVE_REJECT && !CONFIG_C3_CIS_RE_FIXED_RECORD_HOLD
    uint32_t *table = r_modules_funcs_p;
    uint32_t *ip = r_ip_funcs_p;
    if (xPortInIsrContext() || llc_index >= 10u ||
        (uintptr_t)xTaskGetCurrentTaskHandle() != c3_task_handoff_probe_task_handle() ||
        atomic_load_explicit(&s_selftest_result, memory_order_acquire) != 1u ||
        atomic_load_explicit(&s_record_owned, memory_order_acquire) != 0u ||
        atomic_load_explicit(&s_armed_task, memory_order_acquire) != 0u ||
        table == NULL || ip == NULL || llc_env[llc_index] == 0u ||
        table[68u / 4u] != UINT32_C(0x40000c60) ||
        table[0x110u / 4u] != (uint32_t)(uintptr_t)observe_free ||
        ip[0x5b8u / 4u] != (uintptr_t)r_llc_llcp_tx_check_hack ||
        c3_cis_validate_request(request) != C3_CIS_OK ||
        response == NULL || !tx_metadata_probe() ||
        atomic_load_explicit(&s_rsp_permission, memory_order_acquire) != 1u) return false;
    uintptr_t env = llc_env[llc_index];
    if ((*(const volatile uint8_t *)(env + 68u) & 0x0cu) != 0u ||
        (*(const volatile uint16_t *)(env + 66u) & 2u) != 0u ||
        *(const volatile uintptr_t *)(env + 40u) != 0u ||
        *(const volatile uintptr_t *)(env + 44u) != 0u) return false;
    /* Existing probe's recovered a0 index -> a0 counter register ABI. */
    register uint32_t current __asm__("a0") = llc_index;
    __asm__ volatile ("call r_lld_con_event_counter_get" : "+r" (current) : :
                      "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                      "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    uint16_t lead = (uint16_t)(response->conn_event_count - (uint16_t)current);
    /* Conservative experiment policy, not a protocol minimum. Empty queue
     * still does not establish a bound on stock retransmission lifetime. */
    if (lead < 2u || lead > 16u ||
        !c3_cis_rsp_admission_check(request, response, conn_interval_us,
                                    (uint16_t)current, 8192u)) return false;
    for (unsigned i = 0u; i < sizeof(s_guarded_record); ++i) s_guarded_record[i] = 0xa5u;
    uint8_t *record = s_guarded_record + 4u;
    if (!c3_llcp_build_rsp_record(response, (uint32_t)(uintptr_t)fixed_reject_ack,
                                  record, 24u)) return false;
    atomic_store_explicit(&s_record_role, 2u, memory_order_relaxed);
    atomic_store_explicit(&s_ack_seen, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_record_index, llc_index, memory_order_relaxed);
    atomic_fetch_add_explicit(&s_fixed_allocs, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_record_owned, 1u, memory_order_release);
    (void)((raw_list_push_fn)(uintptr_t)table[68u / 4u])(env + 40u, (uintptr_t)record);
    (void)((uintptr_t (*)(uint32_t))(uintptr_t)ip[0x5b8u / 4u])(llc_index);
    return true;
#else
    (void)llc_index; (void)request; (void)response; (void)conn_interval_us;
    return false;
#endif
}

void c3_allocator_fixed_record_selftest(void)
{
#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
    uint32_t *table = r_modules_funcs_p;
    if (xPortInIsrContext() || table == NULL ||
        atomic_load_explicit(&s_installed, memory_order_acquire) != 1u ||
        table[0x120u / 4u] != (uint32_t)(uintptr_t)observe_malloc ||
        table[0x110u / 4u] != (uint32_t)(uintptr_t)observe_free) {
        atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
        return;
    }
    for (unsigned round = 0u; round < 2u; ++round) {
        uintptr_t pointer;
        for (unsigned i = 0u; i < sizeof(s_guarded_record); ++i) {
            s_guarded_record[i] = 0xa5u;
        }
        if (!reserve_record()) {
            atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
            return;
        }
        pointer = ((raw_malloc_fn)(uintptr_t)table[0x120u / 4u])(21u, 2u);
        if (pointer != (uintptr_t)(s_guarded_record + 4u)) {
            atomic_store_explicit(&s_armed_task, 0u, memory_order_release);
            atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
            return;
        }
        /* Busy reservations must be rejected without another allocator call. */
        if (reserve_record()) {
            atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
            return;
        }
        for (unsigned i = 0u; i < 21u; ++i) {
            ((uint8_t *)pointer)[i] = (uint8_t)(i + round);
        }
        (void)((raw_free_fn)(uintptr_t)table[0x110u / 4u])(pointer);
        for (unsigned i = 0u; i < sizeof(s_guarded_record); ++i) {
            uint8_t expected = (i >= 4u && i < 25u)
                                   ? (uint8_t)(i - 4u + round) : 0xa5u;
            if (s_guarded_record[i] != expected) {
                atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
                return;
            }
        }
        if (atomic_load_explicit(&s_record_owned, memory_order_acquire) != 0u ||
            atomic_load_explicit(&s_armed_task, memory_order_acquire) != 0u) {
            atomic_store_explicit(&s_selftest_result, 2u, memory_order_release);
            return;
        }
    }
    bool queue_ok = local_queue_selftest(table);
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
    queue_ok = queue_ok && tx_metadata_probe();
#endif
    atomic_store_explicit(&s_local_queue_result, queue_ok ? 1u : 2u, memory_order_release);
    atomic_store_explicit(&s_selftest_result, queue_ok ? 1u : 2u, memory_order_release);
#endif
}

void c3_allocator_observer_start(void)
{
    if (xTaskCreateStatic(log_task, "c3_alloc_log", sizeof(s_log_stack), NULL,
                          tskIDLE_PRIORITY + 1u, s_log_stack, &s_log_tcb) == NULL) {
        ESP_LOGE("c3_alloc_observe", "static logger task creation failed");
    }
}
