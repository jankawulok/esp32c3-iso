#include "c3_sched_owner.h"

#include <stddef.h>
#include <string.h>

void c3_sched_owner_config_default(c3_sched_owner_config_t *cfg,
                                   c3_sched_owner_profile_t profile)
{
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->profile = profile;
    cfg->generation = 1u;
    cfg->slice_rows = C3_SCHED_SLICE_ROWS;
    cfg->slice_limit_hus = 22500u;
    cfg->plan_step_budget = 64u;
    cfg->allow_task_excluded = true;
}

bool c3_sched_owner_config_valid(const c3_sched_owner_config_t *cfg)
{
    if (!cfg) {
        return false;
    }
    if (cfg->profile != C3_SCHED_OWNER_PROFILE_CUSTOM &&
        cfg->profile != C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL &&
        cfg->profile != C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL &&
        cfg->profile != C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS &&
        cfg->profile != C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE) {
        return false;
    }
    if (cfg->generation == 0u || cfg->slice_rows == 0u ||
        cfg->slice_rows > C3_SCHED_SLICE_ROWS ||
        cfg->slice_limit_hus == 0u || cfg->plan_step_budget == 0u) {
        return false;
    }
    if ((cfg->finish.begin != NULL) != (cfg->finish.end != NULL)) {
        return false;
    }
    if (cfg->profile == C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS &&
        (!cfg->bis.is_node || !cfg->bis.verify_callback || !cfg->bis.verify_frame)) {
        return false;
    }
    return true;
}

static void owner_fill_stats(const c3_sched_owner_t *owner, c3_sched_owner_stats_t *out)
{
    *out = owner->last_stats;
    out->state = owner->state;
    out->adv_inserts = owner->adv_inserts;
    out->aux_adv_inserts = owner->aux_adv_inserts;
    out->scan_inserts = owner->scan_inserts;
    out->sync_inserts = owner->sync_inserts;
    out->con_inserts = owner->con_inserts;
    out->bis_inserts = owner->bis_inserts;
    out->removes = owner->remove_entry.service.completed;
    out->pushes = owner->program_guard.pushes;
    out->starts = owner->engine.starts;
    out->cancels = owner->engine.cancellations;
    out->alarms = owner->engine.alarm_calls;
    out->finish_completed = owner->finish.completed;
    out->frame_returns = owner->frame.returned_calls;
    out->slice_completed = owner->slice_entry.service.completed;
    out->plan_completed = owner->plan_entry.service.completed;
    out->runtime_passes = owner->runtime.runtime.passes;
    out->cb_returns = owner->callbacks.callback.returned_calls;
    out->hs_owner = owner->engine.hs_owner.owner;
    out->hs_epoch = owner->engine.hs_owner.epoch;
    out->hus_owner = owner->engine.hus_owner.owner;
    out->hus_epoch = owner->engine.hus_owner.epoch;
    out->step_started = (unsigned)owner->bootstrap.step_started;
    out->step_completed = (unsigned)owner->bootstrap.step_completed;
    out->release_started = (unsigned)owner->bootstrap.release_started;
    out->release_completed = (unsigned)owner->bootstrap.release_completed;
    out->program_mapping = owner->program_mapping;
    out->refusal_stage = owner->refusal_stage;
    out->fault = owner->engine.fault || owner->state == C3_SCHED_OWNER_FAULT;
    out->hook_preserved = owner->hook_preserved;
    out->bindings_checked = owner->bindings_checked;
    out->timers_checked = owner->timers_checked;
    out->program_controls_checked = owner->program_controls_checked;
    out->lifecycle_checked = owner->lifecycle_checked;
    out->live_table_verified = owner->live_table_verified;
}

bool c3_sched_owner_get_stats(const c3_sched_owner_t *owner, c3_sched_owner_stats_t *out_stats)
{
    if (!owner || !out_stats || owner->state == C3_SCHED_OWNER_UNINIT) {
        return false;
    }
    owner_fill_stats(owner, out_stats);
    return true;
}

#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ROUTE_HANDOFF

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "c3_sched_owner requires controller modem sleep disabled"
#endif

#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"
#include "riscv/csr.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupts.h"
#include "soc/soc.h"
#include "c3_sched_alarm_native.h"
#include "c3_sched_timer_native.h"

extern uintptr_t *r_ip_funcs_p;
extern bool btdm_power_state_active(void);
extern uint8_t rwip_prog_delay, rwip_param[];
extern void r_sch_plan_set_hack(void);
extern uintptr_t lld_adv_env[], lld_con_env[], lld_sync_env[];
extern uint8_t *lld_scan_env;
extern uint8_t *p_llm_env;
extern void r_lld_adv_evt_canceled_cbk_hack(void);
extern void r_lld_scan_evt_start_cbk_eco(void);
extern void r_lld_con_evt_start_cbk_eco(void);
extern void r_lld_con_evt_canceled_cbk_eco(void);
extern void r_lld_con_frm_cbk(void);

static DRAM_ATTR portMUX_TYPE owner_mux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR c3_sched_owner_t *volatile active_owner = NULL;

typedef struct {
    uint32_t enabled;
    uint8_t ble_irq;
    uint8_t ble_nmi;
    uint8_t bb_nmi;
} owner_irq_routes_t;

static uint32_t IRAM_ATTR owner_bluetooth_sources(void)
{
    const uint32_t mask = (1u << ETS_BT_MAC_INTR_SOURCE) |
        (1u << ETS_BT_BB_INTR_SOURCE) | (1u << ETS_BT_BB_NMI_SOURCE) |
        (1u << ETS_RWBT_INTR_SOURCE) | (1u << ETS_RWBT_NMI_SOURCE) |
        (1u << ETS_RWBLE_INTR_SOURCE) | (1u << ETS_RWBLE_NMI_SOURCE);
    return *(volatile const uint32_t *)INTERRUPT_CORE0_INTR_STATUS_0_REG & mask;
}

static owner_irq_routes_t IRAM_ATTR owner_bluetooth_irq_routes(void)
{
    return (owner_irq_routes_t){
        .enabled = REG_READ(INTERRUPT_CORE0_CPU_INT_ENABLE_REG),
        .ble_irq = REG_READ(INTERRUPT_CORE0_RWBLE_IRQ_MAP_REG) & INTERRUPT_CORE0_RWBLE_IRQ_MAP_M,
        .ble_nmi = REG_READ(INTERRUPT_CORE0_RWBLE_NMI_MAP_REG) & INTERRUPT_CORE0_RWBLE_NMI_MAP_M,
        .bb_nmi = REG_READ(INTERRUPT_CORE0_BT_BB_NMI_MAP_REG) & INTERRUPT_CORE0_BT_BB_NMI_MAP_M,
    };
}

static bool IRAM_ATTR owner_dram_range(uintptr_t ptr, size_t len)
{
    return ptr && !(ptr & 3u) && len && ptr <= UINTPTR_MAX - (len - 1u) &&
        esp_ptr_in_dram((const void *)ptr) &&
        esp_ptr_in_dram((const void *)(ptr + len - 1u));
}

static uint32_t IRAM_ATTR owner_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool IRAM_ATTR owner_idle_with_table(uintptr_t expected_table)
{
    const owner_irq_routes_t routes = owner_bluetooth_irq_routes();
    uint8_t queue[3];
    return !(RV_READ_CSR(mstatus) & MSTATUS_MIE) &&
        xTaskGetSchedulerState() == taskSCHEDULER_SUSPENDED &&
        expected_table && (uintptr_t)r_ip_funcs_p == expected_table &&
        btdm_power_state_active() && routes.ble_irq == 8u &&
        !(routes.enabled & (1u << 8)) && !routes.ble_nmi && !routes.bb_nmi &&
        !owner_bluetooth_sources() && !c3_sched_startup_ble_irq_status() &&
        c3_sched_program_indices_capture(queue) && !queue[2] && queue[0] == queue[1];
}

