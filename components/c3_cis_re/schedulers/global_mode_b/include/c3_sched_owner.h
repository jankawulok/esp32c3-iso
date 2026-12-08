#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c3_sched_bootstrap_services.h"
#include "c3_sched_routes.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    C3_SCHED_OWNER_UNINIT = 0,
    C3_SCHED_OWNER_PREPARED,
    C3_SCHED_OWNER_INSTALLED,
    C3_SCHED_OWNER_RETIRED,
    C3_SCHED_OWNER_FAULT,
} c3_sched_owner_state_t;

typedef enum {
    C3_SCHED_OWNER_PROFILE_CUSTOM = 0,
    C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL,
    C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL,
    C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS,
    C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE,
} c3_sched_owner_profile_t;

/* Optional IRAM policy verifiers for C3_SCHED_OWNER_PROFILE_CUSTOM.
 * Any NULL callback fails closed cleanly inside ISR/excluded paths. */
typedef struct {
    void *context;
    bool (*insert_source)(void *ctx, const c3_sched_engine_t *e, uintptr_t node,
                          const uint8_t raw[36], c3_sched_family_t *fam,
                          c3_sched_arb_hook_t *hook);
    bool (*verify_callback)(void *ctx, const c3_sched_callback_request_t *r);
    bool (*verify_frame)(void *ctx, const c3_sched_frame_request_t *r);
    bool (*verify_slice)(void *ctx, const c3_sched_engine_t *e);
    bool (*plan_source)(void *ctx, const c3_sched_engine_t *e,
                        c3_sched_plan_entry_operation_t op, uintptr_t p,
                        size_t n, bool writable);
    bool (*plan_notify)(void *ctx, const c3_sched_engine_t *e,
                        uintptr_t cookie, uint32_t target, uint32_t tag);
    bool (*alarm_source)(void *ctx, const c3_sched_engine_t *e,
                         uintptr_t node, const uint8_t raw[12]);
    bool (*init_lifecycle)(void *ctx, const c3_sched_engine_t *e,
                           c3_sched_init_operation_t op, uint8_t reason,
                           c3_sched_timer_quiescence_t *hs,
                           c3_sched_timer_quiescence_t *hus);
} c3_sched_owner_policy_t;

/* Optional IRAM finish-event hooks forwarded to runtime.finish_observer_*. */
typedef struct {
    void *context;
    unsigned (*begin)(void *context, c3_sched_finish_kind_t kind);
    void (*end)(void *context, c3_sched_finish_kind_t kind,
                unsigned token, c3_sched_finish_result_t result);
} c3_sched_owner_finish_hooks_t;

/* Required IRAM BIS/BIG verifiers when using C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS. */
typedef struct {
    bool (*is_node)(uintptr_t node, uint32_t start_cbk, uint32_t cancel_cbk);
    bool (*is_control_node)(uintptr_t node, uint32_t start_cbk, uint32_t cancel_cbk);
    bool (*verify_callback)(uintptr_t node, uint32_t target, bool is_cancel);
    bool (*verify_frame)(uint32_t target, uint32_t token);
} c3_sched_owner_bis_hooks_t;

typedef struct {
    c3_sched_owner_profile_t profile;
    c3_sched_owner_policy_t policy;
    c3_sched_owner_finish_hooks_t finish;
    c3_sched_owner_bis_hooks_t bis;
    uint32_t generation;
    uint8_t slice_rows;
    uint16_t slice_limit_hus;
    uint32_t plan_step_budget;
    bool allow_task_excluded;
} c3_sched_owner_config_t;

typedef struct {
    uint32_t irq_before;
    uint32_t irq_after;
    uint8_t queue[3];
    uint8_t hook[4];
    bool awake;
    bool mie_clear;
    bool captured;
    bool hs_disabled;
    bool hus_disabled;
    bool hook_read;
    bool roots_empty;
    bool controls_idle;
    bool envs_empty;
    _Alignas(4) uint16_t controls[16];
} c3_sched_owner_idle_receipt_t;

typedef struct {
    c3_sched_owner_state_t state;
    uint32_t adv_inserts;
    uint32_t aux_adv_inserts;
    uint32_t scan_inserts;
    uint32_t sync_inserts;
    uint32_t con_inserts;
    uint32_t bis_inserts;
    uint32_t removes;
    uint32_t pushes;
    uint32_t starts;
    uint32_t cancels;
    uint32_t alarms;
    uint32_t finish_completed;
    uint32_t frame_returns;
    uint32_t slice_completed;
    uint32_t plan_completed;
    uint32_t runtime_passes;
    uint32_t cb_returns;
    uint8_t queue[3];
    c3_timer_owner_t hs_owner;
    uint32_t hs_epoch;
    c3_timer_owner_t hus_owner;
    uint32_t hus_epoch;
    unsigned step_started;
    unsigned step_completed;
    unsigned release_started;
    unsigned release_completed;
    uintptr_t program_mapping;
    unsigned refusal_stage;
    bool fault;
    bool hs_disabled;
    bool hus_disabled;
    bool queue_ok;
    bool retired;
    bool can_disable;
    bool restored_exact;
    bool hook_preserved;
    bool bindings_checked;
    bool timers_checked;
    bool program_controls_checked;
    bool lifecycle_checked;
    bool live_table_verified;
} c3_sched_owner_stats_t;

