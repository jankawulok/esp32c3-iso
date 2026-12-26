#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef unsigned (*c3_rt_finish_begin_fn_t)(void);
typedef void (*c3_rt_finish_end_fn_t)(unsigned ticket);
typedef void (*c3_rt_radio_idle_fn_t)(void);

typedef enum {
    C3_RT_UNKNOWN, C3_RT_ADV, C3_RT_AUX, C3_RT_PER_ADV, C3_RT_SCAN, C3_RT_SYNC, C3_RT_ACL, C3_RT_BIS,
    C3_RT_I154, C3_RT_FAMILY_COUNT
} c3_rt_family_t;

typedef struct {
    bool (*is_node)(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb);
    bool (*verify_frame)(uint32_t cb, uint32_t token);
    bool (*prepared_program)(uintptr_t node, const void *descriptor);
} c3_rt_bis_tx_hooks_t;

typedef struct {
    bool (*is_node)(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb);
    bool (*verify_frame)(uint32_t cb, uint32_t token);
    bool (*prepared_program)(uintptr_t node, const void *descriptor);
    void (*on_end_hygiene)(void);
} c3_rt_i154_hooks_t;

typedef struct {
    volatile uint32_t accepted[C3_RT_FAMILY_COUNT];
    uint32_t table[633];
    uintptr_t stock_table;
    uintptr_t stock_prog_push;
    uintptr_t em_base;
    uintptr_t em_cs_base;
    uint16_t acl_max_evt_slots;
    uint8_t prog_delay;
    volatile uint8_t active;
    volatile uint8_t fault;
    uint32_t inserts;
    uint32_t removes;
    uint32_t starts;
    uint32_t cancels;
    uint32_t pushes;
    uint32_t ends;
    uint32_t skips;
    uint32_t insert_cycles_max;
    uint32_t start_cycles_max;
    uint32_t end_cycles_max;
    uint8_t acl_skip_streak;
    uint8_t acl_defer_max;
    c3_rt_finish_begin_fn_t finish_begin;
    c3_rt_finish_end_fn_t finish_end;
    c3_rt_radio_idle_fn_t on_foreign_idle;
} c3_rt_sched_t;

typedef struct {
    uint32_t inserts;
    uint32_t removes;
    uint32_t starts;
    uint32_t cancels;
    uint32_t pushes;
    uint32_t ends;
    uint32_t skips;
    uint32_t insert_us_max;
    uint32_t start_us_max;
    uint32_t end_us_max;
    uint8_t fault;
} c3_rt_sched_stats_t;

typedef struct {
    uint32_t acl_ins_count;
    uint32_t acl_node_dur_min_hus;
    uint32_t acl_node_dur_max_hus;
    uint32_t acl_node_dur_last_hus;
    uint32_t acl_desc_dur_min_hus;
    uint32_t acl_desc_dur_max_hus;
    uint32_t acl_desc_dur_last_hus;
    uint32_t acl_ends;
    uint32_t acl_air_min_hus;
    uint32_t acl_air_max_hus;
    uint32_t acl_air_last_hus;
    uint32_t bis_ends;
    uint32_t bis_air_min_hus;
    uint32_t bis_air_max_hus;
    uint32_t bis_air_last_hus;
} c3_rt_sched_air_diag_t;

typedef struct {
    uint32_t bis_ins_refuse_early;
    uint32_t bis_ins_refuse_retained;
    uint32_t bis_ins_refuse_curr;
    uint32_t bis_ins_refuse_wait;
    uint32_t bis_barrier_holds;
    uint32_t bis_prep_late;
    uint32_t bis_prep_late_after_barrier;
    uint32_t cutoff_ret_busy;
    uint32_t cutoff_zero;
    uint32_t cutoff_acl_prio;
    uint32_t cutoff_acl_close;
    uint32_t cutoff_acl_nondef;
    uint32_t cutoff_adv_overlap;
    uint32_t acl_overrun_count;
    uint32_t acl_overrun_max_hus;
    uint32_t acl_maxevt_caps;
    uint8_t cutoff_acl_prio_max;
    uint8_t prog_delay;
} c3_rt_sched_drop_diag_t;