static bool IRAM_ATTR owner_verify_timer_window(void *context, bool replacement_live,
                                                c3_sched_timer_quiescence_t proof[2])
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)context;
    if (!owner) {
        return false;
    }
    const uintptr_t table = replacement_live
        ? (uintptr_t)owner->bundle.image.words
        : owner->stock_table;
    const uint8_t *expected_roots = owner->installer.retiring
        ? owner->services.publication.expected
        : owner->services.arbiter_roots;
    const c3_sched_aux_image_t *expected_aux = owner->installer.retiring
        ? &owner->services.auxiliary.expected
        : &owner->services.auxiliary_image;
    if (owner->installer.retiring) {
        const uint8_t zeros[20] = {0};
        if (memcmp(expected_roots, zeros, sizeof(owner->services.publication.expected)) != 0 ||
            memcmp(expected_aux->alarm, zeros, sizeof(expected_aux->alarm)) != 0 ||
            memcmp(expected_aux->plan, zeros, sizeof(expected_aux->plan)) != 0) {
            return false;
        }
    }
    if ((replacement_live && !owner->installer.store_attempted) ||
        !owner_idle_with_table(table) ||
        !c3_sched_init_entry_idle(&owner->engine) ||
        !c3_sched_startup_image_verify(NULL, expected_roots, expected_aux) ||
        !owner_idle_with_table(table)) {
        return false;
    }
    const c3_sched_timer_quiescence_t common = {
        .complete = true,
        .serialized = true,
        .producer_frozen = true,
        .irq_quiescent = true,
        .callbacks_quiescent = true,
        .programmer_empty = true,
        .calendar_empty = true,
    };
    proof[0] = common;
    proof[0].epoch = owner->engine.hs_owner.epoch;
    proof[1] = common;
    proof[1].epoch = owner->engine.hus_owner.epoch;
    return true;
}

static bool IRAM_ATTR owner_timer_proof(void *context, bool replacement_live,
                                        c3_sched_route_timer_evidence_t *evidence)
{
    c3_sched_owner_t *owner = (c3_sched_owner_t *)context;
    if (!owner) {
        return false;
    }
    return c3_sched_bootstrap_timer_capture(&owner->timer_source, replacement_live, evidence);
}

static bool IRAM_ATTR owner_check_program_controls(const c3_sched_owner_t *owner, uintptr_t mapping)
{
    uint16_t controls[16];
    if (!owner || !mapping || !owner_idle_with_table(owner->stock_table) ||
        !c3_sched_startup_program_controls(controls)) {
        return false;
    }
    for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
        const volatile uint16_t *control = (const volatile uint16_t *)(mapping + 16u * i);
        if (*control != controls[i]) {
            return false;
        }
    }
    return c3_sched_program_capture_native_mapping() == mapping &&
        owner_idle_with_table(owner->stock_table);
}

static bool IRAM_ATTR owner_qualify_startup(void *context, c3_sched_route_stage_t stage,
                                            const c3_sched_engine_t *engine, uint32_t generation)
{
    c3_sched_owner_t *owner = (c3_sched_owner_t *)context;
    if (!owner || engine != &owner->engine || generation != owner->config.generation) {
        return false;
    }
    if (stage == C3_ROUTE_BEFORE_READ || stage == C3_ROUTE_BEFORE_STORE) {
        owner->lifecycle_checked = owner_idle_with_table(owner->stock_table);
        if (!owner->lifecycle_checked || stage != C3_ROUTE_BEFORE_STORE) {
            return owner->lifecycle_checked;
        }
        c3_sched_startup_image_t images;
        const uint8_t zeros[20] = {0};
        owner->bindings_checked =
            c3_sched_entry_bootstrap_preflight(&owner->bootstrap, engine, &owner->replacement_catalog) &&
            c3_sched_bootstrap_services_shape_valid(&owner->services) &&
            c3_sched_startup_image_capture(&images) &&
            !memcmp(images.arbiter, zeros, sizeof(images.arbiter)) &&
            !memcmp(images.auxiliary.alarm, zeros, sizeof(images.auxiliary.alarm)) &&
            !memcmp(images.auxiliary.plan, zeros, sizeof(images.auxiliary.plan)) &&
            c3_sched_startup_clock_routes(&owner->services.clock_routes) &&
            c3_sched_startup_image_verify(NULL, images.arbiter, &images.auxiliary);
        if (owner->bindings_checked) {
            memcpy(owner->services.arbiter_roots, images.arbiter, sizeof(images.arbiter));
            owner->services.auxiliary_image = images.auxiliary;
        }
        c3_sched_route_timer_evidence_t timer_evidence;
        owner->timers_checked = owner->bindings_checked &&
            owner_timer_proof(owner, false, &timer_evidence);
        if (owner->timers_checked && owner_idle_with_table(owner->stock_table)) {
            owner->program_mapping = c3_sched_program_capture_native_mapping();
            owner->program_controls_checked =
                owner_check_program_controls(owner, owner->program_mapping);
        }
        return owner->timers_checked && owner->program_controls_checked;
    }
    if (stage == C3_ROUTE_AFTER_STORE || stage == C3_ROUTE_BEFORE_RETIRE) {
        return owner_idle_with_table((uintptr_t)owner->bundle.image.words) &&
            owner->installer.activated && owner->bootstrap.complete && owner->services.complete;
    }
    if (stage == C3_ROUTE_AFTER_RESTORE) {
        return owner_idle_with_table(owner->stock_table) && !owner->bootstrap.complete;
    }
    return false;
}

static bool IRAM_ATTR owner_qualify_hook(void *context, c3_sched_route_stage_t stage,
                                         uint32_t generation)
{
    c3_sched_owner_t *owner = (c3_sched_owner_t *)context;
    if (!owner || generation != owner->config.generation) {
        return false;
    }
    uintptr_t expected_table = 0;
    if (stage == C3_ROUTE_BEFORE_READ || stage == C3_ROUTE_BEFORE_STORE ||
        stage == C3_ROUTE_AFTER_RESTORE) {
        expected_table = owner->stock_table;
    } else if (stage == C3_ROUTE_AFTER_STORE || stage == C3_ROUTE_BEFORE_RETIRE) {
        expected_table = (uintptr_t)owner->bundle.image.words;
    } else {
        return false;
    }
    if (!owner_idle_with_table(expected_table)) {
        return false;
    }
    const size_t hook_slot = 0x860u / sizeof(uintptr_t);
    const volatile uintptr_t *table = r_ip_funcs_p;
    const volatile uint8_t *rom_hook = (const volatile uint8_t *)0x40001ce0u;
    const bool preserved = table[hook_slot] == 0x40001ce0u &&
        owner->bundle.image.words[hook_slot] == table[hook_slot] &&
        (rom_hook[0] | rom_hook[1] | rom_hook[2] | rom_hook[3]) == 0;
    if (preserved) {
        owner->hook_preserved = true;
    }
    if (owner->config.profile == C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE) {
        if (stage == C3_ROUTE_BEFORE_READ && preserved) {
            return true;
        }
        owner->refusal_stage = (unsigned)stage;
        return false;
    }
    return preserved;
}

static bool IRAM_ATTR owner_unavailable_bindings(void *context, c3_sched_engine_t *engine,
                                                 uint32_t generation)
{
    (void)engine;
    (void)generation;
    c3_sched_owner_t *owner = (c3_sched_owner_t *)context;
    if (owner) {
        owner->refusal_stage = (unsigned)C3_ROUTE_AFTER_STORE;
    }
    return false;
}

bool IRAM_ATTR c3_sched_owner_rt_ready(const c3_sched_owner_t *owner)
{
    return owner != NULL &&
        owner == active_owner &&
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE) &&
        owner->window_active &&
        (uintptr_t)(*(uintptr_t *volatile *)&r_ip_funcs_p) == (uintptr_t)owner->bundle.image.words &&
        !owner->engine.fault &&
        owner->engine.bridge.events.generation == owner->config.generation;
}

bool c3_sched_owner_clock_excluded_now(c3_sched_owner_t *owner,
                                       uint32_t *coarse, uint32_t *fine)
{
    if (!owner || !coarse || !fine || owner->state != C3_SCHED_OWNER_INSTALLED) {
        return false;
    }
    return c3_sched_rt_clock_excluded_now(&owner->services.clock, coarse, fine);
}

bool IRAM_ATTR c3_sched_owner_clock_isr_now(c3_sched_owner_t *owner,
                                            uint32_t *coarse, uint32_t *fine)
{
    if (!owner || !coarse || !fine || !owner->window_active) {
        return false;
    }
    return c3_sched_rt_clock_native_now(&owner->services.clock, coarse, fine);
}

static bool IRAM_ATTR owner_verify_capture(void *ctx, const c3_sched_program_capture_binding_t *b)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    return c3_sched_owner_rt_ready(owner) && b && b->engine == &owner->engine;
}

