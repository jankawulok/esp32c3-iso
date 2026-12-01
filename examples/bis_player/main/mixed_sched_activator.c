#include "mixed_sched_activator.h"

#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES && C3_CIS_RE_RT_SCHED

#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_rt_sched.h"

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Replacement scheduler takeover requires controller modem sleep disabled"
#endif

static const char *TAG = "mixed_sched";
static DRAM_ATTR volatile bool live_window_active;

static unsigned IRAM_ATTR mixed_rt_finish_begin(void)
{
    const unsigned ticket = c3_acl_controller_rx_end_before();
    if (ticket) {
        c3_acl_epoch_transition_begin();
    }
    return ticket;
}

static void IRAM_ATTR mixed_rt_finish_end(unsigned token)
{
    if (!token) {
        return;
    }
    c3_acl_epoch_transition_end();
    c3_acl_controller_rx_end_after(token);
}

bool mixed_sched_activate(void)
{
    if (live_window_active || c3_rt_sched_state()->active) {
        return false;
    }
    const bool installed = c3_rt_sched_activate(mixed_rt_finish_begin, mixed_rt_finish_end);
    live_window_active = installed;
    const c3_rt_sched_t *st = c3_rt_sched_state();
    ESP_LOGI(TAG,
             "activate engine=1 catalog=1 bundle=1 wired=1 prepared=1 installed=%d live_ok=%d "
             "table=%08lx->%08lx step=9/9 rt_sched=1",
             installed, (int)(installed && st->active),
             (unsigned long)st->stock_table, (unsigned long)st->table);
    return installed;
}

