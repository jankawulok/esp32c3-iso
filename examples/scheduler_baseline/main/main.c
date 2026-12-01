#include <string.h>
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "esp_cpu.h"
#include "riscv/csr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "nvs_flash.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupts.h"
#include "soc/soc.h"
#include "c3_sched_routes.h"
#include "c3_sched_alarm_native.h"
#include "c3_sched_alarm.h"
#include "c3_iso_arbiter_shadow.h"
#include "c3_sched_native_event.h"
#include "c3_sched_timer_native.h"
#if C3_SAMPLE_SCHED_LIVE_ACL
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#endif
#if C3_SAMPLE_ACL_HOOK_TRACE
#include "c3_acl_trace.h"
#endif

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Scheduler baseline requires controller modem sleep disabled"
#endif

static const char *TAG = "scheduler_baseline";
static portMUX_TYPE probe_mux = portMUX_INITIALIZER_UNLOCKED;
static c3_sched_route_capture_t first_routes, last_routes;

static uint32_t bluetooth_sources(void)
{
    const uint32_t mask = (1u << ETS_BT_MAC_INTR_SOURCE) |
        (1u << ETS_BT_BB_INTR_SOURCE) | (1u << ETS_BT_BB_NMI_SOURCE) |
        (1u << ETS_RWBT_INTR_SOURCE) | (1u << ETS_RWBT_NMI_SOURCE) |
        (1u << ETS_RWBLE_INTR_SOURCE) | (1u << ETS_RWBLE_NMI_SOURCE);
    return *(volatile const uint32_t *)INTERRUPT_CORE0_INTR_STATUS_0_REG & mask;
}

typedef struct {
    uint32_t enabled;
    uint8_t ble_irq, ble_nmi, bb_nmi;
} bluetooth_irq_routes_t;

static bluetooth_irq_routes_t bluetooth_irq_routes(void)
{
    return (bluetooth_irq_routes_t){
        .enabled = REG_READ(INTERRUPT_CORE0_CPU_INT_ENABLE_REG),
        .ble_irq = REG_READ(INTERRUPT_CORE0_RWBLE_IRQ_MAP_REG) & INTERRUPT_CORE0_RWBLE_IRQ_MAP_M,
        .ble_nmi = REG_READ(INTERRUPT_CORE0_RWBLE_NMI_MAP_REG) & INTERRUPT_CORE0_RWBLE_NMI_MAP_M,
        .bb_nmi = REG_READ(INTERRUPT_CORE0_BT_BB_NMI_MAP_REG) & INTERRUPT_CORE0_BT_BB_NMI_MAP_M,
    };
}

static void log_irq_routes(const char *phase, bluetooth_irq_routes_t routes)
{
    ESP_LOGI(TAG, "%s CPU IRQ enabled=%08lx BLE IRQ=%u BLE NMI=%u BB NMI=%u",
             phase, (unsigned long)routes.enabled, routes.ble_irq, routes.ble_nmi, routes.bb_nmi);
}

/* Same read-only predicate used by the pinned stock disable path. */
extern bool btdm_power_state_active(void);

typedef struct {
    uint32_t irq_before, irq_after;
    uint8_t queue[3], hook[4];
    bool awake, mie_clear, captured, hs_disabled, hus_disabled, hook_read;
    bool roots_empty, controls_idle;
    _Alignas(4) uint16_t controls[16];
} baseline_receipt_t;

static bool idle_sample(c3_sched_route_capture_t *routes, baseline_receipt_t *receipt, bool after_adv)
{
    c3_sched_startup_image_t publication;
    c3_sched_clock_routes_t clock;
    c3_sched_alarm_readback_t hs;
    c3_sched_timer_readback_t hus;
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};
    portENTER_CRITICAL(&probe_mux);
    unsigned saved_mie = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    receipt->awake = btdm_power_state_active();
    receipt->mie_clear = !(RV_READ_CSR(mstatus) & MSTATUS_MIE);
    if (!receipt->awake) {
        RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
        portEXIT_CRITICAL(&probe_mux);
        return false;
    }
    receipt->irq_before = c3_sched_startup_ble_irq_status() | bluetooth_sources();
    receipt->captured = c3_sched_route_table_capture(routes) &&
        c3_sched_startup_image_capture(&publication) &&
        c3_sched_startup_clock_routes(&clock) &&
        c3_sched_program_indices_capture(receipt->queue) &&
        c3_sched_startup_program_controls(receipt->controls) &&
        c3_sched_alarm_native_readback(NULL, &hs) &&
        c3_sched_timer_native_readback(NULL, &hus);
    if (receipt->captured) {
        receipt->hs_disabled = c3_sched_alarm_readback_matches(&hs, UINT32_MAX);
        receipt->hus_disabled = c3_sched_timer_readback_matches(&hus, disabled);
        if (routes->image.words[0x860 / 4] == 0x40001ce0u) {
            const volatile uint8_t *hook = (const volatile uint8_t *)0x40001ce0u;
            for (size_t i = 0; i < sizeof receipt->hook; ++i) {
                receipt->hook[i] = hook[i];
            }
            receipt->hook_read = true;
        }
    }
    receipt->irq_after = c3_sched_startup_ble_irq_status() | bluetooth_sources();
    receipt->awake = btdm_power_state_active();
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
    portEXIT_CRITICAL(&probe_mux);
    if (!receipt->captured || !receipt->awake || !receipt->mie_clear ||
        receipt->irq_before || receipt->irq_after || receipt->queue[2] ||
        receipt->queue[0] != receipt->queue[1] || (after_adv && receipt->queue[0] != 5) ||
        !receipt->hs_disabled || !receipt->hus_disabled) {
        return false;
    }
    const uint8_t zeros[20] = {0};
    receipt->roots_empty = !memcmp(publication.arbiter, zeros, sizeof publication.arbiter) &&
        !memcmp(publication.auxiliary.alarm, zeros, sizeof publication.auxiliary.alarm) &&
        !memcmp(publication.auxiliary.plan, zeros, sizeof publication.auxiliary.plan);
    receipt->controls_idle = true;
    for (size_t i = 0; i < sizeof receipt->controls / sizeof receipt->controls[0]; ++i) {
        if (receipt->controls[i] != (after_adv && i < 5 ? 0x281a : 0x0018)) {
            receipt->controls_idle = false;
            break;
        }
    }
    return receipt->roots_empty && receipt->controls_idle;
}

static void log_receipt(const char *sample, const baseline_receipt_t *r)
{
    ESP_LOGI(TAG, "%s awake=%d mie_clear=%d captured=%d irq=%08lx/%08lx queue=%u/%u/%u "
             "timers_disabled=%d/%d roots_empty=%d controls_idle=%d hook_read=%d hook_bytes=%02x%02x%02x%02x",
             sample, r->awake, r->mie_clear, r->captured,
             (unsigned long)r->irq_before, (unsigned long)r->irq_after,
             r->queue[0], r->queue[1], r->queue[2], r->hs_disabled, r->hus_disabled,
             r->roots_empty, r->controls_idle, r->hook_read, r->hook[0], r->hook[1], r->hook[2], r->hook[3]);
}

#if C3_SAMPLE_SCHED_CHANGED_ROUTE
static bool planner_irq_mask_valid(bluetooth_irq_routes_t before)
{
    const bluetooth_irq_routes_t current = bluetooth_irq_routes();
    return current.ble_irq == before.ble_irq && current.ble_nmi == before.ble_nmi &&
        current.bb_nmi == before.bb_nmi && current.enabled == (before.enabled & ~(1u << 8)) &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status();
}
#endif

#if C3_SAMPLE_SCHED_TABLE_SWAP
extern uintptr_t *r_ip_funcs_p;
static c3_sched_route_image_t identical_table;

static bool live_matches(const volatile uintptr_t *table)
{
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        if (table[i] != identical_table.words[i]) {
            return false;
        }
    }
    return true;
}

static bool swap_window_idle(void)
{
    c3_sched_alarm_readback_t hs;
    c3_sched_timer_readback_t hus;
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX};
    uint8_t queue[3];
    return !(RV_READ_CSR(mstatus) & MSTATUS_MIE) &&
        xTaskGetSchedulerState() == taskSCHEDULER_SUSPENDED &&
        btdm_power_state_active() && !bluetooth_sources() &&
        !c3_sched_startup_ble_irq_status() &&
        c3_sched_program_indices_capture(queue) && !queue[2] && queue[0] == queue[1] &&
        c3_sched_alarm_native_readback(NULL, &hs) &&
        c3_sched_alarm_readback_matches(&hs, UINT32_MAX) &&
        c3_sched_timer_native_readback(NULL, &hus) &&
        c3_sched_timer_readback_matches(&hus, disabled) &&
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE);
}