static bool IRAM_ATTR owner_verify_engine(void *ctx, const c3_sched_engine_t *e)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    return c3_sched_owner_rt_ready(owner) && e == &owner->engine;
}

static bool IRAM_ATTR owner_verify_runtime(void *ctx)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    return c3_sched_owner_rt_ready(owner);
}

static bool IRAM_ATTR owner_deny_insert(void *ctx, const c3_sched_engine_t *e, uintptr_t node,
                                        const uint8_t raw[36], c3_sched_family_t *fam,
                                        c3_sched_arb_hook_t *hook)
{
    (void)ctx;
    (void)e;
    (void)node;
    (void)raw;
    (void)fam;
    (void)hook;
    return false;
}

static bool IRAM_ATTR owner_deny_slice(void *ctx, const c3_sched_engine_t *e)
{
    (void)ctx;
    (void)e;
    return false;
}

static bool IRAM_ATTR owner_deny_plan_source(void *ctx, const c3_sched_engine_t *e,
                                             c3_sched_plan_entry_operation_t op, uintptr_t p,
                                             size_t n, bool writable)
{
    (void)ctx;
    (void)e;
    (void)op;
    (void)p;
    (void)n;
    (void)writable;
    return false;
}

static bool IRAM_ATTR owner_deny_plan_notify(void *ctx, const c3_sched_engine_t *e,
                                             uintptr_t cookie, uint32_t target, uint32_t tag)
{
    (void)ctx;
    (void)e;
    (void)cookie;
    (void)target;
    (void)tag;
    return false;
}

static bool IRAM_ATTR owner_deny_alarm_source(void *ctx, const c3_sched_engine_t *e,
                                              uintptr_t node, const uint8_t raw[12])
{
    (void)ctx;
    (void)e;
    (void)node;
    (void)raw;
    return false;
}

static bool IRAM_ATTR owner_deny_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    (void)ctx;
    (void)r;
    return false;
}

static bool IRAM_ATTR owner_deny_callback(void *ctx, const c3_sched_callback_request_t *r)
{
    (void)ctx;
    (void)r;
    return false;
}

static bool IRAM_ATTR owner_deny_init_lifecycle(void *ctx, const c3_sched_engine_t *e,
                                                c3_sched_init_operation_t op, uint8_t reason,
                                                c3_sched_timer_quiescence_t *hs,
                                                c3_sched_timer_quiescence_t *hus)
{
    (void)ctx;
    (void)e;
    (void)op;
    (void)reason;
    (void)hs;
    (void)hus;
    return false;
}

/* Custom profile wrappers recover owner from active_owner or callbacks.program_guard
 * while forwarding caller-configured policy context to caller hooks. */
static bool IRAM_ATTR owner_custom_insert_source(void *ctx, const c3_sched_engine_t *e,
                                                 uintptr_t node, const uint8_t raw[36],
                                                 c3_sched_family_t *fam, c3_sched_arb_hook_t *hook)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !owner->config.policy.insert_source) {
        return false;
    }
    return owner->config.policy.insert_source(owner->config.policy.context, e, node, raw, fam, hook);
}

static bool IRAM_ATTR owner_custom_verify_callback(void *ctx, const c3_sched_callback_request_t *r)
{
    const c3_sched_owner_t *owner = active_owner;
    if (!c3_sched_owner_rt_ready(owner) || ctx != &owner->program_guard ||
        !owner->config.policy.verify_callback) {
        return false;
    }
    return owner->config.policy.verify_callback(owner->config.policy.context, r);
}

static bool IRAM_ATTR owner_custom_verify_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || !owner->config.policy.verify_frame) {
        return false;
    }
    return owner->config.policy.verify_frame(owner->config.policy.context, r);
}

static bool IRAM_ATTR owner_custom_verify_slice(void *ctx, const c3_sched_engine_t *e)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !owner->config.policy.verify_slice) {
        return false;
    }
    return owner->config.policy.verify_slice(owner->config.policy.context, e);
}

static bool IRAM_ATTR owner_custom_plan_source(void *ctx, const c3_sched_engine_t *e,
                                               c3_sched_plan_entry_operation_t op, uintptr_t p,
                                               size_t n, bool writable)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !owner->config.policy.plan_source) {
        return false;
    }
    return owner->config.policy.plan_source(owner->config.policy.context, e, op, p, n, writable);
}

static bool IRAM_ATTR owner_custom_plan_notify(void *ctx, const c3_sched_engine_t *e,
                                               uintptr_t cookie, uint32_t target, uint32_t tag)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !owner->config.policy.plan_notify) {
        return false;
    }
    return owner->config.policy.plan_notify(owner->config.policy.context, e, cookie, target, tag);
}

static bool IRAM_ATTR owner_custom_alarm_source(void *ctx, const c3_sched_engine_t *e,
                                                uintptr_t node, const uint8_t raw[12])
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !owner->config.policy.alarm_source) {
        return false;
    }
    return owner->config.policy.alarm_source(owner->config.policy.context, e, node, raw);
}

static bool IRAM_ATTR owner_custom_init_lifecycle(void *ctx, const c3_sched_engine_t *e,
                                                  c3_sched_init_operation_t op, uint8_t reason,
                                                  c3_sched_timer_quiescence_t *hs,
                                                  c3_sched_timer_quiescence_t *hus)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine ||
        !owner->config.policy.init_lifecycle) {
        return false;
    }
    return owner->config.policy.init_lifecycle(owner->config.policy.context, e, op, reason, hs, hus);
}

/* Built-in silicon-qualified Adv + Peripheral ACL + GATT policy verifiers. */
static bool IRAM_ATTR owner_acl_is_adv_env(uintptr_t node)
{
    if (!owner_dram_range(node, 36u)) {
        return false;
    }
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (((const volatile uintptr_t *)lld_adv_env)[i] == node) {
            return true;
        }
    }
    return false;
}

static bool IRAM_ATTR owner_acl_is_con_env(uintptr_t node)
{
    if (!owner_dram_range(node, 36u)) {
        return false;
    }
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (((const volatile uintptr_t *)lld_con_env)[i] == node) {
            return true;
        }
    }
    return false;
}

static bool IRAM_ATTR owner_is_adv_aux_env(uintptr_t node)
{
    if (!owner_dram_range(node, 36u)) {
        return false;
    }
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        const uintptr_t env = ((const volatile uintptr_t *)lld_adv_env)[i];
        /* Aux event node is embedded at +52 (+0x34) inside lld_adv_env[i]. */
        if (env && node == env + 52u) {
            return true;
        }
    }
    return false;
}

static bool IRAM_ATTR owner_is_scan_env(uintptr_t node)
{
    if (!owner_dram_range(node, 36u)) {
        return false;
    }
    const uintptr_t scan_env = (uintptr_t)(*(uint8_t *const volatile *)&lld_scan_env);
    if (!owner_dram_range(scan_env, 8u)) {
        return false;
    }
    const volatile uintptr_t *params = (const volatile uintptr_t *)scan_env;
    return params[0] == node || params[1] == node;
}

static bool IRAM_ATTR owner_is_sync_env(uintptr_t node)
{
    if (!owner_dram_range(node, 36u)) {
        return false;
    }
    for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (((const volatile uintptr_t *)lld_sync_env)[i] == node) {
            return true;
        }
    }
    return false;
}