/* Fixed, preallocated DRAM owner block housing all replacement scheduler storage. */
typedef struct {
    c3_sched_route_capture_t baseline_copy;
    c3_sched_engine_t engine;
    c3_sched_entry_catalog_t stock_catalog;
    c3_sched_entry_catalog_t replacement_catalog;
    c3_sched_route_bundle_t bundle;
    c3_sched_route_handoff_native_t installer;
    c3_sched_entry_bootstrap_t bootstrap;
    c3_sched_bootstrap_services_t services;
    c3_sched_remove_native_t remove_entry;
    c3_sched_insert_native_t insert_entry;
    c3_sched_slice_entry_native_t slice_entry;
    c3_sched_plan_entry_native_t plan_entry;
    c3_sched_alarm_entry_native_t alarm_entry;
    c3_sched_init_entry_native_t init_entry;
    c3_sched_program_guard_t program_guard;
    c3_sched_engine_native_t callbacks;
    c3_sched_runtime_native_t runtime;
    c3_sched_finish_t finish;
    c3_sched_frame_native_t frame;
    c3_sched_finish_native_io_t finish_io;
    c3_sched_bootstrap_timer_source_t timer_source;

    c3_sched_owner_config_t config;
    c3_sched_owner_state_t state;
    c3_sched_owner_stats_t last_stats;
    uintptr_t stock_table;
    uintptr_t program_mapping;
    unsigned refusal_stage;
    bool hook_preserved;
    bool window_active;
    bool live_table_verified;
    bool bindings_checked;
    bool timers_checked;
    bool program_controls_checked;
    bool lifecycle_checked;

    uint32_t adv_start_cbk;
    uint32_t adv_cancel_cbk;
    uint32_t adv_frm_cbk;
    uint32_t adv_aux_start_cbk;
    uint32_t adv_aux_cancel_cbk;
    uint32_t scan_start_cbk;
    uint32_t scan_cancel_cbk;
    uint32_t scan_frm_cbk;
    uint32_t sync_start_cbk;
    uint32_t sync_cancel_cbk;
    uint32_t sync_frm_cbk;
    uint32_t con_start_cbk;
    uint32_t con_cancel_cbk;
    uint32_t con_frm_cbk;
    uint32_t con_move_cbk;
    volatile uint32_t adv_inserts;
    volatile uint32_t aux_adv_inserts;
    volatile uint32_t scan_inserts;
    volatile uint32_t sync_inserts;
    volatile uint32_t con_inserts;
    volatile uint32_t bis_inserts;
} c3_sched_owner_t;

void c3_sched_owner_config_default(c3_sched_owner_config_t *cfg,
                                   c3_sched_owner_profile_t profile);
bool c3_sched_owner_config_valid(const c3_sched_owner_config_t *cfg);

/* Capture an MIE-masked idle snapshot of r_ip_funcs_p, queues, IRQs, and HS/HUS timers. */
bool c3_sched_owner_capture_idle(c3_sched_route_capture_t *out_routes,
                                 c3_sched_owner_idle_receipt_t *out_receipt,
                                 bool check_lld_envs);

/* Stage bundle, bootstrap services, and route-handoff preflight into preallocated DRAM. */
bool c3_sched_owner_prepare(c3_sched_owner_t *owner,
                            const c3_sched_route_capture_t *baseline,
                            const c3_sched_owner_config_t *cfg);

/* Atomically publish r_ip_funcs_p and transfer HS/HUS timer ownership under frozen exclusion. */
bool c3_sched_owner_install(c3_sched_owner_t *owner);

/* Retire back to stock r_ip_funcs_p and NATIVE timer ownership; captures final statistics. */
bool c3_sched_owner_retire(c3_sched_owner_t *owner, c3_sched_owner_stats_t *out_stats);

bool c3_sched_owner_can_disable(c3_sched_owner_t *owner);
bool c3_sched_owner_get_stats(const c3_sched_owner_t *owner, c3_sched_owner_stats_t *out_stats);

/* IRAM-safe runtime readiness and native clock queries for custom policy callbacks. */
bool c3_sched_owner_rt_ready(const c3_sched_owner_t *owner);
bool c3_sched_owner_clock_excluded_now(c3_sched_owner_t *owner,
                                       uint32_t *coarse, uint32_t *fine);
bool c3_sched_owner_clock_isr_now(c3_sched_owner_t *owner,
                                  uint32_t *coarse, uint32_t *fine);

#if !defined(ESP_PLATFORM)
typedef struct {
    void *ctx;
    bool (*prepare)(c3_sched_owner_t *owner, const c3_sched_route_capture_t *baseline, void *ctx);
    bool (*install)(c3_sched_owner_t *owner, bool *out_store_attempted, void *ctx);
    bool (*retire)(c3_sched_owner_t *owner, c3_sched_owner_stats_t *stats, void *ctx);
    bool (*can_disable)(c3_sched_owner_t *owner, void *ctx);
} c3_sched_owner_host_ops_t;

void c3_sched_owner_host_reset_active(void);
bool c3_sched_owner_prepare_host(c3_sched_owner_t *owner,
                                 const c3_sched_route_capture_t *baseline,
                                 const c3_sched_owner_config_t *cfg,
                                 const c3_sched_owner_host_ops_t *ops);
bool c3_sched_owner_install_host(c3_sched_owner_t *owner, const c3_sched_owner_host_ops_t *ops);
bool c3_sched_owner_retire_host(c3_sched_owner_t *owner,
                                c3_sched_owner_stats_t *out_stats,
                                const c3_sched_owner_host_ops_t *ops);
bool c3_sched_owner_can_disable_host(c3_sched_owner_t *owner, const c3_sched_owner_host_ops_t *ops);
#endif

#ifdef __cplusplus
}
#endif