static bool probe_table_swap(const c3_sched_route_capture_t *baseline)
{
    if (configNUMBER_OF_CORES != 1 || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING ||
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        return false;
    }
    identical_table = baseline->image;
    uintptr_t *volatile *cell = &r_ip_funcs_p;
    uintptr_t *stock = (uintptr_t *)baseline->ip_table;
    vTaskSuspendAll();
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    const uint32_t irq8 = 1u << 8;
    const bluetooth_irq_routes_t before = bluetooth_irq_routes();
    bool ok = before.ble_irq == 8 && before.ble_nmi == 0 &&
        before.bb_nmi == 0 && (before.enabled & irq8) &&
        *cell == stock && swap_window_idle() && live_matches(stock);
    if (ok) {
        esp_cpu_intr_disable(irq8);
        const bluetooth_irq_routes_t masked = bluetooth_irq_routes();
        ok = masked.enabled == (before.enabled & ~irq8) &&
            masked.ble_irq == before.ble_irq && masked.ble_nmi == before.ble_nmi &&
            masked.bb_nmi == before.bb_nmi && swap_window_idle();
        if (ok) {
            uintptr_t *copy = (uintptr_t *)identical_table.words;
            *cell = copy;
            __asm__ volatile("fence rw,rw" ::: "memory");
            const bluetooth_irq_routes_t published = bluetooth_irq_routes();
            ok = *cell == copy && live_matches(*cell) &&
                published.enabled == masked.enabled &&
                published.ble_irq == masked.ble_irq && published.ble_nmi == masked.ble_nmi &&
                published.bb_nmi == masked.bb_nmi && swap_window_idle();
            *cell = stock;
            __asm__ volatile("fence rw,rw" ::: "memory");
            if (*cell != stock || !live_matches(stock) || !swap_window_idle()) {
                __builtin_trap();
            }
        }
        esp_cpu_intr_enable(irq8);
        const bluetooth_irq_routes_t restored = bluetooth_irq_routes();
        if (restored.enabled != before.enabled || restored.ble_irq != before.ble_irq ||
            restored.ble_nmi != before.ble_nmi || restored.bb_nmi != before.bb_nmi) {
            __builtin_trap();
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    (void)xTaskResumeAll();
    return ok && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}
#endif

#if C3_SAMPLE_SCHED_CHANGED_ROUTE
extern uintptr_t *r_ip_funcs_p;
static uintptr_t changed_table[C3_SCHED_ROUTE_IMAGE_WORDS];
static volatile unsigned changed_calls;

static uint32_t IRAM_ATTR remove_null(uintptr_t node)
{
    if (node != 0 || changed_calls != 0) {
        __builtin_trap();
    }
    ++changed_calls;
    return 0;
}

static uint32_t invoke_remove_null(uintptr_t entry)
{
    register uintptr_t a0 __asm__("a0") = 0;
    __asm__ volatile("jalr %1" : "+r"(a0) : "r"(entry) :
                     "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return (uint32_t)a0;
}

static bool probe_changed_route(const c3_sched_route_capture_t *baseline)
{
    enum { remove_slot = 0x6f4 / 4 };
    extern void r_sch_plan_rem(void);
    const uintptr_t original = baseline->image.words[remove_slot];
    if (original != (uintptr_t)r_sch_plan_rem) {
        return false;
    }
    uintptr_t *volatile *cell = &r_ip_funcs_p;
    uintptr_t *stock = (uintptr_t *)baseline->ip_table;
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        changed_table[i] = baseline->image.words[i];
    }

    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    bool ok = *cell == stock && btdm_power_state_active() &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        memcmp(stock, changed_table, sizeof changed_table) == 0;
    if (ok) {
        ok = invoke_remove_null(((const volatile uintptr_t *)stock)[remove_slot]) == 0;
    }
    if (ok) {
        changed_table[remove_slot] = (uintptr_t)remove_null;
        *cell = changed_table;
        __asm__ volatile("fence rw,rw" ::: "memory");
        ok = *cell == changed_table &&
            invoke_remove_null(((const volatile uintptr_t *)*cell)[remove_slot]) == 0 &&
            changed_calls == 1;
        *cell = stock;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell != stock || memcmp(stock, baseline->image.words, sizeof changed_table)) {
            __builtin_trap();
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    return ok;
}
static _Alignas(4) uint8_t planner_check[14];
static volatile unsigned planner_calls;
static volatile bool planner_args_ok;

static uint32_t IRAM_ATTR planner_offset_probe(uintptr_t mode, uintptr_t secondary,
                                              uintptr_t query, uintptr_t check)
{
    ++planner_calls;
    planner_args_ok = mode == 1 && secondary == 0 && query == 0 &&
        check == (uintptr_t)planner_check;
    return 3;
}

static bool probe_rom_dispatch(const c3_sched_route_capture_t *baseline)
{
    enum { check_slot = 0x6d8 / 4, offset_slot = 0x6ec / 4 };
    const uintptr_t check = baseline->image.words[check_slot];
    if (check != 0x40001510u) {
        return false;
    }
    uintptr_t *volatile *cell = &r_ip_funcs_p;
    uintptr_t *stock = (uintptr_t *)baseline->ip_table;
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        changed_table[i] = baseline->image.words[i];
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    const bluetooth_irq_routes_t before = bluetooth_irq_routes();
    const uint32_t irq8 = 1u << 8;
    bool ok = before.ble_irq == 8 && !before.ble_nmi && !before.bb_nmi &&
        (before.enabled & irq8) && *cell == stock && btdm_power_state_active() &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        memcmp(stock, changed_table, sizeof changed_table) == 0;
    const bool mask_acquired = ok;
    if (mask_acquired) {
        esp_cpu_intr_disable(irq8);
        ok = planner_irq_mask_valid(before);
    }
    if (ok) {
        changed_table[offset_slot] = (uintptr_t)planner_offset_probe;
        *cell = changed_table;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell == changed_table && planner_irq_mask_valid(before)) {
            register uintptr_t a0 __asm__("a0") = (uintptr_t)planner_check;
            __asm__ volatile("jalr %1" : "+r"(a0) : "r"(check) :
                             "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                             "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
            ok = a0 == 3 && planner_calls == 1 && planner_args_ok && planner_irq_mask_valid(before);
        } else {
            ok = false;
        }
        *cell = stock;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell != stock || memcmp(stock, baseline->image.words, sizeof changed_table)) {
            __builtin_trap();
        }
    }
    if (mask_acquired) {
        esp_cpu_intr_enable(irq8);
        const bluetooth_irq_routes_t restored = bluetooth_irq_routes();
        if (restored.enabled != before.enabled || restored.ble_irq != before.ble_irq ||
            restored.ble_nmi != before.ble_nmi || restored.bb_nmi != before.bb_nmi) {
            __builtin_trap();
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    return ok;
}

#endif

#if C3_SAMPLE_SCHED_ADV_ROUTE
extern uintptr_t *r_ip_funcs_p;
static uintptr_t adv_table[C3_SCHED_ROUTE_IMAGE_WORDS];
static StaticSemaphore_t adv_done_storage;
static SemaphoreHandle_t adv_done;
static int adv_status;

#endif

#if C3_SAMPLE_SCHED_ADV_ROUTE || C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
extern uint8_t sch_arb_env[], rwip_prog_delay;
static volatile unsigned adv_insert_calls;
static volatile unsigned insert_occupied_calls;

typedef struct {
    uint8_t prefix[C3_SCHED_NATIVE_PREFIX_BYTES];
    uint8_t pending[4][C3_SCHED_NATIVE_PREFIX_BYTES];
    uint8_t pending_count;
    bool roots_complete;
    uint8_t active[C3_SCHED_NATIVE_PREFIX_BYTES];
    uint32_t coarse, fine, result, observed_coarse, observed_fine;
    bool active_captured;
    uint8_t delay;
    bool published, pending_absence_verified;
} advertising_insert_sample_t;

static advertising_insert_sample_t adv_samples[8];
static advertising_insert_sample_t refusal_samples[8];
static unsigned admission_count, refusal_count;
static unsigned raw_refusal_count;

static bool IRAM_ATTR capture_prefix(uint8_t *prefix, uintptr_t address)
{
    if (!address || (address & 3u) ||
        address > UINTPTR_MAX - C3_SCHED_NATIVE_PREFIX_BYTES ||
        !esp_ptr_in_dram((const void *)address) ||
        !esp_ptr_in_dram((const void *)(address + C3_SCHED_NATIVE_PREFIX_BYTES - 1))) {
        return false;
    }
    const volatile uint8_t *raw = (const volatile uint8_t *)address;
    for (size_t i = 0; i < C3_SCHED_NATIVE_PREFIX_BYTES; ++i) {
        prefix[i] = raw[i];
    }
    return true;
}

static void IRAM_ATTR capture_insert(advertising_insert_sample_t *sample)
{
    sample->delay = *(volatile const uint8_t *)&rwip_prog_delay;
    register uint32_t a0 __asm__("a0"), a1 __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0), "=r"(a1) : :
                     "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    sample->coarse = a0;
    sample->fine = a1;
}

static void count_insert_geometry(const advertising_insert_sample_t *sample,
                                  const uint8_t *other_prefix, bool captured,
                                  unsigned *compared, unsigned *overlap)
{
    c3_sched_native_event_t candidate, other;
    c3_iso_native_relation_t relation;
    if (captured &&
        c3_sched_native_event_decode(sample->prefix, sizeof sample->prefix, &candidate) &&
        c3_sched_native_event_decode(other_prefix, sizeof sample->prefix, &other) &&
        c3_iso_scheduler_native_conflict(&candidate.timing, &other.timing, &relation)) {
        ++*compared;
        if (relation != C3_ISO_REL_BEFORE && relation != C3_ISO_REL_AFTER) {
            ++*overlap;
        }
    }
}

static void report_insert_comparison(const char *activity)
{
    unsigned matched = 0, mismatch = 0, skipped = 0;
    unsigned refusal_match = 0, refusal_mismatch = 0;
    unsigned pending = 0, pending_overlap = 0, active = 0, active_overlap = 0;
    const unsigned count = admission_count + refusal_count;
    for (unsigned i = 0; i < count; ++i) {
        const advertising_insert_sample_t *sample = i < admission_count
            ? &adv_samples[i] : &refusal_samples[i - admission_count];
        count_insert_geometry(sample, sample->pending[0], sample->pending_count != 0,
                              &pending, &pending_overlap);
        count_insert_geometry(sample, sample->active, sample->active_captured,
                              &active, &active_overlap);
        c3_sched_native_event_t node;
        c3_iso_shadow_result_t result;
        c3_sched_native_event_t active_node, pending_node;
        c3_iso_sched_request_t pending_requests[4];
        bool decoded = sample->roots_complete;
        if (sample->active_captured) {
            decoded = decoded && c3_sched_native_event_decode(sample->active,
                sizeof sample->active, &active_node);
        }
        for (unsigned j = 0; decoded && j < sample->pending_count; ++j) {
            decoded = c3_sched_native_event_decode(sample->pending[j],
                sizeof sample->pending[j], &pending_node);
            if (decoded) {
                pending_requests[j] = pending_node.timing;
            }
        }
        const bool admitted = sample->result == 0 && sample->published;
        const bool refused = sample->result == 1 && sample->pending_absence_verified;
        if (!decoded || (!admitted && !refused) ||
            !c3_sched_native_event_decode(sample->prefix, sizeof sample->prefix, &node) ||
            !c3_iso_arbiter_shadow_insert(&node.timing, node.options_raw >> 14,
                node.latest_coarse_raw,
                sample->active_captured ? &active_node.timing : NULL,
                pending_requests, sample->pending_count, sample->coarse, sample->fine,
                sample->delay, &result)) {
            ++skipped;
        } else if (refused) {
            if (result.decision == C3_ISO_SHADOW_ALLOW) {
                ++refusal_mismatch;
            } else {
                ++refusal_match;
            }
        } else if (result.decision == C3_ISO_SHADOW_ALLOW &&
                   result.adjusted.start_hus / 625u == sample->observed_coarse &&
                   result.adjusted.start_hus % 625u == sample->observed_fine) {
            ++matched;
        } else {
            ++mismatch;
        }
    }
    ESP_LOGI(TAG, "%s arbiter replay matched=%u mismatch=%u skipped=%u dropped=%u occupied=%u",
             activity, matched, mismatch, skipped, adv_insert_calls - count,
             insert_occupied_calls);
    ESP_LOGI(TAG, "%s arbiter refusal raw=%u captured=%u matched=%u mismatch=%u",
             activity, raw_refusal_count, refusal_count, refusal_match, refusal_mismatch);
    ESP_LOGI(TAG, "%s arbiter geometry pending_overlap=%u/%u active_overlap=%u/%u",
             activity, pending_overlap, pending, active_overlap, active);
}

static uintptr_t IRAM_ATTR capture_forward_insert(uintptr_t candidate)
{
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    ++adv_insert_calls;
    const volatile uint32_t *roots = (const volatile uint32_t *)sch_arb_env;
    const bool empty = !roots[0] && !roots[1] && !roots[2] && !roots[3] && !roots[4];
    if (!empty) {
        ++insert_occupied_calls;
    }
    advertising_insert_sample_t scratch = {0};
    advertising_insert_sample_t *sample = NULL;
    if ((admission_count < 8 || refusal_count < 8) &&
        capture_prefix(scratch.prefix, candidate)) {
        sample = &scratch;
        uintptr_t pending = roots[0];
        const uintptr_t active = roots[2];
        sample->pending_count = 0;
        while (pending && pending != candidate && sample->pending_count < 4 &&
               capture_prefix(sample->pending[sample->pending_count], pending)) {
            ++sample->pending_count;
            pending = *(const volatile uint32_t *)pending;
        }
        sample->active_captured = active != candidate && capture_prefix(sample->active, active);
        sample->roots_complete = !pending && (!active || sample->active_captured) &&
                                 !roots[3] && !roots[4];
        capture_insert(sample);
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    register uintptr_t a0 __asm__("a0") = candidate;
#if C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
    __asm__ volatile("call __real_r_sch_arb_insert" : "+r"(a0) : :
#else
    __asm__ volatile("call r_sch_arb_insert" : "+r"(a0) : :
#endif
                     "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    uint32_t result = a0;
    saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    if (result == 1) {
        ++raw_refusal_count;
    }
    if (sample) {
        sample->result = result;
        sample->observed_coarse = 0;
        sample->observed_fine = 0;
        uintptr_t cursor = roots[0];
        for (unsigned j = 0; cursor && cursor != candidate && j < 4; ++j) {
            if ((cursor & 3u) || !esp_ptr_in_dram((const void *)cursor)) {
                break;
            }
            cursor = *(const volatile uint32_t *)cursor;
        }
        sample->published = cursor == candidate;
        sample->pending_absence_verified = cursor == 0 && roots[2] != candidate;
        if (sample->published) {
            sample->observed_coarse = ((volatile const uint32_t *)candidate)[1];
            sample->observed_fine = ((volatile const uint32_t *)candidate)[2];
        }
        advertising_insert_sample_t *destination = NULL;
        if (result == 1 && refusal_count < 8) {
            destination = &refusal_samples[refusal_count++];
        } else if (result == 0 && admission_count < 8) {
            destination = &adv_samples[admission_count++];
        }
        if (destination) {
            volatile uint8_t *out = (volatile uint8_t *)destination;
            const uint8_t *in = (const uint8_t *)sample;
            for (size_t i = 0; i < sizeof *sample; ++i) {
                out[i] = in[i];
            }
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return result;
}

#endif

#if C3_SAMPLE_SCHED_ADV_ROUTE
static int adv_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (event->type == BLE_GAP_EVENT_ADV_COMPLETE) {
        adv_status = event->adv_complete.reason;
        xSemaphoreGive(adv_done);
    }
    return 0;
}

static void adv_sync(void)
{
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_NON,
        .disc_mode = BLE_GAP_DISC_MODE_NON,
        .itvl_min = 0x00a0,
        .itvl_max = 0x00a0,
    };
    int rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, 500, &params, adv_event, NULL);
    if (rc) {
        adv_status = rc;
        xSemaphoreGive(adv_done);
    }
}

static void adv_host(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void probe_advertising_route(const c3_sched_route_capture_t *base)
{
    enum { insert_slot = 0x6b0 / 4 };
    uintptr_t *volatile *cell = &r_ip_funcs_p;
    uintptr_t *stock = (uintptr_t *)base->ip_table;
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        adv_table[i] = base->image.words[i];
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    bool installed = adv_table[insert_slot] == 0x40001500u && *cell == stock &&
        btdm_power_state_active() && !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        memcmp(stock, adv_table, sizeof adv_table) == 0;
    if (installed && !C3_SAMPLE_SCHED_ADV_STOCK) {
        adv_table[insert_slot] = (uintptr_t)capture_forward_insert;
        *cell = adv_table;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell != adv_table) {
            __builtin_trap();
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    if (!installed) {
        ESP_LOGE(TAG, "advertising route refused before publication");
        return;
    }

    adv_done = xSemaphoreCreateBinaryStatic(&adv_done_storage);
    ble_hs_cfg.sync_cb = adv_sync;
    nimble_port_freertos_init(adv_host);
    bool completed = xSemaphoreTake(adv_done, pdMS_TO_TICKS(3000)) == pdTRUE;
    baseline_receipt_t after = {0};
    bool idle = false;
    for (unsigned attempt = 0; completed && attempt < 10; ++attempt) {
        after = (baseline_receipt_t){0};
        idle = idle_sample(&first_routes, &after, true);
        if (idle) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    log_receipt("post-advertising", &after);
    for (unsigned i = 0; after.captured && i < 16; i += 4) {
        ESP_LOGI(TAG, "adv control %u..%u %04x/%04x/%04x/%04x", i, i + 3,
                 after.controls[i], after.controls[i + 1], after.controls[i + 2], after.controls[i + 3]);
    }
    saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    baseline_receipt_t recheck = {0};
    bool restored = !C3_SAMPLE_SCHED_ADV_STOCK && idle && adv_status == BLE_HS_ETIMEOUT &&
        adv_insert_calls > 0 &&
        idle_sample(&first_routes, &recheck, true) &&
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE) && *cell == adv_table && btdm_power_state_active() &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        memcmp(stock, base->image.words, sizeof adv_table) == 0;
    if (restored) {
        *cell = stock;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell != stock) {
            __builtin_trap();
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    bool stock_idle = false;
    if (restored) {
        baseline_receipt_t final = {0};
        stock_idle = idle_sample(&first_routes, &final, true) &&
            first_routes.ip_table == base->ip_table &&
            !memcmp(first_routes.image.words, base->image.words, sizeof base->image.words);
    }
    if (restored) {
        report_insert_comparison("advertising");
    }
    ESP_LOGI(TAG, "advertising route stock=%d completed=%d status=%d insert_calls=%u restored=%d stock_idle=%d",
             C3_SAMPLE_SCHED_ADV_STOCK, completed, completed ? adv_status : -1, adv_insert_calls, restored, stock_idle);
}
#endif

#if C3_SAMPLE_ACL_HOOK_TRACE
#if C3_SAMPLE_SCHED_ACL_TABLE_COPY || C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
extern uintptr_t * volatile r_ip_funcs_p;
extern uintptr_t __wrap_r_sch_arb_insert(uintptr_t candidate_raw);
extern uintptr_t __real_r_sch_arb_insert(uintptr_t candidate_raw);
static c3_sched_route_image_t active_acl_table_copy;
static StaticTask_t active_acl_copy_tcb;
static StackType_t active_acl_copy_stack[2048 / sizeof(StackType_t)];
static TaskHandle_t active_acl_copy_task_handle;

static bool active_acl_table_store(uintptr_t *expected, uintptr_t *replacement)
{
    bool stored = false;
    portENTER_CRITICAL(&probe_mux);
    const unsigned saved_mie = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    if (r_ip_funcs_p == expected) {
        r_ip_funcs_p = replacement;
        __asm__ volatile("fence rw,rw" ::: "memory");
        stored = r_ip_funcs_p == replacement;
    }
    RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
    portEXIT_CRITICAL(&probe_mux);
    return stored;
}

static void active_acl_copy_task(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

#if C3_SAMPLE_SCHED_ACL_TABLE_COPY
        {
        uintptr_t *stock = (uintptr_t *)last_routes.ip_table;
        uintptr_t *copy = (uintptr_t *)(void *)active_acl_table_copy.words;
        if (stock == NULL || r_ip_funcs_p != stock ||
            memcmp(stock, last_routes.image.words, sizeof last_routes.image.words) != 0 ||
            !esp_ptr_internal(copy) || (((uintptr_t)copy & 3u) != 0u)) {
            ESP_LOGW(TAG, "ACL identical-copy refused: stock image or copy storage changed");
            continue;
        }

        memcpy(active_acl_table_copy.words, last_routes.image.words,
               sizeof active_acl_table_copy.words);
        const bool published = active_acl_table_store(stock, copy) && r_ip_funcs_p == copy &&
            memcmp(copy, last_routes.image.words, sizeof active_acl_table_copy.words) == 0;
        ESP_LOGI(TAG, "ACL identical-copy published=%d stock=%08lx copy=%08lx",
                 published, (unsigned long)stock, (unsigned long)copy);

        /* Keep the byte-identical table resident for live ACL callbacks; all
         * controller routes still resolve to the same stock functions. The
         * MIE mask is held only around each aligned 32-bit pointer store. */
        vTaskDelay(pdMS_TO_TICKS(1500));
        const bool stable = r_ip_funcs_p == copy &&
            memcmp(copy, last_routes.image.words, sizeof active_acl_table_copy.words) == 0;
        bool restored = false;
        if (r_ip_funcs_p == copy) {
            restored = active_acl_table_store(copy, stock) && r_ip_funcs_p == stock &&
                memcmp(stock, last_routes.image.words, sizeof last_routes.image.words) == 0;
        }
        ESP_LOGI(TAG, "ACL identical-copy stable=%d restored=%d", stable, restored);
        }
#endif

#if C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
        {
        uintptr_t *stock = (uintptr_t *)last_routes.ip_table;
        uintptr_t *copy = (uintptr_t *)(void *)active_acl_table_copy.words;
        const size_t insert_word = 0x6b0u / sizeof(uint32_t);
        const uintptr_t wrapper_address = (uintptr_t)&__wrap_r_sch_arb_insert;
        const uintptr_t rom_insert_address = (uintptr_t)&__real_r_sch_arb_insert;
        const uintptr_t forwarder_address = (uintptr_t)&capture_forward_insert;
        if (stock == NULL || r_ip_funcs_p != stock ||
            memcmp(stock, last_routes.image.words, sizeof last_routes.image.words) != 0 ||
            !esp_ptr_internal(copy) || (((uintptr_t)copy & 3u) != 0u) ||
            (wrapper_address & 1u) != 0u ||
            !esp_ptr_in_iram((const void *)wrapper_address) ||
            (forwarder_address & 1u) != 0u ||
            !esp_ptr_in_iram((const void *)forwarder_address) ||
            rom_insert_address != 0x40001500u ||
            last_routes.image.words[insert_word] != wrapper_address) {
            ESP_LOGW(TAG, "ACL insert-forwarder refused: route or table preflight failed");
            continue;
        }

        memcpy(active_acl_table_copy.words, last_routes.image.words,
               sizeof active_acl_table_copy.words);
        adv_insert_calls = 0;
        insert_occupied_calls = 0;
        admission_count = 0;
        refusal_count = 0;
        raw_refusal_count = 0;
        memset(adv_samples, 0, sizeof adv_samples);
        active_acl_table_copy.words[insert_word] = (uint32_t)forwarder_address;
        const bool published =
            active_acl_table_store(stock, copy) && r_ip_funcs_p == copy &&
            copy[insert_word] == forwarder_address;
        ESP_LOGI(TAG, "ACL insert-forwarder published=%d stock=%08lx copy=%08lx route=%08lx->%08lx rom=%08lx",
                 published, (unsigned long)stock, (unsigned long)copy,
                 (unsigned long)wrapper_address, (unsigned long)forwarder_address,
                 (unsigned long)rom_insert_address);

        vTaskDelay(pdMS_TO_TICKS(1500));
        const bool stable = r_ip_funcs_p == copy && copy[insert_word] == forwarder_address &&
            memcmp(copy, last_routes.image.words, insert_word * sizeof(uint32_t)) == 0 &&
            memcmp(copy + insert_word + 1u,
                   last_routes.image.words + insert_word + 1u,
                   (C3_SCHED_ROUTE_IMAGE_WORDS - insert_word - 1u) * sizeof(uint32_t)) == 0;
        bool restored = false;
        if (r_ip_funcs_p == copy) {
            restored = active_acl_table_store(copy, stock) && r_ip_funcs_p == stock &&
                memcmp(stock, last_routes.image.words, sizeof last_routes.image.words) == 0;
        }
        ESP_LOGI(TAG, "ACL insert-forwarder stable=%d restored=%d calls=%u",
                 stable, restored, adv_insert_calls);
        if (restored) {
            report_insert_comparison("ACL");
        }
        }
#endif
    }
}
#endif

static int acl_probe_gap_event(struct ble_gap_event *event, void *arg);

#if C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
static int acl_probe_scan_event(struct ble_gap_event *event, void *arg)
{
    (void)event;
    (void)arg;
    return 0;
}
#endif


static const struct ble_gap_adv_params acl_probe_adv_params = {
    .conn_mode = BLE_GAP_CONN_MODE_UND,
    .disc_mode = BLE_GAP_DISC_MODE_GEN,
    .itvl_min = 0x00a0,
    .itvl_max = 0x00a0,
};

static void acl_probe_advertise(void)
{
    static const uint8_t name[] = "C3-ACL-Hook";
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)name;
    fields.name_len = sizeof(name) - 1u;
    fields.name_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ACL hook probe advertising data rc=%d", rc);
        return;
    }
    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER,
                               &acl_probe_adv_params, acl_probe_gap_event, NULL);
    ESP_LOGI(TAG, "ACL hook probe advertising rc=%d", rc);
}

static int acl_probe_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        ESP_LOGI(TAG, "ACL hook probe connected status=%d handle=%u",
                 event->connect.status, event->connect.conn_handle);
#if C3_SAMPLE_SCHED_ACL_TABLE_COPY || C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
        if (event->connect.status == 0 && active_acl_copy_task_handle != NULL) {
#if C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
            const struct ble_gap_disc_params scan = {
                .passive = 1,
                .filter_duplicates = 1,
                .itvl = 0x0060,
                .window = 0x0060,
            };
            const int scan_rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, 2500, &scan,
                                             acl_probe_scan_event, NULL);
            ESP_LOGI(TAG, "ACL concurrent passive scan rc=%d", scan_rc);
#endif
            xTaskNotifyGive(active_acl_copy_task_handle);
        }
#endif
        if (event->connect.status != 0) {
            acl_probe_advertise();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "ACL hook probe disconnected handle=%u reason=%u",
                 event->disconnect.conn.conn_handle,
                 event->disconnect.reason);
#if C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
        if (ble_gap_disc_active()) {
            (void)ble_gap_disc_cancel();
        }
#endif
        acl_probe_advertise();
        break;
    default:
        break;
    }
    return 0;
}

static void acl_probe_sync(void)
{
    acl_probe_advertise();
}

static void acl_probe_host(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}
#endif

#if C3_SAMPLE_SCHED_HS_ROUTE
extern uintptr_t *r_ip_funcs_p, *r_modules_funcs_p;
static uintptr_t hs_table[C3_SCHED_ROUTE_IMAGE_WORDS];
static c3_sched_alarm_t hs_model;
static volatile unsigned hs_calls;
static volatile uint32_t hs_observed;

static uint32_t IRAM_ATTR controller_coarse(void)
{
    register uint32_t a0 __asm__("a0");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0) : :
                     "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return a0;
}