bool mixed_sched_retire(void)
{
    if (!live_window_active || !c3_rt_sched_state()->active) {
        return false;
    }
    c3_rt_sched_stats_t stats = {0};
    const bool retired = c3_rt_sched_retire(&stats);
    live_window_active = false;
    const bool pass = retired && !stats.fault && stats.inserts > 0u && stats.ends > 0u;
    ESP_LOGI(TAG,
             "mixed replacement takeover pass=%d rt_sched=1 inserts=%lu removes=%lu starts=%lu "
             "cancels=%lu pushes=%lu ends=%lu skips=%lu insert_us_max=%lu fault=%u "
             "retired=%d stack_hwm=%u",
             pass, (unsigned long)stats.inserts, (unsigned long)stats.removes,
             (unsigned long)stats.starts, (unsigned long)stats.cancels,
             (unsigned long)stats.pushes, (unsigned long)stats.ends,
             (unsigned long)stats.skips, (unsigned long)stats.insert_us_max,
             (unsigned)stats.fault, retired, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return pass;
}

#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES

#include <inttypes.h>
#include <string.h>
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupts.h"
#include "soc/soc.h"
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_sched_alarm_native.h"
#include "c3_sched_bootstrap_services.h"
#include "c3_sched_routes.h"
#include "c3_sched_timer_native.h"

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Replacement scheduler takeover requires controller modem sleep disabled"
#endif

static const char *TAG = "mixed_sched";
static portMUX_TYPE mixed_mux = portMUX_INITIALIZER_UNLOCKED;

extern uintptr_t *r_ip_funcs_p;
extern bool btdm_power_state_active(void);
extern uint8_t rwip_prog_delay, rwip_param[];
extern uint8_t *p_llm_env;
extern uintptr_t lld_adv_env[], lld_con_env[];
extern void r_sch_plan_set_hack(void);
extern void r_lld_adv_evt_canceled_cbk_hack(void);
extern void r_lld_con_evt_start_cbk_eco(void);
extern void r_lld_con_evt_canceled_cbk_eco(void);
extern void r_lld_con_frm_cbk(void);

static c3_sched_route_capture_t baseline_routes;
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
static uintptr_t installer_stock_table;

static DRAM_ATTR volatile bool live_window_active;
static DRAM_ATTR uint32_t adv_start_cbk, adv_cancel_cbk, adv_frm_cbk;
static DRAM_ATTR uint32_t con_start_cbk, con_cancel_cbk, con_frm_cbk, con_move_cbk;
static DRAM_ATTR volatile uint32_t adv_inserts, con_inserts, bis_inserts;

typedef struct {
    uint32_t irq_before, irq_after;
    uint8_t queue[3], hook[4];
    bool awake, mie_clear, captured, hs_disabled, hus_disabled, hook_read;
    bool roots_empty, controls_idle;
    _Alignas(4) uint16_t controls[16];
} mixed_idle_receipt_t;

static mixed_idle_receipt_t baseline_receipt, after_receipt;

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

static uint32_t bluetooth_sources(void)
{
    const uint32_t mask = (1u << ETS_BT_MAC_INTR_SOURCE) |
        (1u << ETS_BT_BB_INTR_SOURCE) | (1u << ETS_BT_BB_NMI_SOURCE) |
        (1u << ETS_RWBT_INTR_SOURCE) | (1u << ETS_RWBT_NMI_SOURCE) |
        (1u << ETS_RWBLE_INTR_SOURCE) | (1u << ETS_RWBLE_NMI_SOURCE);
    return *(volatile const uint32_t *)INTERRUPT_CORE0_INTR_STATUS_0_REG & mask;
}

static uint32_t IRAM_ATTR u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool IRAM_ATTR dram_range(uintptr_t ptr, size_t len)
{
    return ptr && len && ptr <= UINTPTR_MAX - (len - 1u) &&
        esp_ptr_in_dram((const void *)ptr) &&
        esp_ptr_in_dram((const void *)(ptr + len - 1u));
}

static bool IRAM_ATTR is_adv_env(uintptr_t node)
{
    if (!node || (node & 3u) || !dram_range(node, 36u)) {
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

static bool IRAM_ATTR is_con_env(uintptr_t node)
{
    if (!node || (node & 3u) || !dram_range(node, 36u)) {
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

static int IRAM_ATTR plan_elt_index(uintptr_t ptr)
{
    if (!ptr || (ptr & 3u) || !dram_range(ptr, 14u)) {
        return -1;
    }
    const uintptr_t llm = (uintptr_t)*(uint8_t *volatile *)&p_llm_env;
    if (!dram_range(llm, 12u)) {
        return -1;
    }
    const uintptr_t table = *(const volatile uintptr_t *)(llm + 8u);
    if (!dram_range(table, (size_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF * 68u)) {
        return -1;
    }
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (table + (uintptr_t)i * 68u + 12u == ptr) {
            return (int)i;
        }
    }
    return -1;
}

static bool sample_idle(c3_sched_route_capture_t *routes, mixed_idle_receipt_t *receipt, bool check_controls, bool verify_baseline)
{
    c3_sched_startup_image_t publication;
    c3_sched_clock_routes_t clock;
    c3_sched_alarm_readback_t hs;
    c3_sched_timer_readback_t hus;
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};
    bool envs_empty = true;
    if (routes) {
        memset(routes, 0, sizeof *routes);
    }
    memset(receipt, 0, sizeof *receipt);
    portENTER_CRITICAL(&mixed_mux);
    unsigned saved_mie = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    receipt->awake = btdm_power_state_active();
    receipt->mie_clear = !(RV_READ_CSR(mstatus) & MSTATUS_MIE);
    if (!receipt->awake) {
        RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
        portEXIT_CRITICAL(&mixed_mux);
        return false;
    }
    receipt->irq_before = c3_sched_startup_ble_irq_status() | bluetooth_sources();
    const bool table_ok = routes
        ? c3_sched_route_table_capture(routes)
        : (verify_baseline
               ? ((uintptr_t)r_ip_funcs_p == baseline_routes.ip_table &&
                  memcmp(r_ip_funcs_p, baseline_routes.image.words,
                         sizeof baseline_routes.image.words) == 0)
               : ((uintptr_t)r_ip_funcs_p == (uintptr_t)installer_bundle.image.words));
    receipt->captured = table_ok &&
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
        const uint32_t hook_word = routes ? routes->image.words[0x860u / 4u]
                                          : ((const volatile uint32_t *)r_ip_funcs_p)[0x860u / 4u];
        if (hook_word == 0x40001ce0u) {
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
    portEXIT_CRITICAL(&mixed_mux);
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
    receipt->controls_idle = true;
    for (size_t i = 0; i < sizeof receipt->controls / sizeof receipt->controls[0]; ++i) {
        if (receipt->controls[i] != 0x0018u) {
            receipt->controls_idle = false;
            break;
        }
    }
    return receipt->roots_empty && (!check_controls || receipt->controls_idle);
}

static bool excluded_idle_with_table(uintptr_t expected_table)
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

static bool IRAM_ATTR timer_window_verify(void *context, bool replacement_live,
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
    if ((replacement_live && !installer.store_attempted) ||
        !excluded_idle_with_table(table) ||
        !c3_sched_init_entry_idle(&installer_engine) ||
        !c3_sched_startup_image_verify(NULL, expected_roots, expected_aux) ||
        !excluded_idle_with_table(table)) {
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
    .engine = &installer_engine,
    .verify = timer_window_verify,
};

static bool IRAM_ATTR timer_evidence_cb(void *context, bool replacement_live,
                                        c3_sched_route_timer_evidence_t *evidence)
{
    (void)context;
    return c3_sched_bootstrap_timer_capture(&installer_timer_source, replacement_live, evidence);
}

static bool check_program_controls(uintptr_t mapping)
{
    uint16_t controls[16];
    if (!mapping || !excluded_idle_with_table(installer_stock_table) ||
        !c3_sched_startup_program_controls(controls)) {
        return false;
    }
    for (size_t i = 0; i < sizeof controls / sizeof controls[0]; ++i) {
        const volatile uint16_t *control = (const volatile uint16_t *)(mapping + 16u * i);
        if (*control != controls[i]) {
            return false;
        }
    }
    return c3_sched_program_capture_native_mapping() == mapping &&
        excluded_idle_with_table(installer_stock_table);
}

static bool IRAM_ATTR check_live_startup(void *context, c3_sched_route_stage_t stage,
                                        const c3_sched_engine_t *engine, uint32_t generation)
{
    (void)context;
    if (engine != &installer_engine || generation != 1u) {
        return false;
    }
    if (stage == C3_ROUTE_BEFORE_READ) {
        return excluded_idle_with_table(installer_stock_table);
    }
    if (stage == C3_ROUTE_BEFORE_STORE) {
        if (!excluded_idle_with_table(installer_stock_table)) {
            return false;
        }
        c3_sched_startup_image_t images;
        const uint8_t zeros[20] = {0};
        if (!c3_sched_entry_bootstrap_preflight(&installer_bootstrap, engine, &installer_replacement) ||
            !c3_sched_bootstrap_services_shape_valid(&installer_services) ||
            !c3_sched_startup_image_capture(&images) ||
            memcmp(images.arbiter, zeros, sizeof images.arbiter) != 0 ||
            memcmp(images.auxiliary.alarm, zeros, sizeof images.auxiliary.alarm) != 0 ||
            memcmp(images.auxiliary.plan, zeros, sizeof images.auxiliary.plan) != 0 ||
            !c3_sched_startup_clock_routes(&installer_services.clock_routes) ||
            !c3_sched_startup_image_verify(NULL, images.arbiter, &images.auxiliary)) {
            return false;
        }
        memcpy(installer_services.arbiter_roots, images.arbiter, sizeof images.arbiter);
        installer_services.auxiliary_image = images.auxiliary;
        c3_sched_route_timer_evidence_t timer_evidence;
        if (!timer_evidence_cb(NULL, false, &timer_evidence)) {
            return false;
        }
        const uintptr_t mapping = c3_sched_program_capture_native_mapping();
        return check_program_controls(mapping);
    }
    if (stage == C3_ROUTE_AFTER_STORE || stage == C3_ROUTE_BEFORE_RETIRE) {
        return excluded_idle_with_table((uintptr_t)installer_bundle.image.words) &&
            installer.activated && installer_bootstrap.complete &&
            installer_services.complete;
    }
    if (stage == C3_ROUTE_AFTER_RESTORE) {
        return excluded_idle_with_table(installer_stock_table) &&
            !installer_bootstrap.complete;
    }
    return false;
}

static bool IRAM_ATTR check_live_hook(void *context, c3_sched_route_stage_t stage,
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
    if (!excluded_idle_with_table(expected_table)) {
        return false;
    }
    const size_t hook_slot = 0x860u / sizeof(uintptr_t);
    const volatile uintptr_t *table = r_ip_funcs_p;
    const volatile uint8_t *rom_hook = (const volatile uint8_t *)0x40001ce0u;
    return table[hook_slot] == 0x40001ce0u &&
        installer_bundle.image.words[hook_slot] == table[hook_slot] &&
        (rom_hook[0] | rom_hook[1] | rom_hook[2] | rom_hook[3]) == 0;
}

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

static bool IRAM_ATTR live_deny_alarm_source(void *ctx, const c3_sched_engine_t *e,
                                             uintptr_t node, const uint8_t raw[12])
{
    (void)ctx; (void)e; (void)node; (void)raw;
    return false;
}

static bool IRAM_ATTR live_insert_source(void *ctx, const c3_sched_engine_t *e, uintptr_t node,
                                         const uint8_t raw[36], c3_sched_family_t *fam,
                                         c3_sched_arb_hook_t *hook)
{
    (void)ctx;
    if (!live_rt_table_ready() || e != &installer_engine || !raw || !fam || !hook) {
        return false;
    }
    const uint32_t start_cbk = u32_le(raw + 24);
    const uint32_t cancel_cbk = u32_le(raw + 32);
    if (is_adv_env(node) &&
        start_cbk == adv_start_cbk &&
        cancel_cbk == adv_cancel_cbk) {
        *fam = C3_SCHED_ADV;
        adv_inserts++;
    } else if (is_con_env(node) &&
               start_cbk == con_start_cbk &&
               cancel_cbk == con_cancel_cbk) {
        *fam = C3_SCHED_ACL;
        con_inserts++;
    } else if (c3_acl_controller_noop_is_node(node, start_cbk, cancel_cbk)) {
        *fam = C3_SCHED_BIS;
        bis_inserts++;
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

static bool IRAM_ATTR live_verify_callback(void *ctx, const c3_sched_callback_request_t *r)
{
    if (ctx != &installer_program || !live_rt_table_ready() || !xPortInIsrContext() || !r) {
        return false;
    }
    if (r->domain == C3_NATIVE_CALLBACK_START) {
        return (is_adv_env(r->argument_raw) && r->target_raw == adv_start_cbk) ||
               (is_con_env(r->argument_raw) && r->target_raw == con_start_cbk) ||
               c3_acl_controller_noop_verify_callback(r->argument_raw, r->target_raw, false);
    }
    if (r->domain == C3_NATIVE_CALLBACK_CANCEL) {
        return (is_adv_env(r->argument_raw) && r->target_raw == adv_cancel_cbk) ||
               (is_con_env(r->argument_raw) && r->target_raw == con_cancel_cbk) ||
               c3_acl_controller_noop_verify_callback(r->argument_raw, r->target_raw, true);
    }
    return false;
}

static bool IRAM_ATTR live_verify_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    (void)ctx;
    if (!live_rt_table_ready() || !xPortInIsrContext() || !r) {
        return false;
    }
    /* BIS RX uses an explicit software token (>= MAX_ACT_EFF); verify it
     * before checking activity-indexed controller frame callbacks. */
    if (c3_acl_controller_rx_verify_frame(r->target_raw, r->token_raw)) {
        return true;
    }
    if (r->token_raw >= (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF) {
        return false;
    }
    const uintptr_t idx = r->token_raw;
    if (r->target_raw == adv_frm_cbk) {
        return dram_range(((const volatile uintptr_t *)lld_adv_env)[idx], 36u);
    }
    if (r->target_raw == con_frm_cbk) {
        return dram_range(((const volatile uintptr_t *)lld_con_env)[idx], 36u);
    }
    return false;
}

static bool IRAM_ATTR live_verify_slice(void *ctx, const c3_sched_engine_t *e)
{
    (void)ctx;
    return live_rt_table_ready() && e == &installer_engine;
}

static bool IRAM_ATTR live_plan_source(void *ctx, const c3_sched_engine_t *e,
                                       c3_sched_plan_entry_operation_t op, uintptr_t p,
                                       size_t n, bool writable)
{
    (void)ctx;
    (void)writable;
    if (!live_rt_table_ready() || e != &installer_engine || !dram_range(p, n)) {
        return false;
    }
    if (op == C3_PLAN_ENTRY_SET || op == C3_PLAN_ENTRY_CONFLICT || n == 28u) {
        return plan_elt_index(p) >= 0;
    }
    if (op == C3_PLAN_ENTRY_CHK || op == C3_PLAN_ENTRY_INTERVAL ||
        op == C3_PLAN_ENTRY_REQUEST || op == C3_PLAN_ENTRY_OFFSET ||
        op == C3_PLAN_ENTRY_POSITION) {
        return plan_elt_index(p) >= 0 || !xPortInIsrContext();
    }
    return false;
}

static bool IRAM_ATTR live_plan_notify(void *ctx, const c3_sched_engine_t *e,
                                       uintptr_t cookie, uint32_t target, uint32_t tag)
{
    (void)ctx;
    if (!live_rt_table_ready() || e != &installer_engine) {
        return false;
    }
    const int idx = plan_elt_index(cookie);
    return idx >= 0 && (uint32_t)idx == tag &&
        tag < (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF &&
        target == con_move_cbk;
}

static unsigned IRAM_ATTR mixed_finish_begin(void *ctx, c3_sched_finish_kind_t kind)
{
    (void)ctx;
    if (kind != C3_FINISH_END) {
        return 0u;
    }
    const unsigned ticket = c3_acl_controller_rx_end_before();
    if (ticket) {
        c3_acl_epoch_transition_begin();
    }
    return ticket;
}

static void IRAM_ATTR mixed_finish_end(void *ctx, c3_sched_finish_kind_t kind,
                                       unsigned token, c3_sched_finish_result_t result)
{
    (void)ctx;
    (void)result;
    if (kind != C3_FINISH_END || !token) {
        return;
    }
    c3_acl_epoch_transition_end();
    c3_acl_controller_rx_end_after(token);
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

static void wire_bootstrap(void)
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

static bool wire_bindings(const c3_sched_route_capture_t *base)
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
    const uint32_t con_frm_expected = (uint32_t)(uintptr_t)r_lld_con_frm_cbk;
    adv_start_cbk = base->image.words[0x1a8u / sizeof(uint32_t)];
    adv_cancel_cbk = base->image.words[0x1a4u / sizeof(uint32_t)];
    adv_frm_cbk = base->image.words[0x1b4u / sizeof(uint32_t)];
    con_start_cbk = base->image.words[0x348u / sizeof(uint32_t)];
    con_cancel_cbk = base->image.words[0x33cu / sizeof(uint32_t)];
    con_frm_cbk = base->image.words[0x358u / sizeof(uint32_t)];
    con_move_cbk = base->image.words[0x5e0u / sizeof(uint32_t)];
    ESP_LOGI(TAG,
             "live routes adv=%08lx/%08lx/%08lx con=%08lx/%08lx/%08lx move=%08lx "
             "(exp adv=%08lx con=%08lx/%08lx/%08lx)",
             (unsigned long)adv_start_cbk, (unsigned long)adv_cancel_cbk, (unsigned long)adv_frm_cbk,
             (unsigned long)con_start_cbk, (unsigned long)con_cancel_cbk, (unsigned long)con_frm_cbk,
             (unsigned long)con_move_cbk, (unsigned long)adv_cancel_expected,
             (unsigned long)con_start_expected, (unsigned long)con_cancel_expected,
             (unsigned long)con_frm_expected);
    if (adv_start_cbk != 0x4000101cu ||
        adv_cancel_cbk != adv_cancel_expected ||
        adv_frm_cbk != 0x40001028u ||
        con_start_cbk != con_start_expected ||
        con_cancel_cbk != con_cancel_expected ||
        con_frm_cbk != con_frm_expected ||
        con_move_cbk != 0x40000ec4u) {
        return false;
    }
    installer_services.verify_capture = live_verify_capture;
    installer_services.publication_native.verify_context = live_verify_engine;
    installer_services.auxiliary_native.verify_context = live_verify_engine;
    installer_remove.verify_context = live_verify_engine;
    installer_remove.prog_delay = prog_delay;
    installer_insert.source = live_insert_source;
    installer_slice.verify_context = live_verify_slice;
    installer_plan.source = live_plan_source;
    installer_plan.notification = live_plan_notify;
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
    installer_callbacks.verify_context = live_verify_callback;
    installer_callbacks.source = c3_sched_program_guard_native_source;
    installer_frame.verify_context = live_verify_frame;
    installer_runtime.verify_context = live_verify_runtime;
    installer_runtime.prog_delay = prog_delay;
    installer_runtime.finish_observer_context = NULL;
    installer_runtime.finish_observer_begin = mixed_finish_begin;
    installer_runtime.finish_observer_end = mixed_finish_end;
    return true;
}

bool mixed_sched_activate(void)
{
    if (live_window_active || installer.activated) {
        return false;
    }
    adv_inserts = 0;
    con_inserts = 0;
    bis_inserts = 0;

    bool idle_ok = false;
    for (unsigned attempt = 0; attempt < 25u; ++attempt) {
        if (sample_idle(&baseline_routes, &baseline_receipt, false, false)) {
            idle_ok = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!idle_ok) {
        ESP_LOGE(TAG,
                 "baseline idle check failed awake=%d cap=%d irq=%08lx/%08lx q=%u/%u/%u hs=%d hus=%d roots=%d",
                 baseline_receipt.awake, baseline_receipt.captured,
                 (unsigned long)baseline_receipt.irq_before, (unsigned long)baseline_receipt.irq_after,
                 baseline_receipt.queue[0], baseline_receipt.queue[1], baseline_receipt.queue[2],
                 baseline_receipt.hs_disabled, baseline_receipt.hus_disabled, baseline_receipt.roots_empty);
        return false;
    }

    const bool engine_ok = c3_sched_engine_init(&installer_engine, 1, 10, 22500);
    const bool catalog_ok = engine_ok &&
        c3_sched_entry_catalog_decode(baseline_routes.image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock) &&
        c3_sched_entry_catalog_native_collect_rom(&installer_replacement, &installer_stock);
    const bool bundle_ok = catalog_ok && c3_sched_route_bundle_build_rom(
        baseline_routes.image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &installer_stock,
        &installer_replacement, &installer_bundle);
    wire_bootstrap();
    const bool wired = bundle_ok && wire_bindings(&baseline_routes);
    installer_stock_table = baseline_routes.ip_table;
    installer.engine = &installer_engine;
    installer.bootstrap = &installer_bootstrap;
    installer.qualify = check_live_startup;
    installer.qualify_rom_hook = check_live_hook;
    installer.timer_evidence = timer_evidence_cb;
    installer.prepare_bindings = c3_sched_bootstrap_services_prepare;
    installer.bindings_context = &installer_services;
    const bool prepared = wired && c3_sched_route_handoff_native_prepare(
        &installer, &baseline_routes.image, baseline_routes.ip_table,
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

    ESP_LOGI(TAG,
             "activate engine=%d catalog=%d bundle=%d wired=%d prepared=%d installed=%d live_ok=%d "
             "table=%08lx->%08lx step=%u/%u",
             engine_ok, catalog_ok, bundle_ok, wired, prepared, installed, live_table_verified,
             (unsigned long)baseline_routes.ip_table, (unsigned long)r_ip_funcs_p,
             (unsigned)installer_bootstrap.step_started, (unsigned)installer_bootstrap.step_completed);
    return installed && live_table_verified;
}

bool mixed_sched_retire(void)
{
    if (!live_window_active || !installer.activated) {
        return false;
    }
    bool pre_retire_idle = false;
    for (unsigned wait = 0; wait < 100u; ++wait) {
        if (c3_sched_init_entry_empty(&installer_engine) &&
            sample_idle(NULL, &after_receipt, false, false)) {
            pre_retire_idle = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    uint32_t adv = 0, con = 0, bis = 0, removes = 0, pushes = 0;
    uint32_t starts = 0, cancels = 0, alarms = 0;
    uint32_t finish_completed = 0, frame_returns = 0, slice_completed = 0;
    uint32_t plan_completed = 0, runtime_passes = 0, cb_returns = 0;
    bool engine_fault = false, hs_read_ok = false, hus_read_ok = false, queue_ok = false;
    bool retired = false;
    uint8_t queue[3] = {0xff, 0xff, 0xff};
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};
    const uint32_t irq8 = 1u << 8;

    vTaskSuspendAll();
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    esp_cpu_intr_disable(irq8);
    adv = adv_inserts;
    con = con_inserts;
    bis = bis_inserts;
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
    if (pre_retire_idle && hs_read_ok && hus_read_ok && queue_ok && queue[2] == 0u) {
        retired = c3_sched_route_handoff_native_retire(&installer);
    }
    live_window_active = false;
    esp_cpu_intr_enable(irq8);
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    (void)xTaskResumeAll();

    const bool can_disable = retired && c3_sched_route_handoff_native_can_disable(&installer);
    const bool restored_exact = retired &&
        r_ip_funcs_p == (uintptr_t *)baseline_routes.ip_table &&
        memcmp(r_ip_funcs_p, baseline_routes.image.words,
               sizeof baseline_routes.image.words) == 0;
    const bool hs_restored = installer_engine.hs_owner.owner == C3_TIMER_NATIVE &&
        installer_engine.hs_owner.epoch == 3u && !installer_engine.hs_owner.uncertain;
    const bool hus_restored = installer_engine.hus_owner.owner == C3_TIMER_NATIVE &&
        installer_engine.hus_owner.epoch == 3u && !installer_engine.hus_owner.uncertain;
    const bool post_idle = retired && sample_idle(NULL, &after_receipt, false, true);

    const bool pass = pre_retire_idle && adv > 0u && con > 0u && bis > 0u &&
        removes > 0u && pushes > 0u && starts > 0u && finish_completed > 0u &&
        frame_returns > 0u && slice_completed > 0u && plan_completed > 0u &&
        runtime_passes > 0u && cb_returns >= starts && alarms == 0u && !engine_fault &&
        hs_read_ok && hus_read_ok && queue_ok && queue[2] == 0u &&
        retired && can_disable && restored_exact && hs_restored && hus_restored && post_idle;

    ESP_LOGI(TAG,
             "mixed replacement takeover pass=%d adv_inserts=%lu con_inserts=%lu bis_inserts=%lu "
             "removes=%lu pushes=%lu starts=%lu cancels=%lu alarms=%lu "
             "finish_completed=%lu frame_returns=%lu slice_completed=%lu plan_completed=%lu "
             "runtime_passes=%lu cb_returns=%lu fault=%d pre_retire_idle=%d hs_disabled=%d hus_disabled=%d "
             "queue=%u/%u/%u retired=%d can_disable=%d restored_exact=%d owners=%d:%lu/%d:%lu "
             "post_idle=%d step=%u/%u rel=%u/%u stack_hwm=%u",
             pass, (unsigned long)adv, (unsigned long)con, (unsigned long)bis,
             (unsigned long)removes, (unsigned long)pushes, (unsigned long)starts,
             (unsigned long)cancels, (unsigned long)alarms, (unsigned long)finish_completed,
             (unsigned long)frame_returns, (unsigned long)slice_completed, (unsigned long)plan_completed,
             (unsigned long)runtime_passes, (unsigned long)cb_returns, engine_fault, pre_retire_idle,
             hs_read_ok, hus_read_ok, queue[0], queue[1], queue[2], retired, can_disable, restored_exact,
             (int)installer_engine.hs_owner.owner, (unsigned long)installer_engine.hs_owner.epoch,
             (int)installer_engine.hus_owner.owner, (unsigned long)installer_engine.hus_owner.epoch,
             post_idle, (unsigned)installer_bootstrap.step_started, (unsigned)installer_bootstrap.step_completed,
             (unsigned)installer_bootstrap.release_started, (unsigned)installer_bootstrap.release_completed,
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return pass;
}

#endif