static int IRAM_ATTR owner_acl_plan_elt_index(uintptr_t ptr)
{
    if (!owner_dram_range(ptr, 14u)) {
        return -1;
    }
    const uintptr_t llm = (uintptr_t)(*(uint8_t *const volatile *)&p_llm_env);
    if (!owner_dram_range(llm, 12u)) {
        return -1;
    }
    const uintptr_t table = *(const volatile uintptr_t *)(llm + 8u);
    if (!owner_dram_range(table, (size_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF * 68u)) {
        return -1;
    }
    for (int i = 0; i < (int)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (ptr == table + (uintptr_t)i * 68u + 12u) {
            return i;
        }
    }
    return -1;
}

static c3_sched_arb_hook_t IRAM_ATTR owner_rom_rev3_hook(void)
{
    return (c3_sched_arb_hook_t){
        .profile = C3_ARB_PROFILE_ROM_REV3,
        .verified = true,
        .observed_hook = 0x40001ce0u,
        .verified_default_hook = 0x40001ce0u,
    };
}

static bool IRAM_ATTR owner_acl_insert_source(void *ctx, const c3_sched_engine_t *e, uintptr_t node,
                                              const uint8_t raw[36], c3_sched_family_t *fam,
                                              c3_sched_arb_hook_t *hook)
{
    c3_sched_owner_t *owner = (c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !raw || !fam || !hook) {
        return false;
    }
    const uint32_t start_cbk = owner_u32_le(raw + 24);
    const uint32_t cancel_cbk = owner_u32_le(raw + 32);
    if (owner_acl_is_adv_env(node) &&
        start_cbk == owner->adv_start_cbk &&
        cancel_cbk == owner->adv_cancel_cbk) {
        *fam = C3_SCHED_ADV;
        owner->adv_inserts++;
    } else if (owner_acl_is_con_env(node) &&
               start_cbk == owner->con_start_cbk &&
               cancel_cbk == owner->con_cancel_cbk) {
        *fam = C3_SCHED_ACL;
        owner->con_inserts++;
    } else {
        return false;
    }
    *hook = owner_rom_rev3_hook();
    return true;
}

static bool IRAM_ATTR owner_le_audio_insert_source(void *ctx, const c3_sched_engine_t *e,
                                                   uintptr_t node, const uint8_t raw[36],
                                                   c3_sched_family_t *fam,
                                                   c3_sched_arb_hook_t *hook)
{
    c3_sched_owner_t *owner = (c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !raw || !fam || !hook) {
        return false;
    }
    const uint32_t start_cbk = owner_u32_le(raw + 24);
    const uint32_t cancel_cbk = owner_u32_le(raw + 32);
    if (owner_acl_is_adv_env(node) &&
        start_cbk == owner->adv_start_cbk &&
        cancel_cbk == owner->adv_cancel_cbk) {
        *fam = C3_SCHED_ADV;
        owner->adv_inserts++;
    } else if (owner_is_adv_aux_env(node) &&
               start_cbk == owner->adv_aux_start_cbk &&
               cancel_cbk == owner->adv_aux_cancel_cbk) {
        *fam = C3_SCHED_ADV;
        owner->aux_adv_inserts++;
    } else if (owner_is_scan_env(node) &&
               start_cbk == owner->scan_start_cbk &&
               cancel_cbk == owner->scan_cancel_cbk) {
        *fam = C3_SCHED_SCAN;
        owner->scan_inserts++;
    } else if (owner_is_sync_env(node) &&
               start_cbk == owner->sync_start_cbk &&
               cancel_cbk == owner->sync_cancel_cbk) {
        *fam = C3_SCHED_PERIODIC_SYNC;
        owner->sync_inserts++;
    } else if (owner_acl_is_con_env(node) &&
               start_cbk == owner->con_start_cbk &&
               cancel_cbk == owner->con_cancel_cbk) {
        *fam = C3_SCHED_ACL;
        owner->con_inserts++;
    } else {
        return false;
    }
    *hook = owner_rom_rev3_hook();
    return true;
}

static bool IRAM_ATTR owner_acl_verify_callback(void *ctx, const c3_sched_callback_request_t *r)
{
    const c3_sched_owner_t *owner = active_owner;
    if (!c3_sched_owner_rt_ready(owner) || ctx != &owner->program_guard ||
        !xPortInIsrContext() || !r) {
        return false;
    }
    if (r->domain == C3_NATIVE_CALLBACK_START) {
        return (owner_acl_is_adv_env(r->argument_raw) && r->target_raw == owner->adv_start_cbk) ||
               (owner_acl_is_con_env(r->argument_raw) && r->target_raw == owner->con_start_cbk);
    }
    if (r->domain == C3_NATIVE_CALLBACK_CANCEL) {
        return (owner_acl_is_adv_env(r->argument_raw) && r->target_raw == owner->adv_cancel_cbk) ||
               (owner_acl_is_con_env(r->argument_raw) && r->target_raw == owner->con_cancel_cbk);
    }
    return false;
}

static bool IRAM_ATTR owner_le_audio_verify_callback(void *ctx,
                                                     const c3_sched_callback_request_t *r)
{
    const c3_sched_owner_t *owner = active_owner;
    if (!c3_sched_owner_rt_ready(owner) || ctx != &owner->program_guard ||
        !xPortInIsrContext() || !r) {
        return false;
    }
    if (r->domain == C3_NATIVE_CALLBACK_START) {
        return (owner_acl_is_adv_env(r->argument_raw) && r->target_raw == owner->adv_start_cbk) ||
               (owner_is_adv_aux_env(r->argument_raw) && r->target_raw == owner->adv_aux_start_cbk) ||
               (owner_is_scan_env(r->argument_raw) && r->target_raw == owner->scan_start_cbk) ||
               (owner_is_sync_env(r->argument_raw) && r->target_raw == owner->sync_start_cbk) ||
               (owner_acl_is_con_env(r->argument_raw) && r->target_raw == owner->con_start_cbk);
    }
    if (r->domain == C3_NATIVE_CALLBACK_CANCEL) {
        return (owner_acl_is_adv_env(r->argument_raw) && r->target_raw == owner->adv_cancel_cbk) ||
               (owner_is_adv_aux_env(r->argument_raw) && r->target_raw == owner->adv_aux_cancel_cbk) ||
               (owner_is_scan_env(r->argument_raw) && r->target_raw == owner->scan_cancel_cbk) ||
               (owner_is_sync_env(r->argument_raw) && r->target_raw == owner->sync_cancel_cbk) ||
               (owner_acl_is_con_env(r->argument_raw) && r->target_raw == owner->con_cancel_cbk);
    }
    return false;
}

static bool IRAM_ATTR owner_acl_verify_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || !xPortInIsrContext() || !r ||
        r->token_raw >= (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF) {
        return false;
    }
    const uintptr_t idx = r->token_raw;
    if (r->target_raw == owner->adv_frm_cbk) {
        return owner_dram_range(((const volatile uintptr_t *)lld_adv_env)[idx], 36u);
    }
    if (r->target_raw == owner->con_frm_cbk) {
        return owner_dram_range(((const volatile uintptr_t *)lld_con_env)[idx], 36u);
    }
    return false;
}

static bool IRAM_ATTR owner_le_audio_verify_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || !xPortInIsrContext() || !r) {
        return false;
    }
    if (r->target_raw == owner->scan_frm_cbk) {
        if (r->token_raw > 1u) {
            return false;
        }
        const uintptr_t scan_env = (uintptr_t)(*(uint8_t *const volatile *)&lld_scan_env);
        return owner_dram_range(scan_env, 8u) &&
            owner_dram_range(((const volatile uintptr_t *)scan_env)[r->token_raw], 36u);
    }
    if (r->token_raw >= (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF) {
        return false;
    }
    const uintptr_t idx = r->token_raw;
    if (r->target_raw == owner->adv_frm_cbk) {
        return owner_dram_range(((const volatile uintptr_t *)lld_adv_env)[idx], 36u);
    }
    if (r->target_raw == owner->con_frm_cbk) {
        return owner_dram_range(((const volatile uintptr_t *)lld_con_env)[idx], 36u);
    }
    if (r->target_raw == owner->sync_frm_cbk) {
        return owner_dram_range(((const volatile uintptr_t *)lld_sync_env)[idx], 36u);
    }
    return false;
}

static bool IRAM_ATTR owner_le_audio_bis_insert_source(void *ctx, const c3_sched_engine_t *e,
                                                       uintptr_t node, const uint8_t raw[36],
                                                       c3_sched_family_t *fam,
                                                       c3_sched_arb_hook_t *hook)
{
    if (owner_le_audio_insert_source(ctx, e, node, raw, fam, hook)) {
        return true;
    }
    c3_sched_owner_t *owner = (c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !raw || !fam || !hook) {
        return false;
    }
    const uint32_t start_cbk = owner_u32_le(raw + 24);
    const uint32_t cancel_cbk = owner_u32_le(raw + 32);
    if (owner->config.bis.is_control_node &&
        owner->config.bis.is_control_node(node, start_cbk, cancel_cbk)) {
        *fam = C3_SCHED_BIG_CONTROL;
    } else if (owner->config.bis.is_node &&
               owner->config.bis.is_node(node, start_cbk, cancel_cbk)) {
        *fam = C3_SCHED_BIS;
    } else {
        return false;
    }
    owner->bis_inserts++;
    *hook = owner_rom_rev3_hook();
    return true;
}