static void IRAM_ATTR record_hs(void)
{
    hs_observed = controller_coarse();
    ++hs_calls;
}

static void set_hs(uint32_t target)
{
    register uint32_t a0 __asm__("a0") = target;
    __asm__ volatile("call r_rwip_timer_hs_set" : "+r"(a0) : :
                     "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
}

static bool probe_controller_alarm(const c3_sched_route_capture_t *base)
{
    enum { hs_slot = 0x710 / 4 };
    uintptr_t *volatile *cell = &r_ip_funcs_p;
    uintptr_t *stock = (uintptr_t *)base->ip_table;
    const volatile uintptr_t *modules = r_modules_funcs_p;
    if (base->image.words[hs_slot] != 0x400014ecu || !modules ||
        modules[0x2d4 / 4] != 0x400014c4u ||
        !c3_sched_alarm_init(&hs_model, 1)) {
        return false;
    }
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        hs_table[i] = base->image.words[i];
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    uint32_t now = controller_coarse();
    uint32_t deadline = (now + 160) & 0x0fffffffu;
    uint32_t id, target;
    bool rearm;
    bool installed = *cell == stock && btdm_power_state_active() &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        !memcmp(stock, hs_table, sizeof hs_table) &&
        c3_sched_alarm_set(&hs_model, (uintptr_t)&hs_model, deadline, 1, 0, 0, &id, &rearm) &&
        c3_sched_alarm_program(&hs_model, now, 0, &target) && target == deadline;
    if (installed) {
        hs_table[hs_slot] = (uintptr_t)record_hs;
        *cell = hs_table;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell != hs_table) {
            __builtin_trap();
        }
        set_hs(target);
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    if (!installed) {
        return false;
    }

    vTaskDelay(pdMS_TO_TICKS(100));
    saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    c3_sched_alarm_readback_t hs;
    bool fired = hs_calls == 1 && c3_sched_alarm_native_readback(NULL, &hs) &&
        c3_sched_alarm_readback_matches(&hs, UINT32_MAX);
    if (!fired) {
        set_hs(UINT32_MAX);
    }
    if (*cell != hs_table || !c3_sched_alarm_native_readback(NULL, &hs) ||
        !c3_sched_alarm_readback_matches(&hs, UINT32_MAX) ||
        bluetooth_sources() || c3_sched_startup_ble_irq_status()) {
        __builtin_trap();
    }
    *cell = stock;
    __asm__ volatile("fence rw,rw" ::: "memory");
    if (*cell != stock || memcmp(stock, base->image.words, sizeof hs_table)) {
        __builtin_trap();
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);

    c3_sched_alarm_node_t due;
    bool retired = fired && c3_sched_alarm_take(&hs_model, hs_observed, &due) &&
        due.id == id && due.coarse == deadline && c3_sched_alarm_complete(&hs_model, 1, id) &&
        c3_sched_alarm_program(&hs_model, hs_observed, 0, &target) && target == UINT32_MAX;
    ESP_LOGI(TAG, "controller HS installed=1 calls=%u deadline=%08lx observed=%08lx retired=%d",
             hs_calls, (unsigned long)deadline, (unsigned long)hs_observed, retired);
    return retired;
}
#endif

#if C3_SAMPLE_SCHED_HUS_ROUTE
extern uintptr_t *r_ip_funcs_p, *r_modules_funcs_p;
static uintptr_t hus_table[C3_SCHED_ROUTE_IMAGE_WORDS];
static volatile uint32_t hus_calls, hus_coarse, hus_fine;
static c3_iso_shadow_calendar_t hus_calendar;
static c3_iso_shadow_proposal_t hus_proposal;
static c3_iso_shadow_step_result_t hus_step;

static void IRAM_ATTR record_hus(void)
{
    register uint32_t a0 __asm__("a0"), a1 __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0), "=r"(a1) : :
                     "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    hus_coarse = a0;
    hus_fine = a1;
    ++hus_calls;
}

static void set_hus(c3_iso_timer_target_t target)
{
    register uint32_t a0 __asm__("a0") = target.coarse;
    register uint32_t a1 __asm__("a1") = target.fine;
    __asm__ volatile("call r_rwip_timer_hus_set" : "+r"(a0), "+r"(a1) : :
                     "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
}

#if C3_SAMPLE_SCHED_HOOK_GUARD
static void IRAM_ATTR __attribute__((noreturn)) unexpected_insert_hook(void)
{
    __builtin_trap();
}
#endif

static bool probe_hus(const c3_sched_route_capture_t *base)
{
    enum { slot = 0x6a8 / 4 };
    uintptr_t *volatile *cell = &r_ip_funcs_p;
    uintptr_t *stock = (uintptr_t *)base->ip_table;
    const volatile uintptr_t *modules = r_modules_funcs_p;
    extern void r_sch_arb_event_start_isr_hack(void);
    uintptr_t original = base->image.words[slot];
    if (!modules || modules[0x2dc / 4] != 0x400014ccu ||
        (original != 0x400014f8u && original != (uintptr_t)r_sch_arb_event_start_isr_hack)) {
        ESP_LOGE(TAG, "HUS profile refused target=%08lx", (unsigned long)base->image.words[slot]);
        return false;
    }
#if C3_SAMPLE_SCHED_HOOK_GUARD
    if (base->image.words[0x6b0 / 4] != 0x40001500u ||
        base->image.words[0x860 / 4] != 0x40001ce0u ||
        *(const volatile uint32_t *)0x40001ce0u != 0) {
        return false;
    }
#endif
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        hus_table[i] = base->image.words[i];
    }
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX};
    c3_sched_timer_readback_t state;
#if C3_SAMPLE_SCHED_HS_ROUTE
    uint32_t joint_hs_target = 0, joint_hs_id = 0;
    bool joint_cancel_rearmed = false;
    c3_sched_alarm_readback_t joint_hs;
    if (base->image.words[0x710 / 4] != 0x400014ecu ||
        modules[0x2d4 / 4] != 0x400014c4u || !c3_sched_alarm_init(&hs_model, 2)) {
        return false;
    }
#endif
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
    bool installed = *cell == stock && btdm_power_state_active() &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        !memcmp(stock, hus_table, sizeof hus_table) &&
        c3_sched_timer_native_readback(NULL, &state) &&
        c3_sched_timer_readback_matches(&state, disabled);
#if C3_SAMPLE_SCHED_HS_ROUTE
    installed = installed && c3_sched_alarm_native_readback(NULL, &joint_hs) &&
        c3_sched_alarm_readback_matches(&joint_hs, UINT32_MAX);