typedef struct {
    bool valid;
    bool has_cutoff;
    bool adv_overlap;
    bool acl_deferred;
    bool acl_prio_blocked;
    bool acl_close_blocked;
    bool acl_nondef_blocked;
    bool wait_is_acl;
    uint8_t acl_prio_seen;
    uint32_t wait_dur_hus;
    uint64_t wait_start_hus;
    uint64_t guarded_hus;
    uint64_t cutoff_hus;
} c3_rt_sched_cutoff_t;

bool c3_rt_sched_standalone_cutoff(uint64_t now_hus, bool allow_acl_defer,
                                   uint32_t setup_guard_hus,
                                   c3_rt_sched_cutoff_t *out);
bool c3_rt_sched_should_wait_gap_acl(uint64_t now_hus, uint64_t bis_start_hus,
                                     const c3_rt_sched_cutoff_t *cut);
void c3_rt_sched_get_air_diag(c3_rt_sched_air_diag_t *out, bool reset);
void c3_rt_sched_get_drop_diag(c3_rt_sched_drop_diag_t *out, bool reset);

bool c3_rt_sched_activate(c3_rt_finish_begin_fn_t finish_begin,
                          c3_rt_finish_end_fn_t finish_end);
bool c3_rt_sched_retire(c3_rt_sched_stats_t *out);
const c3_rt_sched_t *c3_rt_sched_state(void);

uint32_t c3_rt_sched_insert(uintptr_t elt);
uint32_t c3_rt_sched_remove(uintptr_t elt, uint32_t not_waiting);
bool c3_rt_sched_prog_push(void *descriptor);
bool c3_rt_sched_prog_end(void);
bool c3_rt_sched_prog_skip(void);
bool c3_rt_sched_reconcile(void);
bool c3_rt_sched_acl_defer_allowed(void);
uint8_t c3_rt_sched_acl_skip_streak(void);
void c3_rt_sched_set_acl_defer_max(uint8_t max_skips);
void c3_rt_sched_set_acl_max_evt_slots(uint16_t max_slots);
void c3_rt_sched_set_foreign_idle_cb(c3_rt_radio_idle_fn_t cb);
void c3_rt_sched_set_bis_tx_hooks(const c3_rt_bis_tx_hooks_t *hooks);
void c3_rt_sched_set_i154_hooks(const c3_rt_i154_hooks_t *hooks);
bool c3_rt_sched_node_is_deferrable_acl(uintptr_t elt);

#if !defined(ESP_PLATFORM)
typedef struct {
    c3_rt_family_t (*family)(uintptr_t node);
    uint8_t *sch_arb_env;
    uint8_t *sch_prog_env;
    uint8_t *em_base;
    uint8_t *em_cs_base;
    uint8_t prog_delay;
    uint32_t now_coarse;
    uint32_t now_fine;
    uint32_t timer_coarse;
    uint32_t timer_fine;
    uint32_t timer_calls;
    uint32_t sw_req_calls;
    uint32_t sleep_clear_calls;
    uint32_t rom_push_calls;
    void (*on_cb_start)(uintptr_t cbk, uintptr_t elt);
    void (*on_cb_cancel)(uintptr_t cbk, uintptr_t elt);
    void (*on_prog_cbk)(uintptr_t cbk, uint32_t coarse, uint32_t token, uint32_t status);
    bool (*on_rom_push)(void *descriptor);
} c3_rt_sched_test_io_t;

void c3_rt_sched_test_bind(c3_rt_sched_test_io_t *io,
                            c3_rt_finish_begin_fn_t finish_begin,
                            c3_rt_finish_end_fn_t finish_end);
uint32_t c3_rt_sched_test_track(const void *p);
void c3_rt_sched_test_arb_start_isr(void);
void c3_rt_sched_test_arb_sw_isr(void);
void c3_rt_sched_test_prog_end_isr(void);
void c3_rt_sched_test_prog_skip_isr(void);
void c3_rt_sched_test_arb_init(uint32_t reset);
uint32_t c3_rt_sched_test_arb_conflict(uintptr_t a, uintptr_t b);
void c3_rt_sched_test_arb_retry(uintptr_t elt);
#endif