static bool IRAM_ATTR owner_le_audio_bis_verify_callback(void *ctx,
                                                         const c3_sched_callback_request_t *r)
{
    if (owner_le_audio_verify_callback(ctx, r)) {
        return true;
    }
    const c3_sched_owner_t *owner = active_owner;
    if (!c3_sched_owner_rt_ready(owner) || ctx != &owner->program_guard ||
        !xPortInIsrContext() || !r || !owner->config.bis.verify_callback) {
        return false;
    }
    if (r->domain == C3_NATIVE_CALLBACK_START || r->domain == C3_NATIVE_CALLBACK_CANCEL) {
        return owner->config.bis.verify_callback(r->argument_raw, r->target_raw,
                                                 r->domain == C3_NATIVE_CALLBACK_CANCEL);
    }
    return false;
}

static bool IRAM_ATTR owner_le_audio_bis_verify_frame(void *ctx, const c3_sched_frame_request_t *r)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || !xPortInIsrContext() || !r) {
        return false;
    }
    /* BIS RX uses explicit software tokens (>= MAX_ACT_EFF); check them first. */
    if (owner->config.bis.verify_frame &&
        owner->config.bis.verify_frame(r->target_raw, r->token_raw)) {
        return true;
    }
    return owner_le_audio_verify_frame(ctx, r);
}

static bool IRAM_ATTR owner_acl_verify_slice(void *ctx, const c3_sched_engine_t *e)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    return c3_sched_owner_rt_ready(owner) && e == &owner->engine;
}

static bool IRAM_ATTR owner_acl_plan_source(void *ctx, const c3_sched_engine_t *e,
                                            c3_sched_plan_entry_operation_t op, uintptr_t p,
                                            size_t n, bool writable)
{
    (void)writable;
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine || !owner_dram_range(p, n)) {
        return false;
    }
    if (op == C3_PLAN_ENTRY_SET || op == C3_PLAN_ENTRY_CONFLICT || n == 28u) {
        return owner_acl_plan_elt_index(p) >= 0;
    }
    if (op == C3_PLAN_ENTRY_CHK || op == C3_PLAN_ENTRY_INTERVAL ||
        op == C3_PLAN_ENTRY_REQUEST || op == C3_PLAN_ENTRY_OFFSET ||
        op == C3_PLAN_ENTRY_POSITION) {
        return owner_acl_plan_elt_index(p) >= 0 || !xPortInIsrContext();
    }
    return false;
}

static bool IRAM_ATTR owner_acl_plan_notify(void *ctx, const c3_sched_engine_t *e,
                                            uintptr_t cookie, uint32_t target, uint32_t tag)
{
    const c3_sched_owner_t *owner = (const c3_sched_owner_t *)ctx;
    if (!c3_sched_owner_rt_ready(owner) || e != &owner->engine) {
        return false;
    }
    const int idx = owner_acl_plan_elt_index(cookie);
    return idx >= 0 && (uint32_t)idx == tag &&
        tag < (uint32_t)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF &&
        target == owner->con_move_cbk;
}

static bool prepare_init_parameter(c3_sched_owner_t *owner)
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
    uint8_t length = 2u;
    uint16_t value = 0u;
    register uintptr_t a0 __asm__("a0") = 23u;
    register uintptr_t a1 __asm__("a1") = (uintptr_t)&length;
    register uintptr_t a2 __asm__("a2") = (uintptr_t)&value;
    register uintptr_t entry __asm__("s1") = getter;
    __asm__ volatile("jalr ra,0(%3)"
                     : "+r"(a0), "+r"(a1), "+r"(a2)
                     : "r"(entry)
                     : "ra", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    owner->init_entry.parameter_getter = (uint32_t)getter;
    owner->init_entry.parameter_prepared = true;
    owner->init_entry.parameter = (c3_sched_init_parameter_t){
        .status = (uint32_t)a0,
        .value = value,
        .length = length,
        .verified = true,
    };
    owner->init_entry.insert_hook_enabled = false;
    return *(const volatile uint32_t *)rwip_param == owner->init_entry.parameter_getter;
}

bool c3_sched_owner_capture_idle(c3_sched_route_capture_t *out_routes,
                                 c3_sched_owner_idle_receipt_t *out_receipt,
                                 bool check_lld_envs)
{
    if (!out_routes || !out_receipt || xPortInIsrContext()) {
        return false;
    }
    memset(out_routes, 0, sizeof(*out_routes));
    memset(out_receipt, 0, sizeof(*out_receipt));

    c3_sched_startup_image_t publication;
    c3_sched_clock_routes_t clock;
    c3_sched_alarm_readback_t hs;
    c3_sched_timer_readback_t hus;
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0u};
    bool envs_empty = true;

    portENTER_CRITICAL(&owner_mux);
    unsigned saved_mie = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    out_receipt->awake = btdm_power_state_active();
    out_receipt->mie_clear = !(RV_READ_CSR(mstatus) & MSTATUS_MIE);
    if (!out_receipt->awake) {
        RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
        portEXIT_CRITICAL(&owner_mux);
        return false;
    }
    out_receipt->irq_before = c3_sched_startup_ble_irq_status() | owner_bluetooth_sources();
    out_receipt->captured = c3_sched_route_table_capture(out_routes) &&
        c3_sched_startup_image_capture(&publication) &&
        c3_sched_startup_clock_routes(&clock) &&
        c3_sched_program_indices_capture(out_receipt->queue) &&
        c3_sched_startup_program_controls(out_receipt->controls) &&
        c3_sched_alarm_native_readback(NULL, &hs) &&
        c3_sched_timer_native_readback(NULL, &hus);
    if (check_lld_envs) {
        if (*(uint8_t *const volatile *)&lld_scan_env != NULL) {
            envs_empty = false;
        }
        for (unsigned i = 0; i < (unsigned)CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
            if (((const volatile uintptr_t *)lld_adv_env)[i] != 0u ||
                ((const volatile uintptr_t *)lld_con_env)[i] != 0u ||
                ((const volatile uintptr_t *)lld_sync_env)[i] != 0u) {
                envs_empty = false;
            }
        }
    }
    out_receipt->envs_empty = envs_empty;
    if (out_receipt->captured) {
        out_receipt->hs_disabled = c3_sched_alarm_readback_matches(&hs, UINT32_MAX);
        out_receipt->hus_disabled = c3_sched_timer_readback_matches(&hus, disabled);
        if (out_routes->image.words[0x860u / 4u] == 0x40001ce0u) {
            const volatile uint8_t *hook = (const volatile uint8_t *)0x40001ce0u;
            for (size_t i = 0; i < sizeof(out_receipt->hook); ++i) {
                out_receipt->hook[i] = hook[i];
            }
            out_receipt->hook_read = true;
        }
    }
    out_receipt->irq_after = c3_sched_startup_ble_irq_status() | owner_bluetooth_sources();
    out_receipt->awake = btdm_power_state_active();
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved_mie & MSTATUS_MIE);
    portEXIT_CRITICAL(&owner_mux);

    if (!out_receipt->captured || !out_receipt->awake || !out_receipt->mie_clear ||
        out_receipt->irq_before || out_receipt->irq_after || out_receipt->queue[2] ||
        out_receipt->queue[0] != out_receipt->queue[1] || !out_receipt->envs_empty ||
        !out_receipt->hs_disabled || !out_receipt->hus_disabled) {
        return false;
    }

    const uint8_t zeros[20] = {0};
    out_receipt->roots_empty = !memcmp(publication.arbiter, zeros, sizeof(publication.arbiter)) &&
        !memcmp(publication.auxiliary.alarm, zeros, sizeof(publication.auxiliary.alarm)) &&
        !memcmp(publication.auxiliary.plan, zeros, sizeof(publication.auxiliary.plan));

    bool ctrl_idle = true;
    for (size_t i = 0; i < sizeof(out_receipt->controls) / sizeof(out_receipt->controls[0]); ++i) {
        if (out_receipt->controls[i] != 0x0018u) {
            ctrl_idle = false;
        }
    }
    out_receipt->controls_idle = ctrl_idle;
    return out_receipt->roots_empty && (!check_lld_envs ? ctrl_idle : true);
}