#endif
    if (installed) {
#if C3_SAMPLE_SCHED_HS_ROUTE
        hus_table[0x710 / 4] = (uintptr_t)record_hs;
#endif
        hus_table[slot] = (uintptr_t)record_hus;
#if C3_SAMPLE_SCHED_HOOK_GUARD
        hus_table[0x860 / 4] = (uintptr_t)unexpected_insert_hook;
#endif
        *cell = hus_table;
        __asm__ volatile("fence rw,rw" ::: "memory");
        if (*cell != hus_table) {
            __builtin_trap();
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    if (!installed) {
        return false;
    }

    bool passed = c3_iso_shadow_calendar_init(&hus_calendar, 1);
    const uint16_t fine_targets[] = {80, 480};
    for (size_t i = 0; passed && i < sizeof fine_targets / sizeof fine_targets[0]; ++i) {
        saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        record_hus();
        const uint8_t preparation_ticks = 3;
        uint32_t anchor = (hus_coarse + 120 + preparation_ticks) & 0x0fffffffu;
        const c3_iso_shadow_node_t node = {
            .id = (uint32_t)i + 1,
            .request = {.start_hus = (uint64_t)anchor * 625u + fine_targets[i],
                        .duration_hus = 625, .priority = 1},
        };
        c3_iso_shadow_timer_plan_t plan;
        bool planned = c3_iso_shadow_calendar_propose(&hus_calendar, &node, 0, 0,
                hus_coarse, hus_fine, preparation_ticks, &hus_proposal) &&
            hus_proposal.result.decision == C3_ISO_SHADOW_ALLOW &&
            c3_iso_shadow_calendar_commit(&hus_calendar, &hus_proposal) &&
            c3_iso_shadow_timer_plan(&hus_calendar, hus_coarse, hus_fine, preparation_ticks, &plan) &&
            plan.head_id == node.id &&
            c3_iso_shadow_timer_validate(&hus_calendar, &plan, hus_coarse, hus_fine, preparation_ticks);
        c3_iso_timer_target_t target = planned ? plan.target : disabled;
        hus_calls = 0;
        if (planned) {
#if C3_SAMPLE_SCHED_HS_ROUTE
            if (i == 0) {
                hs_calls = 0;
                const uintptr_t canceled_cookie = (uintptr_t)&joint_hs;
                const uint32_t canceled_target = (hus_coarse + 60) & 0x0fffffffu;
                joint_hs_target = (hus_coarse + 100) & 0x0fffffffu;
                uint32_t canceled_id, compare;
                uint8_t status;
                bool rearm;
                if (c3_sched_alarm_set(&hs_model, canceled_cookie, canceled_target, 1,
                        hus_coarse, hus_fine, &canceled_id, &rearm) &&
                    c3_sched_alarm_set(&hs_model, (uintptr_t)&hs_model, joint_hs_target, 1,
                        hus_coarse, hus_fine, &joint_hs_id, &rearm) &&
                    c3_sched_alarm_program(&hs_model, hus_coarse, hus_fine, &compare) &&
                    compare == canceled_target) {
                    set_hs(compare);
                    joint_cancel_rearmed = c3_sched_alarm_native_readback(NULL, &joint_hs) &&
                        c3_sched_alarm_readback_matches(&joint_hs, compare) &&
                        c3_sched_alarm_clear(&hs_model, canceled_cookie, &status, &rearm) &&
                        status == 0 && rearm &&
                        c3_sched_alarm_program(&hs_model, hus_coarse, hus_fine, &compare) &&
                        compare == joint_hs_target;
                    set_hs(joint_cancel_rearmed ? compare : UINT32_MAX);
                    joint_cancel_rearmed = joint_cancel_rearmed &&
                        c3_sched_alarm_native_readback(NULL, &joint_hs) &&
                        c3_sched_alarm_readback_matches(&joint_hs, compare);
                }
            }
#endif
            set_hus(target);
        }
        bool armed = planned && c3_sched_timer_native_readback(NULL, &state) &&
            c3_sched_timer_readback_matches(&state, target);
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        vTaskDelay(pdMS_TO_TICKS(70));
        saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        uint32_t calls = hus_calls, coarse = hus_coarse, fine = hus_fine;
        bool retired = c3_sched_timer_native_readback(NULL, &state) &&
            c3_sched_timer_readback_matches(&state, disabled);
        if (!retired) {
            set_hus(disabled);
        }
        uint32_t coarse_delta = (coarse - target.coarse) & 0x0fffffffu;
        int32_t delta_hus = coarse_delta <= 1 ?
            (int32_t)(coarse_delta * 625u + fine) - (int32_t)target.fine : INT32_MIN;
        passed = armed && retired && calls == 1 && fine < 625u &&
            delta_hus >= 0 && delta_hus < 625;
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        bool model_retired = passed &&
            c3_iso_shadow_step(&hus_calendar, coarse, fine, preparation_ticks, &hus_step) &&
            hus_step.action == C3_ISO_STEP_START && hus_step.start.id == node.id &&
            c3_iso_shadow_start_complete(&hus_calendar, 1, node.id, C3_ISO_PUBLICATION_NONE) &&
            c3_iso_shadow_active_removed(&hus_calendar, 1, node.id) &&
            c3_iso_shadow_timer_plan(&hus_calendar, coarse, fine, preparation_ticks, &plan) &&
            !plan.has_head && plan.target.coarse == UINT32_MAX && !hus_calendar.event_live;
        passed = model_retired;
        ESP_LOGI(TAG, "HUS target=%08lx/%lu observed=%08lx/%lu delta_hus=%ld calls=%lu armed=%d retired=%d arbiter_retired=%d",
                 (unsigned long)target.coarse, (unsigned long)target.fine, (unsigned long)coarse,
                 (unsigned long)fine, (long)delta_hus, (unsigned long)calls, armed, retired, model_retired);
        if (!passed) {
            break;
        }
    }
    saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("fence rw,rw" ::: "memory");
#if C3_SAMPLE_SCHED_HS_ROUTE
    const bool hs_disabled = c3_sched_alarm_native_readback(NULL, &joint_hs) &&
        c3_sched_alarm_readback_matches(&joint_hs, UINT32_MAX);
    if (!hs_disabled) {
        set_hs(UINT32_MAX);
        if (!c3_sched_alarm_native_readback(NULL, &joint_hs) ||
            !c3_sched_alarm_readback_matches(&joint_hs, UINT32_MAX)) {
            __builtin_trap();
        }
    }
    c3_sched_alarm_node_t due;
    uint32_t after_target;
    const bool joint_pass = joint_cancel_rearmed && hs_disabled && hs_calls == 1 &&
        hs_observed == joint_hs_target &&
        c3_sched_alarm_take(&hs_model, hs_observed, &due) && due.id == joint_hs_id &&
        c3_sched_alarm_complete(&hs_model, 2, due.id) &&
        c3_sched_alarm_program(&hs_model, hs_observed, 0, &after_target) &&
        after_target == UINT32_MAX;
#endif
    if (*cell != hus_table || !c3_sched_timer_native_readback(NULL, &state) ||
        !c3_sched_timer_readback_matches(&state, disabled) ||
        bluetooth_sources() || c3_sched_startup_ble_irq_status()) {
        __builtin_trap();
    }
    *cell = stock;
    __asm__ volatile("fence rw,rw" ::: "memory");
    if (*cell != stock || memcmp(stock, base->image.words, sizeof hus_table)) {
        __builtin_trap();
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
#if C3_SAMPLE_SCHED_HS_ROUTE
    ESP_LOGI(TAG, "joint timer routes HS calls=%u expected=%08lx observed=%08lx retired=%d HUS retired=%d cancel_rearmed=%d",
             hs_calls, (unsigned long)joint_hs_target, (unsigned long)hs_observed, joint_pass, passed, joint_cancel_rearmed);
    passed = passed && joint_pass;
#endif
#if C3_SAMPLE_SCHED_HOOK_GUARD
    ESP_LOGI(TAG, "joint timer insert hook guard pass=%d", passed);
#endif
    return passed;
}
#endif

#if C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT
#include "c3_sched_bootstrap_services.h"
extern uintptr_t *r_ip_funcs_p;

static c3_sched_engine_t installer_engine;
static c3_sched_entry_catalog_t installer_stock, installer_replacement;
static c3_sched_route_bundle_t installer_bundle;
static c3_sched_route_handoff_native_t installer;
static c3_sched_entry_bootstrap_t installer_bootstrap;
static c3_sched_bootstrap_services_t installer_services;
static c3_sched_remove_native_t installer_remove;
static c3_sched_insert_native_t installer_insert;
static c3_sched_slice_entry_native_t installer_slice;
static c3_sched_plan_entry_native_t installer_plan;
static c3_sched_alarm_entry_native_t installer_alarm;
static c3_sched_init_entry_native_t installer_init;
static c3_sched_program_guard_t installer_program;
static c3_sched_engine_native_t installer_callbacks;
static c3_sched_runtime_native_t installer_runtime;
static c3_sched_finish_t installer_finish;
static c3_sched_frame_native_t installer_frame;
static c3_sched_finish_native_io_t installer_finish_io;
static bool installer_bindings_checked, installer_timers_checked;
static bool installer_program_controls_checked;
static uintptr_t installer_stock_table, installer_program_mapping;
#if !C3_SAMPLE_SCHED_LIVE_NO_RADIO && !C3_SAMPLE_SCHED_LIVE_ACL
static unsigned installer_refusal_stage;
#endif
static bool installer_lifecycle_checked;

static void wire_installer_bootstrap(void)
{
    c3_sched_bootstrap_services_t *services = &installer_services;
    installer_bootstrap = (c3_sched_entry_bootstrap_t){
        .expected = &installer_replacement, .runtime = &installer_runtime,
        .remove = &installer_remove, .insert = &installer_insert, .slice = &installer_slice,
        .plan = &installer_plan, .alarm = &installer_alarm, .init = &installer_init,
        .program = &installer_program, .preserve_rom_hook = true,
    };
    services->entries = &installer_bootstrap;
    services->verify_images = c3_sched_startup_image_verify;
    services->timers.allow_task_excluded = true;
    services->publication_native.allow_task_excluded = true;
    services->auxiliary_native.allow_task_excluded = true;
    installer_remove = (c3_sched_remove_native_t){
        .engine = &installer_engine, .clock = &services->clock,
        .arbiter = &services->publication, .arbiter_driver = &services->publication_driver,
        .aux = &services->auxiliary, .aux_driver = &services->auxiliary_driver,
        .timer = &services->hus, .allow_task_excluded = true,
    };
    installer_insert.owner = &installer_remove;
    installer_insert.original_insert = installer_stock.core[4].target;
    installer_slice = (c3_sched_slice_entry_native_t){
        .engine = &installer_engine, .clock = &services->clock,
        .aux = &services->auxiliary, .aux_driver = &services->auxiliary_driver,
        .arbiter = &services->publication, .arbiter_driver = &services->publication_driver,
        .allow_task_excluded = true,
    };
    installer_plan.owner = &installer_remove;
    installer_alarm.owner = &installer_remove;
    installer_alarm.hs = &services->hs;
    installer_init.owner = &installer_remove;
    installer_init.original_insert_hook = installer_stock.core[31].target;
    installer_program.engine = &installer_engine;
    installer_program.capture = &services->capture;
    installer_callbacks = (c3_sched_engine_native_t){
        .engine = &installer_engine, .clock = &services->clock,
        .capture = &services->capture, .publication = &services->publication,
        .publisher = &services->publication_driver, .aux = &services->auxiliary,
        .aux_publisher = &services->auxiliary_driver,
    };
    installer_frame.engine = &installer_engine;
    installer_frame.clock = &services->clock;
    installer_finish_io.capture = &services->capture;
    installer_finish_io.callback = &installer_frame;
    installer_runtime.finish = &installer_finish;
    installer_runtime.finish_io = &installer_finish_io;
    installer_runtime.callbacks = &installer_callbacks;
    installer_runtime.hs = &services->hs;
    installer_runtime.hus = &services->hus;
}

static bool installer_idle_with_table(uintptr_t expected_table)
{
    const bluetooth_irq_routes_t routes = bluetooth_irq_routes();
    uint8_t queue[3];
    return !(RV_READ_CSR(mstatus) & MSTATUS_MIE) &&
        xTaskGetSchedulerState() == taskSCHEDULER_SUSPENDED &&
        expected_table && (uintptr_t)r_ip_funcs_p == expected_table &&
        btdm_power_state_active() && routes.ble_irq == 8 &&
        !(routes.enabled & (1u << 8)) && !routes.ble_nmi && !routes.bb_nmi &&
        !bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        c3_sched_program_indices_capture(queue) && !queue[2] && queue[0] == queue[1];
}

static bool installer_startup_idle(void)
{
    return installer_idle_with_table(installer_stock_table);
}

static bool installer_timer_probe_published;

/* Both timer readbacks run inside one frozen, idle startup transaction.
 * The replacement pointer must be the prepared bundle, with a store
 * attempted by this installer. This excludes normal controller workload. */
static bool verify_installer_timer_window(void *context, bool replacement_live,
                                         c3_sched_timer_quiescence_t proof[2])
{
    (void)context;
    const uintptr_t table = replacement_live
        ? (uintptr_t)installer_bundle.image.words : installer_stock_table;
    const uint8_t *expected_roots = installer.retiring
        ? installer_services.publication.expected : installer_services.arbiter_roots;
    const c3_sched_aux_image_t *expected_aux = installer.retiring
        ? &installer_services.auxiliary.expected : &installer_services.auxiliary_image;
    if (installer.retiring) {
        const uint8_t zeros[20] = {0};
        if (memcmp(expected_roots, zeros, sizeof installer_services.publication.expected) != 0 ||
            memcmp(expected_aux->alarm, zeros, sizeof expected_aux->alarm) != 0 ||
            memcmp(expected_aux->plan, zeros, sizeof expected_aux->plan) != 0) {
            return false;
        }
    }
    if ((replacement_live && !installer.store_attempted && !installer_timer_probe_published) ||
        !installer_idle_with_table(table) ||
        !c3_sched_init_entry_idle(&installer_engine) ||
        !c3_sched_startup_image_verify(NULL, expected_roots, expected_aux) ||
        !installer_idle_with_table(table)) {
        return false;
    }
    const c3_sched_timer_quiescence_t common = {
        .complete = true, .serialized = true, .producer_frozen = true,
        .irq_quiescent = true, .callbacks_quiescent = true,
        .programmer_empty = true, .calendar_empty = true,
    };
    proof[0] = common;
    proof[0].epoch = installer_engine.hs_owner.epoch;
    proof[1] = common;
    proof[1].epoch = installer_engine.hus_owner.epoch;
    return true;
}

static c3_sched_bootstrap_timer_source_t installer_timer_source = {
    .engine = &installer_engine, .verify = verify_installer_timer_window,
};

static bool IRAM_ATTR installer_timer_proof(void *context, bool replacement_live,
                                           c3_sched_route_timer_evidence_t *evidence)
{
    (void)context;
    return c3_sched_bootstrap_timer_capture(&installer_timer_source, replacement_live, evidence);
}

/* Correlate the programmer mapping with the stock control-word reader
 * before timer ownership changes. This diagnostic only reads idle slots. */
static bool check_installer_program_controls(uintptr_t mapping)
{
    uint16_t controls[16];
    if (!mapping || !installer_startup_idle() ||
        !c3_sched_startup_program_controls(controls)) {
        return false;
    }
    for (size_t i = 0; i < sizeof controls / sizeof controls[0]; ++i) {
        const volatile uint16_t *control = (const volatile uint16_t *)(mapping + 16u * i);
        if (*control != controls[i]) {
            return false;
        }
    }
    return c3_sched_program_capture_native_mapping() == mapping && installer_startup_idle();
}

static bool IRAM_ATTR check_installer_startup(void *context, c3_sched_route_stage_t stage,
                                    const c3_sched_engine_t *engine, uint32_t generation)
{
    (void)context;
    installer_lifecycle_checked = (stage == C3_ROUTE_BEFORE_READ ||
        stage == C3_ROUTE_BEFORE_STORE) &&
        engine == &installer_engine && generation == 1 && installer_startup_idle();
    if (!installer_lifecycle_checked || stage != C3_ROUTE_BEFORE_STORE) {
        return installer_lifecycle_checked;
    }
    c3_sched_startup_image_t images;
    const uint8_t zeros[20] = {0};
    installer_bindings_checked = c3_sched_entry_bootstrap_preflight(
        &installer_bootstrap, engine, &installer_replacement) &&
        c3_sched_bootstrap_services_shape_valid(&installer_services) &&
        c3_sched_startup_image_capture(&images) &&
        !memcmp(images.arbiter, zeros, sizeof images.arbiter) &&
        !memcmp(images.auxiliary.alarm, zeros, sizeof images.auxiliary.alarm) &&
        !memcmp(images.auxiliary.plan, zeros, sizeof images.auxiliary.plan) &&
        c3_sched_startup_clock_routes(&installer_services.clock_routes) &&
        c3_sched_startup_image_verify(NULL, images.arbiter, &images.auxiliary);
    if (installer_bindings_checked) {
        memcpy(installer_services.arbiter_roots, images.arbiter, sizeof images.arbiter);
        installer_services.auxiliary_image = images.auxiliary;
    }
    c3_sched_route_timer_evidence_t timer_evidence;
    installer_timers_checked = installer_bindings_checked &&
        installer_timer_proof(NULL, false, &timer_evidence);
    if (installer_timers_checked && installer_startup_idle()) {
        installer_program_mapping = c3_sched_program_capture_native_mapping();
        installer_program_controls_checked = check_installer_program_controls(installer_program_mapping);
    }
    return installer_timers_checked && installer_program_controls_checked;
}

#if !C3_SAMPLE_SCHED_LIVE_NO_RADIO && !C3_SAMPLE_SCHED_LIVE_ACL
static bool IRAM_ATTR refuse_unqualified_install(void *context, c3_sched_route_stage_t stage,
                                      const c3_sched_engine_t *engine, uint32_t generation)
{
    (void)context;
    (void)engine;
    (void)generation;
    installer_refusal_stage = stage;
    return false;
}
#endif

static bool installer_hook_preserved;

#if !C3_SAMPLE_SCHED_LIVE_NO_RADIO && !C3_SAMPLE_SCHED_LIVE_ACL
static bool IRAM_ATTR check_installer_hook(void *context, c3_sched_route_stage_t stage,
                                           uint32_t generation)
{
    if (generation == 1 &&
        (stage == C3_ROUTE_BEFORE_READ || stage == C3_ROUTE_BEFORE_STORE) &&
        installer_startup_idle()) {
        const size_t hook_slot = 0x860u / sizeof(uintptr_t);
        const volatile uintptr_t *table = r_ip_funcs_p;
        const bool preserved = table[hook_slot] == 0x40001ce0u &&
            installer_bundle.image.words[hook_slot] == table[hook_slot];
        if (stage == C3_ROUTE_BEFORE_READ && preserved) {
            return true;
        }
        /* Matching pointers establishes table identity. Callback behavior
         * with replacement state still needs independent qualification. */
        installer_hook_preserved = preserved;
    }
    return refuse_unqualified_install(context, stage, NULL, generation);
}

static bool IRAM_ATTR unavailable_bindings(void *context, c3_sched_engine_t *engine, uint32_t generation)
{
    return refuse_unqualified_install(context, C3_ROUTE_AFTER_STORE, engine, generation);
}

static bool probe_installer_refusal(const c3_sched_route_capture_t *baseline)
{
    const bool engine = c3_sched_engine_init(&installer_engine, 1, 10, 22500);
    const bool catalog = engine &&
        c3_sched_entry_catalog_decode(baseline->image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock) &&
        c3_sched_entry_catalog_native_collect_rom(&installer_replacement, &installer_stock);
    const bool bundle = catalog && c3_sched_route_bundle_build_rom(
        baseline->image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock,
        &installer_replacement, &installer_bundle);
    wire_installer_bootstrap();
    installer_stock_table = baseline->ip_table;
    installer.engine = &installer_engine;
    installer.bootstrap = &installer_bootstrap;
    installer.qualify = check_installer_startup;
    installer_hook_preserved = false;
    installer.qualify_rom_hook = check_installer_hook;
    installer.timer_evidence = installer_timer_proof;
    installer.prepare_bindings = unavailable_bindings;
    const bool prepared = bundle && c3_sched_route_handoff_native_prepare(&installer,
        &baseline->image, baseline->ip_table, &installer_stock, &installer_replacement, &installer_bundle);
    bool refused = false, replacement_timers = false, timer_tickets_verified = false;
    const uint32_t irq8 = 1u << 8;
    const bluetooth_irq_routes_t routes = bluetooth_irq_routes();
    if (prepared && configNUMBER_OF_CORES == 1 && routes.ble_irq == 8 &&
        (routes.enabled & irq8) && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
        (RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        vTaskSuspendAll();
        const unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        esp_cpu_intr_disable(irq8);
        refused = !c3_sched_route_handoff_native_install(&installer);
        if (refused && !installer.store_attempted && installer_hook_preserved &&
            installer_startup_idle()) {
            /* No entry is invoked while this diagnostic pointer is live. */
            uintptr_t *volatile *cell = &r_ip_funcs_p;
            uintptr_t *original = *cell;
            uintptr_t *replacement = (uintptr_t *)(void *)installer_bundle.image.words;
            c3_sched_timer_owner_t hs = installer_engine.hs_owner;
            c3_sched_timer_owner_t hus = installer_engine.hus_owner;
            c3_sched_timer_ticket_t tickets[2];
            c3_sched_route_timer_evidence_t before;
            const bool staged = installer_timer_proof(NULL, false, &before) &&
                c3_sched_timer_pair_begin(&hs, &hus, C3_TIMER_COMPONENT,
                                           before.quiescence, tickets);
            *cell = replacement;
            __asm__ volatile("fence rw,rw" ::: "memory");
            installer_timer_probe_published = *cell == replacement;
            c3_sched_route_timer_evidence_t evidence;
            replacement_timers = installer_timer_probe_published &&
                installer_timer_proof(NULL, true, &evidence);
            timer_tickets_verified = staged && replacement_timers &&
                c3_sched_timer_pair_complete(&hs, &hus, tickets, evidence.quiescence, true) &&
                hs.owner == C3_TIMER_COMPONENT && hus.owner == C3_TIMER_COMPONENT &&
                hs.epoch == installer_engine.hs_owner.epoch + 1u &&
                hus.epoch == installer_engine.hus_owner.epoch + 1u;
            installer_timer_probe_published = false;
            *cell = original;
            __asm__ volatile("fence rw,rw" ::: "memory");
            if (*cell != original) {
                __builtin_trap();
            }
        }
        esp_cpu_intr_enable(irq8);
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        (void)xTaskResumeAll();
    }
    const bool untouched = !installer.store_attempted &&
        r_ip_funcs_p == (uintptr_t *)baseline->ip_table &&
        memcmp(r_ip_funcs_p, baseline->image.words, sizeof baseline->image.words) == 0;
    ESP_LOGI(TAG, "native installer preflight engine=%d catalog=%d bundle=%d prepared=%d startup=%d refused=%d stage=%u untouched=%d bindings=%d timers=%d program=%08lx hook_preserved=%d controls=%d replacement_timers=%d timer_tickets=%d",
             engine, catalog, bundle, prepared, installer_lifecycle_checked, refused, installer_refusal_stage, untouched, installer_bindings_checked, installer_timers_checked, (unsigned long)installer_program_mapping, installer_hook_preserved, installer_program_controls_checked, replacement_timers, timer_tickets_verified);
    return refused && installer_lifecycle_checked && installer_bindings_checked && installer_timers_checked && installer_program_controls_checked &&
        installer_refusal_stage == C3_ROUTE_BEFORE_STORE && installer_hook_preserved && untouched;
}
#endif

#if C3_SAMPLE_SCHED_LIVE_NO_RADIO || C3_SAMPLE_SCHED_LIVE_ACL
extern uint8_t rwip_prog_delay, rwip_param[];
extern void r_sch_plan_set_hack(void);

static c3_sched_route_capture_t live_after_routes;
static baseline_receipt_t live_after_receipt;
static DRAM_ATTR volatile bool live_window_active;

static bool IRAM_ATTR live_rt_table_ready(void)
{
    return !(RV_READ_CSR(mstatus) & MSTATUS_MIE) &&
        live_window_active &&
        (uintptr_t)(*(uintptr_t *volatile *)&r_ip_funcs_p) ==
            (uintptr_t)installer_bundle.image.words &&
        !installer_engine.fault &&
        installer_engine.bridge.events.generation == 1u;
}

static bool IRAM_ATTR live_verify_capture(void *ctx, const c3_sched_program_capture_binding_t *b)
{
    (void)ctx;
    return live_rt_table_ready() && b && b->engine == &installer_engine;
}

static bool IRAM_ATTR live_verify_engine(void *ctx, const c3_sched_engine_t *e)
{
    (void)ctx;
    return live_rt_table_ready() && e == &installer_engine;
}

static bool IRAM_ATTR live_verify_runtime(void *ctx)
{
    (void)ctx;
    return live_rt_table_ready();
}

static bool IRAM_ATTR live_deny_init_lifecycle(void *ctx, const c3_sched_engine_t *e,
                                               c3_sched_init_operation_t op, uint8_t reason,
                                               c3_sched_timer_quiescence_t *hs,
                                               c3_sched_timer_quiescence_t *hus)
{
    (void)ctx; (void)e; (void)op; (void)reason; (void)hs; (void)hus;
    return false;
}

static bool prepare_live_init_parameter(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        return false;
    }
    const uintptr_t getter = *(const volatile uint32_t *)rwip_param;
    if (!getter || (getter & 1u) ||
        (!esp_ptr_in_iram((const void *)getter) &&
         !(getter >= SOC_IROM_MASK_LOW && getter < SOC_IROM_MASK_HIGH) &&
         !(getter >= SOC_IROM_LOW && getter < SOC_IROM_HIGH))) {
        return false;
    }
    uint8_t length = 2;
    uint16_t value = 0;
    register uintptr_t a0 __asm__("a0") = 23;
    register uintptr_t a1 __asm__("a1") = (uintptr_t)&length;
    register uintptr_t a2 __asm__("a2") = (uintptr_t)&value;
    register uintptr_t entry __asm__("s1") = getter;
    __asm__ volatile("jalr ra,0(%3)"
                     : "+r"(a0), "+r"(a1), "+r"(a2)
                     : "r"(entry)
                     : "ra", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    installer_init.parameter_getter = (uint32_t)getter;
    installer_init.parameter_prepared = true;
    installer_init.parameter = (c3_sched_init_parameter_t){
        .status = (uint32_t)a0,
        .value = value,
        .length = length,
        .verified = true,
    };
    installer_init.insert_hook_enabled = false;
    return *(const volatile uint32_t *)rwip_param == installer_init.parameter_getter;
}

static bool IRAM_ATTR check_installer_live_startup(void *context, c3_sched_route_stage_t stage,
                                                   const c3_sched_engine_t *engine, uint32_t generation)
{
    if (stage == C3_ROUTE_BEFORE_READ || stage == C3_ROUTE_BEFORE_STORE) {
        return check_installer_startup(context, stage, engine, generation);
    }
    if (engine != &installer_engine || generation != 1u) {
        return false;
    }
    if (stage == C3_ROUTE_AFTER_STORE || stage == C3_ROUTE_BEFORE_RETIRE) {
        return installer_idle_with_table((uintptr_t)installer_bundle.image.words) &&
            installer.activated && installer_bootstrap.complete &&
            installer_services.complete;
    }
    if (stage == C3_ROUTE_AFTER_RESTORE) {
        return installer_idle_with_table(installer_stock_table) &&
            !installer_bootstrap.complete;
    }
    return false;
}

static bool IRAM_ATTR check_installer_live_hook(void *context, c3_sched_route_stage_t stage,
                                                uint32_t generation)
{
    (void)context;
    if (generation != 1u) {
        return false;
    }
    uintptr_t expected_table = 0;
    if (stage == C3_ROUTE_BEFORE_READ || stage == C3_ROUTE_BEFORE_STORE ||
        stage == C3_ROUTE_AFTER_RESTORE) {
        expected_table = installer_stock_table;
    } else if (stage == C3_ROUTE_AFTER_STORE || stage == C3_ROUTE_BEFORE_RETIRE) {
        expected_table = (uintptr_t)installer_bundle.image.words;
    } else {
        return false;
    }
    if (!installer_idle_with_table(expected_table)) {
        return false;
    }
    const size_t hook_slot = 0x860u / sizeof(uintptr_t);
    const volatile uintptr_t *table = r_ip_funcs_p;
    const volatile uint8_t *rom_hook = (const volatile uint8_t *)0x40001ce0u;
    const bool preserved = table[hook_slot] == 0x40001ce0u &&
        installer_bundle.image.words[hook_slot] == table[hook_slot] &&
        (rom_hook[0] | rom_hook[1] | rom_hook[2] | rom_hook[3]) == 0;
    if (preserved) {
        installer_hook_preserved = true;
    }
    return preserved;
}
#endif

#if C3_SAMPLE_SCHED_LIVE_NO_RADIO
static DRAM_ATTR uint8_t live_alarm_node[12] __attribute__((aligned(4)));
static DRAM_ATTR volatile uint32_t live_alarm_cb_calls, live_alarm_cb_arg;
static DRAM_ATTR volatile uint32_t live_alarm_cb_coarse, live_alarm_cb_fine;
static DRAM_ATTR volatile bool live_alarm_cb_in_isr, live_alarm_cb_clock_ok;
static DRAM_ATTR uint32_t live_alarm_target_hs, live_alarm_set_coarse, live_alarm_set_fine;

static void IRAM_ATTR live_no_radio_alarm_cb(uintptr_t arg)
{
    uint32_t c = UINT32_MAX, f = UINT32_MAX;
    live_alarm_cb_calls++;
    live_alarm_cb_arg = (uint32_t)arg;
    live_alarm_cb_in_isr = xPortInIsrContext() != 0;
    live_alarm_cb_clock_ok = c3_sched_rt_clock_native_now(&installer_services.clock, &c, &f);
    if (live_alarm_cb_clock_ok) {
        live_alarm_cb_coarse = c;
        live_alarm_cb_fine = f;
    }
}

static bool IRAM_ATTR live_alarm_source(void *ctx, const c3_sched_engine_t *e,
                                        uintptr_t node, const uint8_t raw[12])
{
    (void)ctx;
    if (!live_rt_table_ready() || e != &installer_engine ||
        node != (uintptr_t)live_alarm_node) {
        return false;
    }
    const uint32_t coarse = (uint32_t)raw[4] | ((uint32_t)raw[5] << 8) |
        ((uint32_t)raw[6] << 16) | ((uint32_t)raw[7] << 24);
    const uint32_t cb = (uint32_t)raw[8] | ((uint32_t)raw[9] << 8) |
        ((uint32_t)raw[10] << 16) | ((uint32_t)raw[11] << 24);
    return coarse == live_alarm_target_hs &&
        cb == (uint32_t)(uintptr_t)live_no_radio_alarm_cb;
}

static bool IRAM_ATTR live_verify_callback(void *ctx, const c3_sched_callback_request_t *r)
{
    return ctx == &installer_program && live_rt_table_ready() &&
        xPortInIsrContext() && r && r->domain == C3_NATIVE_CALLBACK_ALARM &&
        r->target_raw == (uint32_t)(uintptr_t)live_no_radio_alarm_cb &&
        r->argument_raw == (uintptr_t)live_alarm_node;
}

static bool IRAM_ATTR live_deny_insert(void *ctx, const c3_sched_engine_t *e, uintptr_t node,
                                       const uint8_t raw[36], c3_sched_family_t *fam,
                                       c3_sched_arb_hook_t *hook)
{
    (void)ctx; (void)e; (void)node; (void)raw; (void)fam; (void)hook;
    return false;
}

static bool IRAM_ATTR live_deny_slice(void *ctx, const c3_sched_engine_t *e)
{
    (void)ctx; (void)e;
    return false;
}

static bool IRAM_ATTR live_deny_plan_source(void *ctx, const c3_sched_engine_t *e,
                                            c3_sched_plan_entry_operation_t op, uintptr_t p,
                                            size_t n, bool writable)
{
    (void)ctx; (void)e; (void)op; (void)p; (void)n; (void)writable;
    return false;
}

static bool IRAM_ATTR live_deny_plan_notify(void *ctx, const c3_sched_engine_t *e,
                                            uintptr_t cookie, uint32_t target, uint32_t tag)
{
    (void)ctx; (void)e; (void)cookie; (void)target; (void)tag;
    return false;
}

static bool IRAM_ATTR live_deny_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    (void)ctx; (void)r;
    return false;
}

static bool wire_live_installer_bindings(void)
{
    const uint8_t prog_delay = *(const volatile uint8_t *)&rwip_prog_delay;
    if (!prog_delay || prog_delay > 10u ||
        installer_stock.core[17].offset != 0x6fcu ||
        installer_replacement.core[32].offset != 0x864u ||
        !prepare_live_init_parameter()) {
        return false;
    }
    installer_services.verify_capture = live_verify_capture;
    installer_services.publication_native.verify_context = live_verify_engine;
    installer_services.auxiliary_native.verify_context = live_verify_engine;
    installer_remove.verify_context = live_verify_engine;
    installer_remove.prog_delay = prog_delay;
    installer_insert.source = live_deny_insert;
    installer_slice.verify_context = live_deny_slice;
    installer_plan.source = live_deny_plan_source;
    installer_plan.notification = live_deny_plan_notify;
    installer_plan.step_budget = 64u;
    installer_plan.expected_hook = installer_replacement.core[32].target;
    installer_plan.original_set = installer_stock.core[17].target;
    installer_plan.set_profile =
        (installer_stock.core[17].target == (uintptr_t)r_sch_plan_set_hack)
            ? C3_PLAN_SET_ARCHIVE_APPEND
            : C3_PLAN_SET_ROM_COMBINED;
    installer_alarm.source = live_alarm_source;
    installer_init.lifecycle = live_deny_init_lifecycle;
    installer_callbacks.context = &installer_program;
    installer_callbacks.verify_context = live_verify_callback;
    installer_callbacks.source = c3_sched_program_guard_native_source;
    installer_frame.verify_context = live_deny_frame;
    installer_runtime.verify_context = live_verify_runtime;
    installer_runtime.prog_delay = prog_delay;
    return true;
}

static bool probe_installer_live_no_radio(const c3_sched_route_capture_t *baseline)
{
    live_alarm_cb_calls = 0;
    live_alarm_cb_arg = 0;
    live_alarm_cb_coarse = 0;
    live_alarm_cb_fine = 0;
    live_alarm_cb_in_isr = false;
    live_alarm_cb_clock_ok = false;
    live_window_active = false;
    installer_hook_preserved = false;

    const bool engine = c3_sched_engine_init(&installer_engine, 1, 10, 22500);
    const bool catalog = engine &&
        c3_sched_entry_catalog_decode(baseline->image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock) &&
        c3_sched_entry_catalog_native_collect_rom(&installer_replacement, &installer_stock);
    const bool bundle = catalog && c3_sched_route_bundle_build_rom(
        baseline->image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock,
        &installer_replacement, &installer_bundle);
    wire_installer_bootstrap();
    const bool live_wired = bundle && wire_live_installer_bindings();
    installer_stock_table = baseline->ip_table;
    installer.engine = &installer_engine;
    installer.bootstrap = &installer_bootstrap;
    installer.qualify = check_installer_live_startup;
    installer.qualify_rom_hook = check_installer_live_hook;
    installer.timer_evidence = installer_timer_proof;
    installer.prepare_bindings = c3_sched_bootstrap_services_prepare;
    installer.bindings_context = &installer_services;
    const bool prepared = live_wired && c3_sched_route_handoff_native_prepare(
        &installer, &baseline->image, baseline->ip_table, &installer_stock,
        &installer_replacement, &installer_bundle);

    bool installed = false, live_table_verified = false, clock_ok = false;
    bool retired = false, hs_read_ok = false, hus_read_ok = false, queue_ok = false;
    uint32_t cb_calls = 0, cb_arg = 0, fired_coarse = 0, fired_fine = 0;
    bool cb_in_isr = false, cb_clock_ok = false;
    uint32_t engine_alarms = 0, engine_starts = 0, engine_cancels = 0;
    uint32_t runtime_passes = 0, cb_returns = 0;
    bool engine_fault = false;
    uint8_t queue[3] = {0xff, 0xff, 0xff};
    const uint32_t irq8 = 1u << 8;
    const bluetooth_irq_routes_t routes = bluetooth_irq_routes();
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};

    if (prepared && configNUMBER_OF_CORES == 1 && routes.ble_irq == 8 &&
        (routes.enabled & irq8) && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
        (RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        vTaskSuspendAll();
        unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        esp_cpu_intr_disable(irq8);
        live_window_active = true;
        installed = c3_sched_route_handoff_native_install(&installer);
        if (installed) {
            live_table_verified =
                r_ip_funcs_p == (uintptr_t *)installer_bundle.image.words &&
                installer_bootstrap.complete &&
                installer_engine.hs_owner.owner == C3_TIMER_COMPONENT &&
                installer_engine.hs_owner.epoch == 2u &&
                installer_engine.hus_owner.owner == C3_TIMER_COMPONENT &&
                installer_engine.hus_owner.epoch == 2u;
            clock_ok = live_table_verified &&
                c3_sched_rt_clock_excluded_now(&installer_services.clock,
                                               &live_alarm_set_coarse, &live_alarm_set_fine);
        } else {
            live_window_active = false;
        }
        esp_cpu_intr_enable(irq8);
        __asm__ volatile("" ::: "memory");
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        (void)xTaskResumeAll();
    }

    bool alarm_armed = false;
    if (installed && clock_ok) {
        live_alarm_target_hs = (live_alarm_set_coarse + 160u) & 0x0fffffffu;
        const uint32_t cb_addr = (uint32_t)(uintptr_t)live_no_radio_alarm_cb;
        memset(live_alarm_node, 0, sizeof live_alarm_node);
        live_alarm_node[4] = (uint8_t)live_alarm_target_hs;
        live_alarm_node[5] = (uint8_t)(live_alarm_target_hs >> 8);
        live_alarm_node[6] = (uint8_t)(live_alarm_target_hs >> 16);
        live_alarm_node[7] = (uint8_t)(live_alarm_target_hs >> 24);
        live_alarm_node[8] = (uint8_t)cb_addr;
        live_alarm_node[9] = (uint8_t)(cb_addr >> 8);
        live_alarm_node[10] = (uint8_t)(cb_addr >> 16);
        live_alarm_node[11] = (uint8_t)(cb_addr >> 24);
        __asm__ volatile("fence iorw,iorw" ::: "memory");
        void (*const set_alarm)(uint32_t) =
            (void (*)(uint32_t))(*(uintptr_t *volatile *)&r_ip_funcs_p)[0x70cu / sizeof(uintptr_t)];
        set_alarm((uint32_t)(uintptr_t)live_alarm_node);
        alarm_armed = true;
        for (unsigned wait_step = 0; wait_step < 50u && live_alarm_cb_calls == 0u; ++wait_step) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        vTaskDelay(pdMS_TO_TICKS(60));
    }

    if (installed) {
        vTaskSuspendAll();
        unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        esp_cpu_intr_disable(irq8);
        cb_calls = live_alarm_cb_calls;
        cb_arg = live_alarm_cb_arg;
        cb_in_isr = live_alarm_cb_in_isr;
        cb_clock_ok = live_alarm_cb_clock_ok;
        fired_coarse = live_alarm_cb_coarse;
        fired_fine = live_alarm_cb_fine;
        engine_alarms = installer_engine.alarm_calls;
        engine_starts = installer_engine.starts;
        engine_cancels = installer_engine.cancellations;
        engine_fault = installer_engine.fault;
        runtime_passes = installer_runtime.runtime.passes;
        cb_returns = installer_callbacks.callback.returned_calls;
        c3_sched_alarm_readback_t hs_rb = {0};
        c3_sched_timer_readback_t hus_rb = {0};
        hs_read_ok = c3_sched_alarm_native_readback(NULL, &hs_rb) &&
            c3_sched_alarm_readback_matches(&hs_rb, UINT32_MAX);
        hus_read_ok = c3_sched_timer_native_readback(NULL, &hus_rb) &&
            c3_sched_timer_readback_matches(&hus_rb, disabled);
        queue_ok = c3_sched_program_indices_capture(queue);
        retired = c3_sched_route_handoff_native_retire(&installer);
        live_window_active = false;
        esp_cpu_intr_enable(irq8);
        __asm__ volatile("" ::: "memory");
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        (void)xTaskResumeAll();
    }

    const bool can_disable = retired && c3_sched_route_handoff_native_can_disable(&installer);
    const bool restored_exact = retired &&
        r_ip_funcs_p == (uintptr_t *)baseline->ip_table &&
        memcmp(r_ip_funcs_p, baseline->image.words, sizeof baseline->image.words) == 0;
    const bool hs_restored = installer_engine.hs_owner.owner == C3_TIMER_NATIVE &&
        installer_engine.hs_owner.epoch == 3u && !installer_engine.hs_owner.uncertain;
    const bool hus_restored = installer_engine.hus_owner.owner == C3_TIMER_NATIVE &&
        installer_engine.hus_owner.epoch == 3u && !installer_engine.hus_owner.uncertain;

    memset(&live_after_routes, 0, sizeof live_after_routes);
    memset(&live_after_receipt, 0, sizeof live_after_receipt);
    const bool post_idle = retired &&
        idle_sample(&live_after_routes, &live_after_receipt, false) &&
        live_after_routes.ip_table == baseline->ip_table &&
        memcmp(live_after_routes.image.words, baseline->image.words, sizeof baseline->image.words) == 0;
    if (retired) {
        log_receipt("after_live_retire", &live_after_receipt);
    }

    const uint32_t diff = (fired_coarse - live_alarm_target_hs) & 0x0fffffffu;
    const int32_t delta_hs = (diff <= 0x07fffffeu)
        ? (int32_t)diff
        : -(int32_t)((live_alarm_target_hs - fired_coarse) & 0x0fffffffu);
    const bool overall_pass = prepared && installed && live_table_verified && clock_ok &&
        alarm_armed && cb_calls == 1u && cb_in_isr && cb_arg == (uint32_t)(uintptr_t)live_alarm_node &&
        cb_clock_ok && delta_hs >= 0 && delta_hs < 16 &&
        engine_alarms == 1u && runtime_passes == 1u && cb_returns == 1u &&
        engine_starts == 0u && engine_cancels == 0u && !engine_fault &&
        hs_read_ok && hus_read_ok && queue_ok && queue[2] == 0u && queue[0] == queue[1] &&
        retired && can_disable && restored_exact && hs_restored && hus_restored && post_idle;

    ESP_LOGI(TAG,
             "live no-radio takeover pass=%d live_wired=%d prepared=%d installed=%d live_ok=%d clock_ok=%d armed=%d "
             "cb_calls=%lu cb_in_isr=%d cb_arg_ok=%d cb_clock_ok=%d target_hs=%08lx fired_hs=%08lx/%lu delta_hs=%ld "
             "engine_alarms=%lu runtime_passes=%lu cb_returns=%lu starts=%lu cancels=%lu fault=%d "
             "hs_disabled=%d hus_disabled=%d queue=%u/%u/%u retired=%d can_disable=%d restored_exact=%d "
             "owners=%d:%lu/%d:%lu post_idle=%d step=%u/%u rel=%u/%u stack_hwm=%u",
             overall_pass, live_wired, prepared, installed, live_table_verified, clock_ok, alarm_armed,
             (unsigned long)cb_calls, cb_in_isr, cb_arg == (uint32_t)(uintptr_t)live_alarm_node,
             cb_clock_ok, (unsigned long)live_alarm_target_hs, (unsigned long)fired_coarse,
             (unsigned long)fired_fine, (long)delta_hs, (unsigned long)engine_alarms,
             (unsigned long)runtime_passes, (unsigned long)cb_returns, (unsigned long)engine_starts,
             (unsigned long)engine_cancels, engine_fault, hs_read_ok, hus_read_ok,
             queue[0], queue[1], queue[2], retired, can_disable, restored_exact,
             (int)installer_engine.hs_owner.owner, (unsigned long)installer_engine.hs_owner.epoch,
             (int)installer_engine.hus_owner.owner, (unsigned long)installer_engine.hus_owner.epoch,
             post_idle, (unsigned)installer_bootstrap.step_started, (unsigned)installer_bootstrap.step_completed,
             (unsigned)installer_bootstrap.release_started, (unsigned)installer_bootstrap.release_completed,
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return overall_pass;
}
#endif
#if C3_SAMPLE_SCHED_LIVE_ACL
extern uintptr_t lld_adv_env[], lld_con_env[];
extern uint8_t *p_llm_env, sdk_cfg_priv_opts[];
extern void r_lld_adv_evt_canceled_cbk_hack(void);
extern void r_lld_con_evt_start_cbk_eco(void);
extern void r_lld_con_evt_canceled_cbk_eco(void);

static c3_sched_route_capture_t live_acl_sync_routes;
static baseline_receipt_t live_acl_sync_receipt;
static DRAM_ATTR uint32_t live_acl_adv_start_cbk, live_acl_adv_cancel_cbk, live_acl_adv_frm_cbk;
static DRAM_ATTR uint32_t live_acl_con_start_cbk, live_acl_con_cancel_cbk, live_acl_con_frm_cbk;
static DRAM_ATTR uint32_t live_acl_con_move_cbk;
static DRAM_ATTR volatile uint32_t live_acl_adv_inserts, live_acl_con_inserts;

static uint8_t live_acl_gatt_buf[64] = "C3-SCHED-OK";
static uint16_t live_acl_gatt_len = 11u;
static uint16_t live_acl_gatt_val_handle;
static volatile uint32_t live_acl_gatt_reads, live_acl_gatt_writes;
static volatile uint32_t live_acl_connects, live_acl_disconnects, live_acl_param_updates;
static volatile int live_acl_last_upd_status = -1;
static volatile uint16_t live_acl_last_conn_itvl, live_acl_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile bool live_acl_connected, live_acl_accepting, live_acl_param_upd_requested;
static int live_acl_adv_rc;
static StaticSemaphore_t live_acl_sync_sem_buf, live_acl_done_sem_buf;
static SemaphoreHandle_t live_acl_sync_sem, live_acl_done_sem;

static uint32_t IRAM_ATTR live_acl_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool IRAM_ATTR live_acl_dram_range(uintptr_t ptr, size_t len)
{
    return ptr && len && ptr <= UINTPTR_MAX - (len - 1u) &&
        esp_ptr_in_dram((const void *)ptr) &&
        esp_ptr_in_dram((const void *)(ptr + len - 1u));
}

static bool IRAM_ATTR live_acl_is_adv_env(uintptr_t node)
{
    if (!node || (node & 3u) || !live_acl_dram_range(node, 36u)) {
        return false;
    }
    const volatile uintptr_t *envs = (const volatile uintptr_t *)lld_adv_env;
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (envs[i] == node) {
            return true;
        }
    }
    return false;
}

static bool IRAM_ATTR live_acl_is_con_env(uintptr_t node)
{
    if (!node || (node & 3u) || !live_acl_dram_range(node, 36u)) {
        return false;
    }
    const volatile uintptr_t *envs = (const volatile uintptr_t *)lld_con_env;
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (envs[i] == node) {
            return true;
        }
    }
    return false;
}

static int IRAM_ATTR live_acl_plan_elt_index(uintptr_t ptr)
{
    if (!ptr || (ptr & 3u) || !live_acl_dram_range(ptr, 14u)) {
        return -1;
    }
    const uintptr_t llm = (uintptr_t)*(uint8_t *volatile *)&p_llm_env;
    if (!live_acl_dram_range(llm, 12u)) {
        return -1;
    }
    const uintptr_t table = *(const volatile uintptr_t *)(llm + 8u);
    if (!live_acl_dram_range(table, (size_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF * 68u)) {
        return -1;
    }
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (table + (uintptr_t)i * 68u + 12u == ptr) {
            return (int)i;
        }
    }
    return -1;
}

static bool IRAM_ATTR live_acl_insert_source(void *ctx, const c3_sched_engine_t *e, uintptr_t node,
                                             const uint8_t raw[36], c3_sched_family_t *fam,
                                             c3_sched_arb_hook_t *hook)
{
    (void)ctx;
    if (!live_rt_table_ready() || e != &installer_engine || !raw || !fam || !hook) {
        return false;
    }
    const uint32_t start_cbk = live_acl_u32_le(raw + 24);
    const uint32_t cancel_cbk = live_acl_u32_le(raw + 32);
    if (live_acl_is_adv_env(node) &&
        start_cbk == live_acl_adv_start_cbk &&
        cancel_cbk == live_acl_adv_cancel_cbk) {
        *fam = C3_SCHED_ADV;
        live_acl_adv_inserts++;
    } else if (live_acl_is_con_env(node) &&
               start_cbk == live_acl_con_start_cbk &&
               cancel_cbk == live_acl_con_cancel_cbk) {
        *fam = C3_SCHED_ACL;
        live_acl_con_inserts++;
    } else {
        return false;
    }
    *hook = (c3_sched_arb_hook_t){
        .profile = C3_ARB_PROFILE_ROM_REV3,
        .verified = true,
        .observed_hook = 0x40001ce0u,
        .verified_default_hook = 0x40001ce0u,
    };
    return true;
}

static bool IRAM_ATTR live_acl_verify_callback(void *ctx, const c3_sched_callback_request_t *r)
{
    if (ctx != &installer_program || !live_rt_table_ready() || !xPortInIsrContext() || !r) {
        return false;
    }
    if (r->domain == C3_NATIVE_CALLBACK_START) {
        return (live_acl_is_adv_env(r->argument_raw) && r->target_raw == live_acl_adv_start_cbk) ||
               (live_acl_is_con_env(r->argument_raw) && r->target_raw == live_acl_con_start_cbk);
    }
    if (r->domain == C3_NATIVE_CALLBACK_CANCEL) {
        return (live_acl_is_adv_env(r->argument_raw) && r->target_raw == live_acl_adv_cancel_cbk) ||
               (live_acl_is_con_env(r->argument_raw) && r->target_raw == live_acl_con_cancel_cbk);
    }
    return false;
}

static bool IRAM_ATTR live_acl_verify_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    (void)ctx;
    if (!live_rt_table_ready() || !xPortInIsrContext() || !r ||
        r->token_raw >= (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF) {
        return false;
    }
    const uintptr_t idx = r->token_raw;
    if (r->target_raw == live_acl_adv_frm_cbk) {
        return live_acl_dram_range(((const volatile uintptr_t *)lld_adv_env)[idx], 36u);
    }
    if (r->target_raw == live_acl_con_frm_cbk) {
        return live_acl_dram_range(((const volatile uintptr_t *)lld_con_env)[idx], 36u);
    }
    return false;
}

static bool IRAM_ATTR live_acl_verify_slice(void *ctx, const c3_sched_engine_t *e)
{
    (void)ctx;
    return live_rt_table_ready() && e == &installer_engine;
}

static bool IRAM_ATTR live_acl_plan_source(void *ctx, const c3_sched_engine_t *e,
                                           c3_sched_plan_entry_operation_t op, uintptr_t p,
                                           size_t n, bool writable)
{
    (void)ctx;
    (void)writable;
    if (!live_rt_table_ready() || e != &installer_engine || !live_acl_dram_range(p, n)) {
        return false;
    }
    if (op == C3_PLAN_ENTRY_SET || op == C3_PLAN_ENTRY_CONFLICT || n == 28u) {
        return live_acl_plan_elt_index(p) >= 0;
    }
    if (op == C3_PLAN_ENTRY_CHK || op == C3_PLAN_ENTRY_INTERVAL ||
        op == C3_PLAN_ENTRY_REQUEST || op == C3_PLAN_ENTRY_OFFSET ||
        op == C3_PLAN_ENTRY_POSITION) {
        return live_acl_plan_elt_index(p) >= 0 || !xPortInIsrContext();
    }
    return false;
}

static bool IRAM_ATTR live_acl_plan_notify(void *ctx, const c3_sched_engine_t *e,
                                           uintptr_t cookie, uint32_t target, uint32_t tag)
{
    (void)ctx;
    if (!live_rt_table_ready() || e != &installer_engine) {
        return false;
    }
    const int idx = live_acl_plan_elt_index(cookie);
    return idx >= 0 && (uint32_t)idx == tag &&
        tag < (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF &&
        target == live_acl_con_move_cbk;
}

static bool IRAM_ATTR live_deny_alarm_source(void *ctx, const c3_sched_engine_t *e,
                                             uintptr_t node, const uint8_t raw[12])
{
    (void)ctx; (void)e; (void)node; (void)raw;
    return false;
}

static bool wire_live_acl_installer_bindings(const c3_sched_route_capture_t *base)
{
    const uint8_t prog_delay = *(const volatile uint8_t *)&rwip_prog_delay;
    if (!base || !prog_delay || prog_delay > 10u ||
        installer_stock.core[17].offset != 0x6fcu ||
        installer_replacement.core[32].offset != 0x864u ||
        !prepare_live_init_parameter()) {
        return false;
    }
    const uint32_t adv_cancel_expected = (uint32_t)(uintptr_t)r_lld_adv_evt_canceled_cbk_hack;
    const uint32_t con_start_expected = (uint32_t)(uintptr_t)r_lld_con_evt_start_cbk_eco;
    const uint32_t con_cancel_expected = (uint32_t)(uintptr_t)r_lld_con_evt_canceled_cbk_eco;
    live_acl_adv_start_cbk = base->image.words[0x1a8u / sizeof(uint32_t)];
    live_acl_adv_cancel_cbk = base->image.words[0x1a4u / sizeof(uint32_t)];
    live_acl_adv_frm_cbk = base->image.words[0x1b4u / sizeof(uint32_t)];
    live_acl_con_start_cbk = base->image.words[0x348u / sizeof(uint32_t)];
    live_acl_con_cancel_cbk = base->image.words[0x33cu / sizeof(uint32_t)];
    live_acl_con_frm_cbk = base->image.words[0x358u / sizeof(uint32_t)];
    live_acl_con_move_cbk = base->image.words[0x5e0u / sizeof(uint32_t)];
    if (live_acl_adv_start_cbk != 0x4000101cu ||
        live_acl_adv_cancel_cbk != adv_cancel_expected ||
        live_acl_adv_frm_cbk != 0x40001028u ||
        live_acl_con_start_cbk != con_start_expected ||
        live_acl_con_cancel_cbk != con_cancel_expected ||
        live_acl_con_frm_cbk != 0x400010ccu ||
        live_acl_con_move_cbk != 0x40000ec4u) {
        return false;
    }
    installer_services.verify_capture = live_verify_capture;
    installer_services.publication_native.verify_context = live_verify_engine;
    installer_services.auxiliary_native.verify_context = live_verify_engine;
    installer_remove.verify_context = live_verify_engine;
    installer_remove.prog_delay = prog_delay;
    installer_insert.source = live_acl_insert_source;
    installer_slice.verify_context = live_acl_verify_slice;
    installer_plan.source = live_acl_plan_source;
    installer_plan.notification = live_acl_plan_notify;
    installer_plan.step_budget = 64u;
    installer_plan.expected_hook = installer_replacement.core[32].target;
    installer_plan.original_set = installer_stock.core[17].target;
    installer_plan.set_profile =
        (installer_stock.core[17].target == (uintptr_t)r_sch_plan_set_hack)
            ? C3_PLAN_SET_ARCHIVE_APPEND
            : C3_PLAN_SET_ROM_COMBINED;
    installer_alarm.source = live_deny_alarm_source;
    installer_init.lifecycle = live_deny_init_lifecycle;
    installer_callbacks.context = &installer_program;
    installer_callbacks.verify_context = live_acl_verify_callback;
    installer_callbacks.source = c3_sched_program_guard_native_source;
    installer_frame.verify_context = live_acl_verify_frame;
    installer_runtime.verify_context = live_verify_runtime;
    installer_runtime.prog_delay = prog_delay;
    return true;
}

static int live_acl_gatt_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                                   struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        uint8_t tmp[sizeof live_acl_gatt_buf];
        uint16_t len;
        portENTER_CRITICAL(&probe_mux);
        len = live_acl_gatt_len;
        if (len > sizeof tmp) {
            len = sizeof tmp;
        }
        memcpy(tmp, live_acl_gatt_buf, len);
        live_acl_gatt_reads++;
        portEXIT_CRITICAL(&probe_mux);
        return os_mbuf_append(ctxt->om, tmp, len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint8_t tmp[sizeof live_acl_gatt_buf];
        uint16_t copied = 0;
        const int rc = ble_hs_mbuf_to_flat(ctxt->om, tmp, sizeof tmp, &copied);
        if (rc == BLE_HS_EMSGSIZE || copied == 0u) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        if (rc != 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        portENTER_CRITICAL(&probe_mux);
        memcpy(live_acl_gatt_buf, tmp, copied);
        live_acl_gatt_len = copied;
        live_acl_gatt_writes++;
        portEXIT_CRITICAL(&probe_mux);
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static const ble_uuid16_t live_acl_svc_uuid = {
    .u = { .type = BLE_UUID_TYPE_16 },
    .value = 0xFFF0,
};
static const ble_uuid16_t live_acl_chr_uuid = {
    .u = { .type = BLE_UUID_TYPE_16 },
    .value = 0xFFF1,
};

static const struct ble_gatt_svc_def live_acl_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &live_acl_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = &live_acl_chr_uuid.u,
                .access_cb = live_acl_gatt_access_cb,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE,
                .val_handle = &live_acl_gatt_val_handle,
            },
            {0},
        },
    },
    {0},
};