static bool wire_owner_components(c3_sched_owner_t *owner, const c3_sched_owner_config_t *cfg)
{
    c3_sched_bootstrap_services_t *services = &owner->services;
    const bool allow_ex = cfg->allow_task_excluded;

    owner->bootstrap = (c3_sched_entry_bootstrap_t){
        .expected = &owner->replacement_catalog,
        .runtime = &owner->runtime,
        .remove = &owner->remove_entry,
        .insert = &owner->insert_entry,
        .slice = &owner->slice_entry,
        .plan = &owner->plan_entry,
        .alarm = &owner->alarm_entry,
        .init = &owner->init_entry,
        .program = &owner->program_guard,
        .preserve_rom_hook = true,
    };

    services->entries = &owner->bootstrap;
    services->capture_context = owner;
    services->verify_images = c3_sched_startup_image_verify;
    services->verify_capture = owner_verify_capture;
    services->timers.allow_task_excluded = allow_ex;
    services->publication_native.allow_task_excluded = allow_ex;
    services->publication_native.context = owner;
    services->publication_native.verify_context = owner_verify_engine;
    services->auxiliary_native.allow_task_excluded = allow_ex;
    services->auxiliary_native.context = owner;
    services->auxiliary_native.verify_context = owner_verify_engine;

    owner->remove_entry = (c3_sched_remove_native_t){
        .engine = &owner->engine,
        .clock = &services->clock,
        .arbiter = &services->publication,
        .arbiter_driver = &services->publication_driver,
        .aux = &services->auxiliary,
        .aux_driver = &services->auxiliary_driver,
        .timer = &services->hus,
        .context = owner,
        .verify_context = owner_verify_engine,
        .allow_task_excluded = allow_ex,
    };

    owner->insert_entry.owner = &owner->remove_entry;
    owner->insert_entry.original_insert = owner->stock_catalog.core[4].target;

    owner->slice_entry = (c3_sched_slice_entry_native_t){
        .engine = &owner->engine,
        .clock = &services->clock,
        .aux = &services->auxiliary,
        .aux_driver = &services->auxiliary_driver,
        .arbiter = &services->publication,
        .arbiter_driver = &services->publication_driver,
        .allow_task_excluded = allow_ex,
    };

    owner->plan_entry.owner = &owner->remove_entry;
    owner->plan_entry.step_budget = cfg->plan_step_budget;
    owner->plan_entry.expected_hook = owner->replacement_catalog.core[32].target;
    owner->plan_entry.original_set = owner->stock_catalog.core[17].target;
    owner->plan_entry.set_profile =
        (owner->stock_catalog.core[17].target == (uintptr_t)r_sch_plan_set_hack)
            ? C3_PLAN_SET_ARCHIVE_APPEND
            : C3_PLAN_SET_ROM_COMBINED;

    owner->alarm_entry.owner = &owner->remove_entry;
    owner->alarm_entry.hs = &services->hs;

    owner->init_entry.owner = &owner->remove_entry;
    owner->init_entry.original_insert_hook = owner->stock_catalog.core[31].target;

    owner->program_guard.engine = &owner->engine;
    owner->program_guard.capture = &services->capture;

    owner->callbacks = (c3_sched_engine_native_t){
        .engine = &owner->engine,
        .clock = &services->clock,
        .capture = &services->capture,
        .publication = &services->publication,
        .publisher = &services->publication_driver,
        .aux = &services->auxiliary,
        .aux_publisher = &services->auxiliary_driver,
        /* CRITICAL: callbacks.context must point to program_guard for program_guard_native_source */
        .context = &owner->program_guard,
        .source = c3_sched_program_guard_native_source,
    };

    owner->frame.engine = &owner->engine;
    owner->frame.clock = &services->clock;

    owner->finish_io.capture = &services->capture;
    owner->finish_io.callback = &owner->frame;

    owner->runtime.finish = &owner->finish;
    owner->runtime.finish_io = &owner->finish_io;
    owner->runtime.callbacks = &owner->callbacks;
    owner->runtime.hs = &services->hs;
    owner->runtime.hus = &services->hus;
    owner->runtime.context = owner;
    owner->runtime.verify_context = owner_verify_runtime;
    owner->runtime.finish_observer_context = cfg->finish.context;
    owner->runtime.finish_observer_begin = cfg->finish.begin;
    owner->runtime.finish_observer_end = cfg->finish.end;

    owner->timer_source = (c3_sched_bootstrap_timer_source_t){
        .engine = &owner->engine,
        .context = owner,
        .verify = owner_verify_timer_window,
    };

    if (cfg->profile == C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE) {
        return true;
    }

    const uint8_t prog_delay = *(const volatile uint8_t *)&rwip_prog_delay;
    if (!prog_delay || prog_delay > 10u ||
        owner->stock_catalog.core[17].offset != 0x6fcu ||
        owner->replacement_catalog.core[32].offset != 0x864u ||
        !prepare_init_parameter(owner)) {
        return false;
    }
    owner->remove_entry.prog_delay = prog_delay;
    owner->runtime.prog_delay = prog_delay;

    if (cfg->profile == C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL ||
        cfg->profile == C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL ||
        cfg->profile == C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS) {
        const uint32_t adv_cancel_expected = (uint32_t)(uintptr_t)r_lld_adv_evt_canceled_cbk_hack;
        const uint32_t con_start_expected = (uint32_t)(uintptr_t)r_lld_con_evt_start_cbk_eco;
        const uint32_t con_cancel_expected = (uint32_t)(uintptr_t)r_lld_con_evt_canceled_cbk_eco;
        const uint32_t con_frm_expected = (uint32_t)(uintptr_t)r_lld_con_frm_cbk;
        owner->adv_start_cbk = owner->baseline_copy.image.words[0x1a8u / sizeof(uint32_t)];
        owner->adv_cancel_cbk = owner->baseline_copy.image.words[0x1a4u / sizeof(uint32_t)];
        owner->adv_frm_cbk = owner->baseline_copy.image.words[0x1b4u / sizeof(uint32_t)];
        owner->con_start_cbk = owner->baseline_copy.image.words[0x348u / sizeof(uint32_t)];
        owner->con_cancel_cbk = owner->baseline_copy.image.words[0x33cu / sizeof(uint32_t)];
        owner->con_frm_cbk = owner->baseline_copy.image.words[0x358u / sizeof(uint32_t)];
        owner->con_move_cbk = owner->baseline_copy.image.words[0x5e0u / sizeof(uint32_t)];
        if (owner->adv_start_cbk != 0x4000101cu ||
            owner->adv_cancel_cbk != adv_cancel_expected ||
            owner->adv_frm_cbk != 0x40001028u ||
            owner->con_start_cbk != con_start_expected ||
            owner->con_cancel_cbk != con_cancel_expected ||
            owner->con_frm_cbk != con_frm_expected ||
            owner->con_move_cbk != 0x40000ec4u) {
            return false;
        }
        owner->insert_entry.context = owner;
        owner->slice_entry.context = owner;
        owner->slice_entry.verify_context = owner_acl_verify_slice;
        owner->plan_entry.context = owner;
        owner->plan_entry.source = owner_acl_plan_source;
        owner->plan_entry.notification = owner_acl_plan_notify;
        owner->alarm_entry.source = owner_deny_alarm_source;
        owner->init_entry.lifecycle = owner_deny_init_lifecycle;
        owner->frame.context = owner;

        if (cfg->profile == C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL) {
            owner->insert_entry.source = owner_acl_insert_source;
            owner->callbacks.verify_context = owner_acl_verify_callback;
            owner->frame.verify_context = owner_acl_verify_frame;
            return true;
        }

        const uint32_t scan_start_expected = (uint32_t)(uintptr_t)r_lld_scan_evt_start_cbk_eco;
        owner->adv_aux_start_cbk = owner->baseline_copy.image.words[0x18cu / sizeof(uint32_t)];
        owner->adv_aux_cancel_cbk = owner->baseline_copy.image.words[0x188u / sizeof(uint32_t)];
        owner->scan_start_cbk = owner->baseline_copy.image.words[0x3ecu / sizeof(uint32_t)];
        owner->scan_cancel_cbk = owner->baseline_copy.image.words[0x3e8u / sizeof(uint32_t)];
        owner->scan_frm_cbk = owner->baseline_copy.image.words[0x3f0u / sizeof(uint32_t)];
        owner->sync_start_cbk = owner->baseline_copy.image.words[0x144u / sizeof(uint32_t)];
        owner->sync_cancel_cbk = owner->baseline_copy.image.words[0x140u / sizeof(uint32_t)];
        owner->sync_frm_cbk = owner->baseline_copy.image.words[0x148u / sizeof(uint32_t)];
        if (owner->adv_aux_start_cbk != 0x40001000u ||
            owner->adv_aux_cancel_cbk != 0x40000ffcu ||
            owner->scan_start_cbk != scan_start_expected ||
            owner->scan_cancel_cbk != 0x40001260u ||
            owner->scan_frm_cbk != 0x40001268u ||
            owner->sync_start_cbk != 0x400012d4u ||
            owner->sync_cancel_cbk != 0x400012d0u ||
            owner->sync_frm_cbk != 0x400012d8u) {
            return false;
        }
        if (cfg->profile == C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS) {
            owner->insert_entry.source = owner_le_audio_bis_insert_source;
            owner->callbacks.verify_context = owner_le_audio_bis_verify_callback;
            owner->frame.verify_context = owner_le_audio_bis_verify_frame;
        } else {
            owner->insert_entry.source = owner_le_audio_insert_source;
            owner->callbacks.verify_context = owner_le_audio_verify_callback;
            owner->frame.verify_context = owner_le_audio_verify_frame;
        }
        return true;
    }

    /* C3_SCHED_OWNER_PROFILE_CUSTOM */
    owner->insert_entry.context = owner;
    owner->insert_entry.source = cfg->policy.insert_source
        ? owner_custom_insert_source : owner_deny_insert;
    owner->slice_entry.context = owner;
    owner->slice_entry.verify_context = cfg->policy.verify_slice
        ? owner_custom_verify_slice : owner_deny_slice;
    owner->plan_entry.context = owner;
    owner->plan_entry.source = cfg->policy.plan_source
        ? owner_custom_plan_source : owner_deny_plan_source;
    owner->plan_entry.notification = cfg->policy.plan_notify
        ? owner_custom_plan_notify : owner_deny_plan_notify;
    owner->alarm_entry.context = owner;
    owner->alarm_entry.source = cfg->policy.alarm_source
        ? owner_custom_alarm_source : owner_deny_alarm_source;
    owner->init_entry.context = owner;
    owner->init_entry.lifecycle = cfg->policy.init_lifecycle
        ? owner_custom_init_lifecycle : owner_deny_init_lifecycle;
    owner->callbacks.verify_context = cfg->policy.verify_callback
        ? owner_custom_verify_callback : owner_deny_callback;
    owner->frame.context = owner;
    owner->frame.verify_context = cfg->policy.verify_frame
        ? owner_custom_verify_frame : owner_deny_frame;
    return true;
}