static int live_acl_gap_event(struct ble_gap_event *event, void *arg);

static int live_acl_start_adv(void)
{
    static const uint8_t name[] = "C3-Sched-ACL";
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = name;
    fields.name_len = sizeof name - 1u;
    fields.name_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        live_acl_adv_rc = rc;
        return rc;
    }
    static const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = 0x0040,
        .itvl_max = 0x0060,
    };
    rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, NULL, BLE_HS_FOREVER,
                           &params, live_acl_gap_event, NULL);
    live_acl_adv_rc = rc;
    return rc;
}

static int live_acl_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc desc;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            live_acl_connects++;
            live_acl_conn_handle = event->connect.conn_handle;
            live_acl_connected = true;
            if (ble_gap_conn_find(event->connect.conn_handle, &desc) == 0) {
                live_acl_last_conn_itvl = desc.conn_itvl;
            }
            ESP_LOGI(TAG, "live ACL connected count=%lu handle=%u itvl=%u",
                     (unsigned long)live_acl_connects, event->connect.conn_handle,
                     live_acl_last_conn_itvl);
        } else if (live_acl_accepting) {
            (void)live_acl_start_adv();
        }
        break;
    case BLE_GAP_EVENT_CONN_UPDATE:
        live_acl_param_updates++;
        live_acl_last_upd_status = event->conn_update.status;
        if (event->conn_update.status == 0 &&
            ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0) {
            live_acl_last_conn_itvl = desc.conn_itvl;
        }
        ESP_LOGI(TAG, "live ACL conn update status=%d itvl=%u count=%lu",
                 event->conn_update.status, live_acl_last_conn_itvl,
                 (unsigned long)live_acl_param_updates);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        live_acl_disconnects++;
        live_acl_connected = false;
        live_acl_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        ESP_LOGI(TAG, "live ACL disconnected count=%lu reason=%d reads=%lu writes=%lu",
                 (unsigned long)live_acl_disconnects, event->disconnect.reason,
                 (unsigned long)live_acl_gatt_reads, (unsigned long)live_acl_gatt_writes);
        if (live_acl_disconnects < 2u && live_acl_accepting) {
            (void)live_acl_start_adv();
        } else {
            live_acl_accepting = false;
            if (live_acl_done_sem) {
                xSemaphoreGive(live_acl_done_sem);
            }
        }
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (live_acl_accepting && !live_acl_connected && live_acl_disconnects < 2u) {
            (void)live_acl_start_adv();
        }
        break;
    default:
        break;
    }
    return 0;
}

static void live_acl_sync_cb(void)
{
    if (live_acl_sync_sem) {
        xSemaphoreGive(live_acl_sync_sem);
    }
}

static void live_acl_host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static bool post_radio_idle_sample(c3_sched_route_capture_t *routes, baseline_receipt_t *receipt)
{
    c3_sched_startup_image_t publication;
    c3_sched_clock_routes_t clock;
    c3_sched_alarm_readback_t hs;
    c3_sched_timer_readback_t hus;
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};
    bool envs_empty = true;
    portENTER_CRITICAL(&probe_mux);
    unsigned saved_mie = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    receipt->awake = btdm_power_state_active();
    receipt->mie_clear = !(RV_READ_CSR(mstatus) & MSTATUS_MIE);
    if (!receipt->awake) {
        RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
        portEXIT_CRITICAL(&probe_mux);
        return false;
    }
    receipt->irq_before = c3_sched_startup_ble_irq_status() | bluetooth_sources();
    receipt->captured = c3_sched_route_table_capture(routes) &&
        c3_sched_startup_image_capture(&publication) &&
        c3_sched_startup_clock_routes(&clock) &&
        c3_sched_program_indices_capture(receipt->queue) &&
        c3_sched_startup_program_controls(receipt->controls) &&
        c3_sched_alarm_native_readback(NULL, &hs) &&
        c3_sched_timer_native_readback(NULL, &hus);
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (((const volatile uintptr_t *)lld_adv_env)[i] != 0u ||
            ((const volatile uintptr_t *)lld_con_env)[i] != 0u) {
            envs_empty = false;
        }
    }
    if (receipt->captured) {
        receipt->hs_disabled = c3_sched_alarm_readback_matches(&hs, UINT32_MAX);
        receipt->hus_disabled = c3_sched_timer_readback_matches(&hus, disabled);
        if (routes->image.words[0x860 / 4] == 0x40001ce0u) {
            const volatile uint8_t *hook = (const volatile uint8_t *)0x40001ce0u;
            for (size_t i = 0; i < sizeof receipt->hook; ++i) {
                receipt->hook[i] = hook[i];
            }
            receipt->hook_read = true;
        }
    }
    receipt->irq_after = c3_sched_startup_ble_irq_status() | bluetooth_sources();
    receipt->awake = btdm_power_state_active();
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
    portEXIT_CRITICAL(&probe_mux);
    if (!receipt->captured || !receipt->awake || !receipt->mie_clear ||
        receipt->irq_before || receipt->irq_after || receipt->queue[2] ||
        receipt->queue[0] != receipt->queue[1] || !envs_empty ||
        !receipt->hs_disabled || !receipt->hus_disabled) {
        return false;
    }
    const uint8_t zeros[20] = {0};
    receipt->roots_empty = !memcmp(publication.arbiter, zeros, sizeof publication.arbiter) &&
        !memcmp(publication.auxiliary.alarm, zeros, sizeof publication.auxiliary.alarm) &&
        !memcmp(publication.auxiliary.plan, zeros, sizeof publication.auxiliary.plan);
    receipt->controls_idle = false;
    return receipt->roots_empty;
}