bool c3_sched_owner_prepare(c3_sched_owner_t *owner,
                            const c3_sched_route_capture_t *baseline,
                            const c3_sched_owner_config_t *cfg)
{
    if (!owner || !baseline || !c3_sched_owner_config_valid(cfg) ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) {
        return false;
    }

    portENTER_CRITICAL(&owner_mux);
    if (active_owner != NULL || owner->state == C3_SCHED_OWNER_FAULT ||
        owner->state == C3_SCHED_OWNER_INSTALLED) {
        portEXIT_CRITICAL(&owner_mux);
        return false;
    }
    active_owner = owner;
    portEXIT_CRITICAL(&owner_mux);

    memset(owner, 0, sizeof(*owner));
    owner->baseline_copy = *baseline;
    owner->config = *cfg;
    owner->stock_table = owner->baseline_copy.ip_table;

    const bool engine_ok = c3_sched_engine_init(
        &owner->engine, cfg->generation, cfg->slice_rows, cfg->slice_limit_hus);
    const bool catalog_ok = engine_ok &&
        c3_sched_entry_catalog_decode(
            owner->baseline_copy.image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &owner->stock_catalog) &&
        c3_sched_entry_catalog_native_collect_rom(
            &owner->replacement_catalog, &owner->stock_catalog);
    const bool bundle_ok = catalog_ok && c3_sched_route_bundle_build_rom(
        owner->baseline_copy.image.words, C3_SCHED_ROUTE_IMAGE_WORDS,
        &owner->stock_catalog, &owner->replacement_catalog, &owner->bundle);
    const bool wired = bundle_ok && wire_owner_components(owner, cfg);
    if (!wired) {
        portENTER_CRITICAL(&owner_mux);
        active_owner = NULL;
        portEXIT_CRITICAL(&owner_mux);
        return false;
    }

    owner->installer.context = owner;
    owner->installer.engine = &owner->engine;
    owner->installer.bootstrap = &owner->bootstrap;
    owner->installer.qualify = owner_qualify_startup;
    owner->installer.qualify_rom_hook = owner_qualify_hook;
    owner->installer.timer_evidence = owner_timer_proof;
    if (cfg->profile == C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE) {
        owner->installer.prepare_bindings = owner_unavailable_bindings;
        owner->installer.bindings_context = owner;
    } else {
        owner->installer.prepare_bindings = c3_sched_bootstrap_services_prepare;
        owner->installer.bindings_context = &owner->services;
    }

    const bool prepared = c3_sched_route_handoff_native_prepare(
        &owner->installer, &owner->baseline_copy.image, owner->baseline_copy.ip_table,
        &owner->stock_catalog, &owner->replacement_catalog, &owner->bundle);
    if (!prepared) {
        portENTER_CRITICAL(&owner_mux);
        active_owner = NULL;
        portEXIT_CRITICAL(&owner_mux);
        return false;
    }

    owner->state = C3_SCHED_OWNER_PREPARED;
    return true;
}

bool c3_sched_owner_install(c3_sched_owner_t *owner)
{
    if (!owner || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        owner != active_owner || owner->state != C3_SCHED_OWNER_PREPARED) {
        return false;
    }

    const uint32_t irq8 = 1u << 8;
    const owner_irq_routes_t routes = owner_bluetooth_irq_routes();
    if (configNUMBER_OF_CORES != 1 || routes.ble_irq != 8u || !(routes.enabled & irq8) ||
        xTaskGetSchedulerState() != taskSCHEDULER_RUNNING ||
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        return false;
    }

    vTaskSuspendAll();
    const unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    esp_cpu_intr_disable(irq8);

    const bool allow_window = (owner->config.profile != C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE);
    if (allow_window) {
        owner->window_active = true;
    }
    const bool installed = c3_sched_route_handoff_native_install(&owner->installer);
    bool verified = false;
    if (installed) {
        verified =
            r_ip_funcs_p == (uintptr_t *)owner->bundle.image.words &&
            owner->bootstrap.complete &&
            owner->engine.hs_owner.owner == C3_TIMER_COMPONENT &&
            owner->engine.hs_owner.epoch == 2u &&
            owner->engine.hus_owner.owner == C3_TIMER_COMPONENT &&
            owner->engine.hus_owner.epoch == 2u;
    } else {
        owner->window_active = false;
    }
    owner->live_table_verified = verified;

    esp_cpu_intr_enable(irq8);
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    (void)xTaskResumeAll();

    if (installed && verified) {
        owner->state = C3_SCHED_OWNER_INSTALLED;
        owner_fill_stats(owner, &owner->last_stats);
        return true;
    }

    if (!owner->installer.store_attempted) {
        owner->state = C3_SCHED_OWNER_UNINIT;
        portENTER_CRITICAL(&owner_mux);
        if (active_owner == owner) {
            active_owner = NULL;
        }
        portEXIT_CRITICAL(&owner_mux);
    } else {
        owner->state = C3_SCHED_OWNER_FAULT;
        owner_fill_stats(owner, &owner->last_stats);
    }
    return false;
}