static bool probe_installer_live_acl(const c3_sched_route_capture_t *baseline)
{
    memcpy(live_acl_gatt_buf, "C3-SCHED-OK", 11u);
    live_acl_gatt_len = 11u;
    live_acl_gatt_reads = 0;
    live_acl_gatt_writes = 0;
    live_acl_connects = 0;
    live_acl_disconnects = 0;
    live_acl_param_updates = 0;
    live_acl_last_upd_status = -1;
    live_acl_last_conn_itvl = 0;
    live_acl_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    live_acl_connected = false;
    live_acl_accepting = true;
    live_acl_param_upd_requested = false;
    live_acl_adv_rc = -1;
    live_acl_adv_inserts = 0;
    live_acl_con_inserts = 0;
    live_window_active = false;
    installer_hook_preserved = false;

    live_acl_sync_sem = xSemaphoreCreateBinaryStatic(&live_acl_sync_sem_buf);
    live_acl_done_sem = xSemaphoreCreateBinaryStatic(&live_acl_done_sem_buf);

    ble_svc_gap_init();
    ble_svc_gatt_init();
    const int cfg_rc = ble_gatts_count_cfg(live_acl_gatt_svcs);
    const int add_rc = cfg_rc == 0 ? ble_gatts_add_svcs(live_acl_gatt_svcs) : -1;
    const int name_rc = (cfg_rc == 0 && add_rc == 0) ? ble_svc_gap_device_name_set("C3-Sched-ACL") : -1;
    if (cfg_rc != 0 || add_rc != 0 || name_rc != 0) {
        ESP_LOGE(TAG, "live ACL GATT setup failed cfg=%d add=%d name=%d", cfg_rc, add_rc, name_rc);
        return false;
    }

    ble_hs_cfg.sync_cb = live_acl_sync_cb;
    nimble_port_freertos_init(live_acl_host_task);
    const bool synced = xSemaphoreTake(live_acl_sync_sem, pdMS_TO_TICKS(5000)) == pdTRUE;
    ble_addr_t rnd_addr = {0};
    const bool rnd_ok = synced &&
        ble_hs_id_gen_rnd(0, &rnd_addr) == 0 &&
        ble_hs_id_set_rnd(rnd_addr.val) == 0;
    vTaskDelay(pdMS_TO_TICKS(100));

    bool post_sync_idle = false;
    for (unsigned attempt = 0; rnd_ok && attempt < 20u; ++attempt) {
        memset(&live_acl_sync_routes, 0, sizeof live_acl_sync_routes);
        memset(&live_acl_sync_receipt, 0, sizeof live_acl_sync_receipt);
        post_sync_idle = idle_sample(&live_acl_sync_routes, &live_acl_sync_receipt, false);
        if (post_sync_idle) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    const bool sync_routes_match = rnd_ok && post_sync_idle && baseline &&
        live_acl_sync_routes.ip_table == baseline->ip_table &&
        memcmp(live_acl_sync_routes.image.words, baseline->image.words,
               sizeof baseline->image.words) == 0;
    ESP_LOGI(TAG, "live ACL post-sync synced=%d rnd_ok=%d val_handle=%u idle=%d routes_match=%d sdk_cfg_priv_opts[0x44]=%u",
             synced, rnd_ok, (unsigned)live_acl_gatt_val_handle, post_sync_idle, sync_routes_match,
             (unsigned)sdk_cfg_priv_opts[0x44]);

    const bool engine_ok = sync_routes_match && c3_sched_engine_init(&installer_engine, 1, 10, 22500);
    const bool catalog_ok = engine_ok &&
        c3_sched_entry_catalog_decode(live_acl_sync_routes.image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock) &&
        c3_sched_entry_catalog_native_collect_rom(&installer_replacement, &installer_stock);
    const bool bundle_ok = catalog_ok && c3_sched_route_bundle_build_rom(
        live_acl_sync_routes.image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock,
        &installer_replacement, &installer_bundle);
    wire_installer_bootstrap();
    const bool live_wired = bundle_ok && wire_live_acl_installer_bindings(&live_acl_sync_routes);
    installer_stock_table = live_acl_sync_routes.ip_table;
    installer.engine = &installer_engine;
    installer.bootstrap = &installer_bootstrap;
    installer.qualify = check_installer_live_startup;
    installer.qualify_rom_hook = check_installer_live_hook;
    installer.timer_evidence = installer_timer_proof;
    installer.prepare_bindings = c3_sched_bootstrap_services_prepare;
    installer.bindings_context = &installer_services;
    const bool prepared = live_wired && c3_sched_route_handoff_native_prepare(
        &installer, &live_acl_sync_routes.image, live_acl_sync_routes.ip_table,
        &installer_stock, &installer_replacement, &installer_bundle);

    bool installed = false, live_table_verified = false;
    const uint32_t irq8 = 1u << 8;
    const bluetooth_irq_routes_t routes = bluetooth_irq_routes();
    if (prepared && configNUMBER_OF_CORES == 1 && routes.ble_irq == 8 &&
        (routes.enabled & irq8) && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
        (RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        vTaskSuspendAll();
        unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        esp_cpu_intr_disable(irq8);
        live_window_active = true;
        installed = c3_sched_route_handoff_native_install(&installer);
        if (installed) {
            live_table_verified =
                r_ip_funcs_p == (uintptr_t *)installer_bundle.image.words &&
                installer_bootstrap.complete &&
                installer_engine.hs_owner.owner == C3_TIMER_COMPONENT &&
                installer_engine.hs_owner.epoch == 2u &&
                installer_engine.hus_owner.owner == C3_TIMER_COMPONENT &&
                installer_engine.hus_owner.epoch == 2u;
        } else {
            live_window_active = false;
        }
        esp_cpu_intr_enable(irq8);
        __asm__ volatile("" ::: "memory");
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        (void)xTaskResumeAll();
    }

    if (installed && live_table_verified) {
        if (live_acl_start_adv() == 0) {
            ESP_LOGI(TAG, "live ACL advertising started; awaiting central");
        } else {
            ESP_LOGE(TAG, "live ACL ble_gap_adv_start failed rc=%d", live_acl_adv_rc);
        }
        for (unsigned tick = 0; tick < 1800u && live_acl_disconnects < 2u; ++tick) {
            if (live_acl_connects == 1u && live_acl_connected &&
                !live_acl_param_upd_requested && live_acl_gatt_writes >= 12u &&
                live_acl_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
                const struct ble_gap_upd_params upd = {
                    .itvl_min = 24,
                    .itvl_max = 36,
                    .latency = 0,
                    .supervision_timeout = 400,
                    .min_ce_len = 0,
                    .max_ce_len = 0,
                };
                const int upd_rc = ble_gap_update_params(live_acl_conn_handle, &upd);
                live_acl_param_upd_requested = true;
                ESP_LOGI(TAG, "live ACL requested conn param update rc=%d", upd_rc);
            }
            if (xSemaphoreTake(live_acl_done_sem, pdMS_TO_TICKS(50)) == pdTRUE) {
                break;
            }
        }
        live_acl_accepting = false;
        if (ble_gap_adv_active()) {
            (void)ble_gap_adv_stop();
        }
        if (live_acl_connected && live_acl_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            (void)ble_gap_terminate(live_acl_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            for (unsigned wait = 0; wait < 100u && live_acl_connected; ++wait) {
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        }
    }

    bool pre_retire_idle = false;
    for (unsigned wait = 0; installed && wait < 100u; ++wait) {
        memset(&live_after_routes, 0, sizeof live_after_routes);
        memset(&live_after_receipt, 0, sizeof live_after_receipt);
        if (c3_sched_init_entry_empty(&installer_engine) &&
            post_radio_idle_sample(&live_after_routes, &live_after_receipt)) {
            pre_retire_idle = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    uint32_t adv_inserts = 0, con_inserts = 0, removes = 0, pushes = 0;
    uint32_t starts = 0, cancels = 0, alarms = 0;
    uint32_t finish_completed = 0, frame_returns = 0, slice_completed = 0;
    uint32_t plan_completed = 0, runtime_passes = 0, cb_returns = 0;
    bool engine_fault = false, hs_read_ok = false, hus_read_ok = false, queue_ok = false;
    bool retired = false;
    uint8_t queue[3] = {0xff, 0xff, 0xff};
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};

    if (installed) {
        vTaskSuspendAll();
        unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        esp_cpu_intr_disable(irq8);
        adv_inserts = live_acl_adv_inserts;
        con_inserts = live_acl_con_inserts;
        removes = installer_remove.service.completed;
        pushes = installer_program.pushes;
        starts = installer_engine.starts;
        cancels = installer_engine.cancellations;
        alarms = installer_engine.alarm_calls;
        engine_fault = installer_engine.fault;
        finish_completed = installer_finish.completed;
        frame_returns = installer_frame.returned_calls;
        slice_completed = installer_slice.service.completed;
        plan_completed = installer_plan.service.completed;
        runtime_passes = installer_runtime.runtime.passes;
        cb_returns = installer_callbacks.callback.returned_calls;
        c3_sched_alarm_readback_t hs_rb = {0};
        c3_sched_timer_readback_t hus_rb = {0};
        hs_read_ok = c3_sched_alarm_native_readback(NULL, &hs_rb) &&
            c3_sched_alarm_readback_matches(&hs_rb, UINT32_MAX);
        hus_read_ok = c3_sched_timer_native_readback(NULL, &hus_rb) &&
            c3_sched_timer_readback_matches(&hus_rb, disabled);
        queue_ok = c3_sched_program_indices_capture(queue);
        retired = c3_sched_route_handoff_native_retire(&installer);
        live_window_active = false;
        esp_cpu_intr_enable(irq8);
        __asm__ volatile("" ::: "memory");
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
        __asm__ volatile("" ::: "memory");
        (void)xTaskResumeAll();
    }

    const bool can_disable = retired && c3_sched_route_handoff_native_can_disable(&installer);
    const bool restored_exact = retired &&
        r_ip_funcs_p == (uintptr_t *)live_acl_sync_routes.ip_table &&
        memcmp(r_ip_funcs_p, live_acl_sync_routes.image.words,
               sizeof live_acl_sync_routes.image.words) == 0;
    const bool hs_restored = installer_engine.hs_owner.owner == C3_TIMER_NATIVE &&
        installer_engine.hs_owner.epoch == 3u && !installer_engine.hs_owner.uncertain;
    const bool hus_restored = installer_engine.hus_owner.owner == C3_TIMER_NATIVE &&
        installer_engine.hus_owner.epoch == 3u && !installer_engine.hus_owner.uncertain;

    memset(&live_after_routes, 0, sizeof live_after_routes);
    memset(&live_after_receipt, 0, sizeof live_after_receipt);
    const bool post_idle = retired &&
        post_radio_idle_sample(&live_after_routes, &live_after_receipt) &&
        live_after_routes.ip_table == live_acl_sync_routes.ip_table &&
        memcmp(live_after_routes.image.words, live_acl_sync_routes.image.words,
               sizeof live_acl_sync_routes.image.words) == 0;
    if (retired) {
        log_receipt("after_live_acl_retire", &live_after_receipt);
    }

    const bool overall_pass = synced && post_sync_idle && sync_routes_match &&
        live_wired && prepared && installed && live_table_verified &&
        live_acl_adv_rc == 0 && live_acl_connects == 2u && live_acl_disconnects == 2u &&
        live_acl_gatt_reads >= 31u && live_acl_gatt_writes >= 30u &&
        live_acl_param_upd_requested && live_acl_param_updates >= 1u &&
        live_acl_last_upd_status == 0 &&
        adv_inserts > 0u && con_inserts > 0u && removes > 0u && pushes > 0u &&
        starts > 0u && finish_completed > 0u && frame_returns > 0u &&
        slice_completed > 0u && plan_completed > 0u && runtime_passes > 0u &&
        cb_returns >= starts && alarms == 0u && !engine_fault &&
        pre_retire_idle && hs_read_ok && hus_read_ok && queue_ok && queue[2] == 0u &&
        retired && can_disable && restored_exact && hs_restored && hus_restored && post_idle;

    ESP_LOGI(TAG,
             "live ACL takeover pass=%d synced=%d sync_idle=%d live_wired=%d prepared=%d installed=%d live_ok=%d "
             "adv_rc=%d connects=%lu disconnects=%lu gatt_reads=%lu gatt_writes=%lu "
             "param_upd_req=%d param_updates=%lu upd_status=%d conn_itvl=%u "
             "adv_inserts=%lu con_inserts=%lu removes=%lu pushes=%lu starts=%lu cancels=%lu alarms=%lu "
             "finish_completed=%lu frame_returns=%lu slice_completed=%lu plan_completed=%lu "
             "runtime_passes=%lu cb_returns=%lu fault=%d pre_retire_idle=%d hs_disabled=%d hus_disabled=%d "
             "queue=%u/%u/%u retired=%d can_disable=%d restored_exact=%d owners=%d:%lu/%d:%lu "
             "post_idle=%d step=%u/%u rel=%u/%u stack_hwm=%u",
             overall_pass, synced, post_sync_idle, live_wired, prepared, installed, live_table_verified,
             live_acl_adv_rc, (unsigned long)live_acl_connects, (unsigned long)live_acl_disconnects,
             (unsigned long)live_acl_gatt_reads, (unsigned long)live_acl_gatt_writes,
             live_acl_param_upd_requested, (unsigned long)live_acl_param_updates,
             live_acl_last_upd_status, (unsigned)live_acl_last_conn_itvl,
             (unsigned long)adv_inserts, (unsigned long)con_inserts, (unsigned long)removes,
             (unsigned long)pushes, (unsigned long)starts, (unsigned long)cancels, (unsigned long)alarms,
             (unsigned long)finish_completed, (unsigned long)frame_returns, (unsigned long)slice_completed,
             (unsigned long)plan_completed, (unsigned long)runtime_passes, (unsigned long)cb_returns,
             engine_fault, pre_retire_idle, hs_read_ok, hus_read_ok,
             queue[0], queue[1], queue[2], retired, can_disable, restored_exact,
             (int)installer_engine.hs_owner.owner, (unsigned long)installer_engine.hs_owner.epoch,
             (int)installer_engine.hus_owner.owner, (unsigned long)installer_engine.hus_owner.epoch,
             post_idle, (unsigned)installer_bootstrap.step_started, (unsigned)installer_bootstrap.step_completed,
             (unsigned)installer_bootstrap.release_started, (unsigned)installer_bootstrap.release_completed,
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return overall_pass;
}
#endif
#endif

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    bluetooth_irq_routes_t before_init = bluetooth_irq_routes();
    ESP_ERROR_CHECK(nimble_port_init());
    bluetooth_irq_routes_t after_init = bluetooth_irq_routes();
    log_irq_routes("before controller init", before_init);
    log_irq_routes("after controller enable", after_init);
    baseline_receipt_t first = {0}, last = {0};
    bool first_idle = idle_sample(&first_routes, &first, false);
    vTaskDelay(pdMS_TO_TICKS(500));
    bool last_idle = idle_sample(&last_routes, &last, false);
    bool stable = first.captured && last.captured && first_routes.ip_table == last_routes.ip_table &&
        memcmp(first_routes.image.words, last_routes.image.words, sizeof first_routes.image.words) == 0;
    ESP_LOGI(TAG, "pre-host baseline idle=%d/%d routes_stable=%d insert=%08lx hook=%08lx",
             first_idle, last_idle, stable, (unsigned long)last_routes.image.words[0x6b0 / 4],
             (unsigned long)last_routes.image.words[0x860 / 4]);
    log_receipt("first", &first);
    log_receipt("last", &last);
#if C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT
#if C3_SAMPLE_SCHED_LIVE_NO_RADIO
    if (!first_idle || !last_idle || !stable || !probe_installer_live_no_radio(&last_routes)) {
        return;
    }
#elif C3_SAMPLE_SCHED_LIVE_ACL
    if (!first_idle || !last_idle || !stable || !probe_installer_live_acl(&last_routes)) {
        return;
    }
    return;
#else
    if (!first_idle || !last_idle || !stable || !probe_installer_refusal(&last_routes)) {
        return;
    }
#endif
#endif
    /* Witness the pinned ROM profile without authorizing installation. */
    bool rom_insert = stable && last_routes.image.words[0x6b0 / 4] == 0x40001500u;
    bool hook_stable = first.hook_read && last.hook_read &&
        memcmp(first.hook, last.hook, sizeof first.hook) == 0;
    bool rom_zero_hook = hook_stable &&
        !(last.hook[0] | last.hook[1] | last.hook[2] | last.hook[3]);
    ESP_LOGI(TAG, "takeover baseline rom_insert=%d rom_zero_hook=%d idle_pair=%d",
             rom_insert, rom_zero_hook, first_idle && last_idle);
#if C3_SAMPLE_SCHED_TABLE_SWAP
    if (first_idle && last_idle && stable) {
        bool swapped = probe_table_swap(&last_routes);
        baseline_receipt_t after_swap = {0};
        bool idle = idle_sample(&last_routes, &after_swap, false);
        ESP_LOGI(TAG, "identical table swap verified=%d restored_idle=%d", swapped, idle);
    }
#endif
#if C3_SAMPLE_SCHED_CHANGED_ROUTE
    if (first_idle && last_idle && stable) {
        bool ran = probe_changed_route(&last_routes);
        baseline_receipt_t after = {0};
        bool idle = idle_sample(&last_routes, &after, false);
        ESP_LOGI(TAG, "planner NULL route verified=%d calls=%u restored_idle=%d", ran, changed_calls, idle);
        if (ran && idle) {
            bool dispatched = probe_rom_dispatch(&last_routes);
            baseline_receipt_t after_dispatch = {0};
            bool restored = idle_sample(&last_routes, &after_dispatch, false);
            ESP_LOGI(TAG, "ROM planner dispatch verified=%d calls=%u args_ok=%d restored_idle=%d",
                     dispatched, planner_calls, planner_args_ok, restored);
        }
    }
#endif
#if C3_SAMPLE_SCHED_ALARM_PROBE
    if (first_idle && last_idle && stable) {
        extern bool c3_scheduler_alarm_probe(void);
        bool retired = c3_scheduler_alarm_probe();
        baseline_receipt_t after = {0};
        bool controller_idle = idle_sample(&last_routes, &after, false);
        ESP_LOGI(TAG, "independent timer probe retired=%d controller_idle=%d", retired, controller_idle);
    }
#endif
#if C3_SAMPLE_SCHED_HS_ROUTE
    if (first_idle && last_idle && stable) {
        bool retired = probe_controller_alarm(&last_routes);
        baseline_receipt_t after = {0};
        bool idle = idle_sample(&last_routes, &after, false);
        ESP_LOGI(TAG, "controller HS probe retired=%d restored_idle=%d", retired, idle);
        if (!retired || !idle) {
            return;
        }
    }
#endif
#if C3_SAMPLE_SCHED_HUS_ROUTE
    if (first_idle && last_idle && stable) {
        bool retired = probe_hus(&last_routes);
        baseline_receipt_t after = {0};
        bool idle = idle_sample(&last_routes, &after, false);
        ESP_LOGI(TAG, "controller HUS probe retired=%d restored_idle=%d", retired, idle);
        if (!retired || !idle) {
            return;
        }
    }
#endif
#if C3_SAMPLE_SCHED_ADV_ROUTE
    if (first_idle && last_idle && stable) {
        probe_advertising_route(&last_routes);
    }
#endif
#if C3_SAMPLE_ACL_HOOK_TRACE
    c3_acl_trace_task_start();
#if C3_SAMPLE_SCHED_ACL_TABLE_COPY || C3_SAMPLE_SCHED_ACL_INSERT_FORWARDER
    active_acl_copy_task_handle = xTaskCreateStatic(
        active_acl_copy_task, "acl_table_copy", sizeof active_acl_copy_stack,
        NULL, tskIDLE_PRIORITY + 1, active_acl_copy_stack, &active_acl_copy_tcb);
    ESP_ERROR_CHECK(active_acl_copy_task_handle == NULL ? ESP_ERR_NO_MEM : ESP_OK);
#endif
    ble_hs_cfg.sync_cb = acl_probe_sync;
    nimble_port_freertos_init(acl_probe_host);
    ESP_LOGI(TAG, "read-only ACL hook trace active; connect and keep link alive");
#endif
}