bool c3_sched_owner_retire(c3_sched_owner_t *owner, c3_sched_owner_stats_t *out_stats)
{
    if (!owner || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        owner != active_owner || owner->state != C3_SCHED_OWNER_INSTALLED) {
        return false;
    }

    const uint32_t irq8 = 1u << 8;
    const owner_irq_routes_t routes = owner_bluetooth_irq_routes();
    if (configNUMBER_OF_CORES != 1 || routes.ble_irq != 8u || !(routes.enabled & irq8) ||
        xTaskGetSchedulerState() != taskSCHEDULER_RUNNING ||
        !(RV_READ_CSR(mstatus) & MSTATUS_MIE)) {
        return false;
    }

    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0u};

    vTaskSuspendAll();
    const unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    esp_cpu_intr_disable(irq8);

    c3_sched_owner_stats_t stats = {0};
    owner_fill_stats(owner, &stats);

    c3_sched_alarm_readback_t hs_rb = {0};
    c3_sched_timer_readback_t hus_rb = {0};
    stats.hs_disabled = c3_sched_alarm_native_readback(NULL, &hs_rb) &&
        c3_sched_alarm_readback_matches(&hs_rb, UINT32_MAX);
    stats.hus_disabled = c3_sched_timer_native_readback(NULL, &hus_rb) &&
        c3_sched_timer_readback_matches(&hus_rb, disabled);
    stats.queue_ok = c3_sched_program_indices_capture(stats.queue);

    const bool retired = c3_sched_route_handoff_native_retire(&owner->installer);
    owner->window_active = false;

    esp_cpu_intr_enable(irq8);
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    (void)xTaskResumeAll();

    const bool can_disable = retired && c3_sched_route_handoff_native_can_disable(&owner->installer);
    const bool restored_exact = retired &&
        r_ip_funcs_p == (uintptr_t *)owner->stock_table &&
        memcmp(r_ip_funcs_p, owner->baseline_copy.image.words,
               sizeof(owner->baseline_copy.image.words)) == 0;
    const bool hs_restored = owner->engine.hs_owner.owner == C3_TIMER_NATIVE &&
        owner->engine.hs_owner.epoch == 3u && !owner->engine.hs_owner.uncertain;
    const bool hus_restored = owner->engine.hus_owner.owner == C3_TIMER_NATIVE &&
        owner->engine.hus_owner.epoch == 3u && !owner->engine.hus_owner.uncertain;

    stats.hs_owner = owner->engine.hs_owner.owner;
    stats.hs_epoch = owner->engine.hs_owner.epoch;
    stats.hus_owner = owner->engine.hus_owner.owner;
    stats.hus_epoch = owner->engine.hus_owner.epoch;
    stats.step_started = (unsigned)owner->bootstrap.step_started;
    stats.step_completed = (unsigned)owner->bootstrap.step_completed;
    stats.release_started = (unsigned)owner->bootstrap.release_started;
    stats.release_completed = (unsigned)owner->bootstrap.release_completed;
    stats.retired = retired;
    stats.can_disable = can_disable;
    stats.restored_exact = restored_exact;
    stats.fault = stats.fault || !retired || !can_disable || !restored_exact ||
        !hs_restored || !hus_restored;

    if (!stats.fault) {
        owner->state = C3_SCHED_OWNER_RETIRED;
        portENTER_CRITICAL(&owner_mux);
        if (active_owner == owner) {
            active_owner = NULL;
        }
        portEXIT_CRITICAL(&owner_mux);
    } else {
        owner->state = C3_SCHED_OWNER_FAULT;
    }

    stats.state = owner->state;
    owner->last_stats = stats;
    if (out_stats) {
        *out_stats = stats;
    }
    return !stats.fault;
}

bool c3_sched_owner_can_disable(c3_sched_owner_t *owner)
{
    if (!owner || owner->state != C3_SCHED_OWNER_RETIRED) {
        return false;
    }
    return c3_sched_route_handoff_native_can_disable(&owner->installer);
}

#elif defined(ESP_PLATFORM)

bool c3_sched_owner_capture_idle(c3_sched_route_capture_t *out_routes,
                                 c3_sched_owner_idle_receipt_t *out_receipt,
                                 bool check_lld_envs)
{
    (void)out_routes;
    (void)out_receipt;
    (void)check_lld_envs;
    return false;
}

bool c3_sched_owner_prepare(c3_sched_owner_t *owner,
                            const c3_sched_route_capture_t *baseline,
                            const c3_sched_owner_config_t *cfg)
{
    (void)owner;
    (void)baseline;
    (void)cfg;
    return false;
}

bool c3_sched_owner_install(c3_sched_owner_t *owner)
{
    (void)owner;
    return false;
}

bool c3_sched_owner_retire(c3_sched_owner_t *owner, c3_sched_owner_stats_t *out_stats)
{
    (void)owner;
    (void)out_stats;
    return false;
}

bool c3_sched_owner_can_disable(c3_sched_owner_t *owner)
{
    (void)owner;
    return false;
}

bool c3_sched_owner_rt_ready(const c3_sched_owner_t *owner)
{
    (void)owner;
    return false;
}

bool c3_sched_owner_clock_excluded_now(c3_sched_owner_t *owner,
                                       uint32_t *coarse, uint32_t *fine)
{
    (void)owner;
    (void)coarse;
    (void)fine;
    return false;
}

bool c3_sched_owner_clock_isr_now(c3_sched_owner_t *owner,
                                  uint32_t *coarse, uint32_t *fine)
{
    (void)owner;
    (void)coarse;
    (void)fine;
    return false;
}

#else

/* Host unit-test backend: exercises owner state transitions, active exclusion, and fault latching. */
static c3_sched_owner_t *host_active_owner = NULL;

void c3_sched_owner_host_reset_active(void)
{
    host_active_owner = NULL;
}

bool c3_sched_owner_prepare_host(c3_sched_owner_t *owner,
                                 const c3_sched_route_capture_t *baseline,
                                 const c3_sched_owner_config_t *cfg,
                                 const c3_sched_owner_host_ops_t *ops)
{
    if (!owner || !baseline || !c3_sched_owner_config_valid(cfg) || !ops || !ops->prepare) {
        return false;
    }
    if (host_active_owner != NULL ||
        owner->state == C3_SCHED_OWNER_FAULT ||
        owner->state == C3_SCHED_OWNER_INSTALLED) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->baseline_copy = *baseline;
    owner->config = *cfg;
    owner->stock_table = baseline->ip_table;
    host_active_owner = owner;
    if (!ops->prepare(owner, baseline, ops->ctx)) {
        host_active_owner = NULL;
        return false;
    }
    owner->state = C3_SCHED_OWNER_PREPARED;
    owner_fill_stats(owner, &owner->last_stats);
    return true;
}

bool c3_sched_owner_install_host(c3_sched_owner_t *owner, const c3_sched_owner_host_ops_t *ops)
{
    if (!owner || !ops || !ops->install ||
        owner != host_active_owner ||
        owner->state != C3_SCHED_OWNER_PREPARED) {
        return false;
    }
    bool store_attempted = false;
    owner->window_active = (owner->config.profile != C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE);
    const bool ok = ops->install(owner, &store_attempted, ops->ctx);
    owner->installer.store_attempted = store_attempted;
    if (ok) {
        owner->live_table_verified = true;
        owner->state = C3_SCHED_OWNER_INSTALLED;
        owner_fill_stats(owner, &owner->last_stats);
        return true;
    }
    owner->window_active = false;
    if (!store_attempted) {
        owner->state = C3_SCHED_OWNER_UNINIT;
        host_active_owner = NULL;
    } else {
        owner->state = C3_SCHED_OWNER_FAULT;
        owner_fill_stats(owner, &owner->last_stats);
    }
    return false;
}

bool c3_sched_owner_retire_host(c3_sched_owner_t *owner,
                                c3_sched_owner_stats_t *out_stats,
                                const c3_sched_owner_host_ops_t *ops)
{
    if (!owner || !ops || !ops->retire ||
        owner != host_active_owner ||
        owner->state != C3_SCHED_OWNER_INSTALLED) {
        return false;
    }
    c3_sched_owner_stats_t stats = {0};
    owner_fill_stats(owner, &stats);
    const bool ok = ops->retire(owner, &stats, ops->ctx);
    owner->window_active = false;
    stats.hs_owner = owner->engine.hs_owner.owner;
    stats.hs_epoch = owner->engine.hs_owner.epoch;
    stats.hus_owner = owner->engine.hus_owner.owner;
    stats.hus_epoch = owner->engine.hus_owner.epoch;
    if (ok && stats.retired && stats.restored_exact && !stats.fault) {
        owner->state = C3_SCHED_OWNER_RETIRED;
        host_active_owner = NULL;
    } else {
        owner->state = C3_SCHED_OWNER_FAULT;
        stats.fault = true;
    }
    stats.state = owner->state;
    owner->last_stats = stats;
    if (out_stats) {
        *out_stats = stats;
    }
    return owner->state == C3_SCHED_OWNER_RETIRED;
}

bool c3_sched_owner_can_disable_host(c3_sched_owner_t *owner, const c3_sched_owner_host_ops_t *ops)
{
    if (!owner || !ops || !ops->can_disable || owner->state != C3_SCHED_OWNER_RETIRED) {
        return false;
    }
    return ops->can_disable(owner, ops->ctx);
}

#endif
