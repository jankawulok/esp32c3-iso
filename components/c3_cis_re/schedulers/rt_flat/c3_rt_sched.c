#include "c3_rt_sched.h"
#include <stddef.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/soc.h"
#define RT_IRAM IRAM_ATTR
#define RT_DRAM DRAM_ATTR
extern uintptr_t *r_ip_funcs_p;
extern uint8_t sch_arb_env[], sch_prog_env[];
extern uint8_t rwip_prog_delay;
extern bool btdm_power_state_active(void);
#else
#define RT_IRAM
#define RT_DRAM
#endif

static RT_DRAM c3_rt_sched_t g_rt_sched;

#if !defined(ESP_PLATFORM)
static c3_rt_sched_test_io_t *g_test_io;
#define RT_ARB_BASE (g_test_io->sch_arb_env)
#define RT_PROG_BASE (g_test_io->sch_prog_env)
static uintptr_t s_host_ptrs[64];
static unsigned s_host_ptr_count;
static inline uint32_t rt_u32(uintptr_t p)
{
    if (!p) return 0u;
    uint32_t lo = (uint32_t)p;
    for (unsigned i = 0u; i < s_host_ptr_count; ++i) {
        if ((uint32_t)s_host_ptrs[i] == lo) {
            s_host_ptrs[i] = p;
            return lo;
        }
    }
    if (s_host_ptr_count < 64u) s_host_ptrs[s_host_ptr_count++] = p;
    return lo;
}
static inline uintptr_t rt_ptr(uint32_t u)
{
    if (!u) return 0u;
    for (unsigned i = 0u; i < s_host_ptr_count; ++i) {
        if ((uint32_t)s_host_ptrs[i] == u) return s_host_ptrs[i];
    }
    return (uintptr_t)u;
}
#else
#define RT_ARB_BASE (sch_arb_env)
#define RT_PROG_BASE (sch_prog_env)
#define rt_u32(p) ((uint32_t)(uintptr_t)(p))
#define rt_ptr(u) ((uintptr_t)(uint32_t)(u))
#endif

#define ARB_WAIT_FIRST   (*(volatile uint32_t *)(RT_ARB_BASE + 0u))
#define ARB_WAIT_LAST    (*(volatile uint32_t *)(RT_ARB_BASE + 4u))
#define ARB_CURR         (*(volatile uint32_t *)(RT_ARB_BASE + 8u))
#define ARB_CANCEL_FIRST (*(volatile uint32_t *)(RT_ARB_BASE + 12u))
#define ARB_CANCEL_LAST  (*(volatile uint32_t *)(RT_ARB_BASE + 16u))

#define NODE_NEXT(p)     (*(volatile uint32_t *)((uintptr_t)(p) + 0u))
#define NODE_COARSE(p)   (*(volatile uint32_t *)((uintptr_t)(p) + 4u))
#define NODE_FINE(p)     (*(volatile uint32_t *)((uintptr_t)(p) + 8u))
#define NODE_LATEST(p)   (*(volatile uint32_t *)((uintptr_t)(p) + 12u))
#define NODE_DUR(p)      (*(volatile uint32_t *)((uintptr_t)(p) + 16u))
#define NODE_OPT(p)      (*(volatile uint16_t *)((uintptr_t)(p) + 20u))
#define NODE_PRIO(p)     (*(volatile uint8_t *)((uintptr_t)(p) + 22u))
#define NODE_CB_START(p) (*(volatile uint32_t *)((uintptr_t)(p) + 24u))
#define NODE_CB_CANCEL(p)(*(volatile uint32_t *)((uintptr_t)(p) + 32u))

#define PROG_COARSE(i)   (*(volatile uint32_t *)(RT_PROG_BASE + 16u * (i) + 0u))
#define PROG_CBK(i)      (*(volatile uint32_t *)(RT_PROG_BASE + 16u * (i) + 4u))
#define PROG_TOKEN(i)    (*(volatile uint32_t *)(RT_PROG_BASE + 16u * (i) + 8u))
#define PROG_VALID(i)    (*(volatile uint8_t *)(RT_PROG_BASE + 16u * (i) + 12u))
#define PROG_CONSUMER    (*(volatile uint8_t *)(RT_PROG_BASE + 256u))
#define PROG_PRODUCER    (*(volatile uint8_t *)(RT_PROG_BASE + 257u))
#define PROG_COUNT       (*(volatile uint8_t *)(RT_PROG_BASE + 258u))

#define RT_COARSE_MASK 0x0fffffffu
#define RT_BIS_NATIVE_PRIO 250u
#define RT_BIS_NATIVE_GUARD_HUS 900u
#define RT_BIS_AFTER_ACL_GUARD_HUS 1600u
#define RT_BIS_OPP_GUARD_HUS 2600u
#define RT_ACL_CONNECT_WIN_MIN_DUR_HUS 12000u

static RT_DRAM c3_rt_bis_tx_hooks_t g_bis_tx_hooks;
static RT_DRAM c3_rt_i154_hooks_t g_i154_hooks;
#if defined(ESP_PLATFORM)
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
#include "c3_acl_controller_noop.h"
#endif
#if C3_CIS_RE_ACL_CONTROLLER_RX
#include "c3_acl_controller_rx.h"
#endif
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL >= 3, "RT scheduler requires the pinned ECO3 controller");
extern uintptr_t lld_adv_env[], lld_con_env[], lld_sync_env[], lld_per_adv_env[];
extern uint8_t *lld_scan_env;

extern void r_lld_adv_evt_canceled_cbk_hack(void), r_lld_con_evt_start_cbk_eco(void);
extern void r_lld_con_evt_canceled_cbk_eco(void), r_lld_con_frm_cbk(void);
extern void r_lld_scan_evt_start_cbk_eco(void);
extern void r_sch_prog_push(void);
#if defined(C3_CIS_RE_SCH_PROG_PUSH_WRAPPED) && C3_CIS_RE_SCH_PROG_PUSH_WRAPPED
extern void __real_r_sch_prog_push(void);
#define RT_REAL_PROG_PUSH_ADDR ((uintptr_t)__real_r_sch_prog_push)
#else
#define RT_REAL_PROG_PUSH_ADDR ((uintptr_t)r_sch_prog_push)
#endif

static bool rt_v3_baseline(const uint32_t *table)
{
    if (!esp_ptr_in_dram(table + 632) || lld_scan_env) return false;
    for (unsigned i = 0; i < CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        if (lld_adv_env[i] || lld_con_env[i] || lld_sync_env[i] || lld_per_adv_env[i]) return false;
    }
    return table[0x1a8 / 4] == 0x4000101cu &&
        table[0x1a4 / 4] == (uintptr_t)r_lld_adv_evt_canceled_cbk_hack &&
        table[0x1b4 / 4] == 0x40001028u &&
        table[0x2e0 / 4] == 0x400011d0u &&
        table[0x2e4 / 4] == 0x400011d4u &&
        table[0x2ec / 4] == 0x400011dcu &&
        table[0x348 / 4] == (uintptr_t)r_lld_con_evt_start_cbk_eco &&
        table[0x33c / 4] == (uintptr_t)r_lld_con_evt_canceled_cbk_eco &&
        table[0x358 / 4] == (uintptr_t)r_lld_con_frm_cbk &&
        table[0x18c / 4] == 0x40001000u && table[0x188 / 4] == 0x40000ffcu &&
        table[0x3ec / 4] == (uintptr_t)r_lld_scan_evt_start_cbk_eco &&
        table[0x3e8 / 4] == 0x40001260u && table[0x3f0 / 4] == 0x40001268u &&
        table[0x144 / 4] == 0x400012d4u && table[0x140 / 4] == 0x400012d0u &&
        table[0x148 / 4] == 0x400012d8u &&
        table[0x6c8 / 4] == (uintptr_t)r_sch_prog_push &&
        RT_REAL_PROG_PUSH_ADDR == 0x40001540u;
}

static bool RT_IRAM rt_dram(uintptr_t node, size_t bytes)
{
    return node && !(node & 3u) && node <= UINTPTR_MAX - (bytes - 1) &&
        esp_ptr_in_dram((void *)node) && esp_ptr_in_dram((void *)(node + bytes - 1));
}

static bool RT_IRAM rt_frame_valid(uint32_t cb, uint32_t token)
{
#if C3_CIS_RE_ACL_CONTROLLER_RX
    if (c3_acl_controller_rx_verify_frame(cb, token)) return true;
#endif
    if (g_bis_tx_hooks.verify_frame && g_bis_tx_hooks.verify_frame(cb, token)) return true;
    if (g_i154_hooks.verify_frame && g_i154_hooks.verify_frame(cb, token)) return true;
    if (cb == g_rt_sched.table[0x3f0 / 4]) {
        return token < 2 && rt_dram((uintptr_t)lld_scan_env, 8) &&
            rt_dram(((const uintptr_t *)lld_scan_env)[token], 36);
    }
    if (token >= CONFIG_BT_CTRL_BLE_MAX_ACT_EFF) return false;
    if (cb == g_rt_sched.table[0x358 / 4]) return rt_dram(lld_con_env[token], 36);
    if (cb == g_rt_sched.table[0x1b4 / 4]) return rt_dram(lld_adv_env[token], 36);
    if (cb == g_rt_sched.table[0x2ec / 4]) return rt_dram(lld_per_adv_env[token], 36);
    return cb == g_rt_sched.table[0x148 / 4] && rt_dram(lld_sync_env[token], 36);
}

static bool RT_IRAM rt_callbacks(uintptr_t node, unsigned start, unsigned cancel)
{
    return NODE_CB_START(node) == g_rt_sched.table[start / 4] &&
           NODE_CB_CANCEL(node) == g_rt_sched.table[cancel / 4];
}

/* Same embedded nodes and callback pairs as the pinned Mode B owner. */
static c3_rt_family_t RT_IRAM rt_family(uintptr_t node)
{
    if (!rt_dram(node, 36)) return C3_RT_UNKNOWN;
    for (unsigned i = 0; i < CONFIG_BT_CTRL_BLE_MAX_ACT_EFF; ++i) {
        uintptr_t adv = lld_adv_env[i];
        if (node == adv && rt_callbacks(node, 0x1a8, 0x1a4)) return C3_RT_ADV;
        if (adv && node == adv + 52u && rt_callbacks(node, 0x18c, 0x188)) return C3_RT_AUX;
        if (node == lld_per_adv_env[i] && rt_callbacks(node, 0x2e4, 0x2e0)) return C3_RT_PER_ADV;
        if (node == lld_con_env[i] && rt_callbacks(node, 0x348, 0x33c)) return C3_RT_ACL;
        if (node == lld_sync_env[i] && rt_callbacks(node, 0x144, 0x140)) return C3_RT_SYNC;
    }
    const uintptr_t *params = (const uintptr_t *)lld_scan_env;
    if (rt_dram((uintptr_t)params, 8) &&
        (params[0] == node || params[1] == node) && rt_callbacks(node, 0x3ec, 0x3e8))
        return C3_RT_SCAN;
#if C3_CIS_RE_ACL_CONTROLLER_NOOP
    if (c3_acl_controller_noop_is_node(node, NODE_CB_START(node), NODE_CB_CANCEL(node)))
        return C3_RT_BIS;
#endif
    if (g_bis_tx_hooks.is_node &&
        g_bis_tx_hooks.is_node(node, NODE_CB_START(node), NODE_CB_CANCEL(node)))
        return C3_RT_BIS;
    if (g_i154_hooks.is_node &&
        g_i154_hooks.is_node(node, NODE_CB_START(node), NODE_CB_CANCEL(node)))
        return C3_RT_I154;
    return C3_RT_UNKNOWN;
}
#else
static c3_rt_family_t rt_family(uintptr_t node)
{
    if (g_bis_tx_hooks.is_node &&
        g_bis_tx_hooks.is_node(node, NODE_CB_START(node), NODE_CB_CANCEL(node)))
        return C3_RT_BIS;
    if (g_i154_hooks.is_node &&
        g_i154_hooks.is_node(node, NODE_CB_START(node), NODE_CB_CANCEL(node)))
        return C3_RT_I154;
    return g_test_io->family(node);
}
#endif
/* The controller can remove/reuse the arbiter node while its program is still
 * on air. Keep timing by programmer slot until confirmed END or SKIP. */
static RT_DRAM uint32_t retained[16][6];
static RT_DRAM uint16_t retained_mask;
static RT_DRAM uint16_t finishing_mask;
static RT_DRAM uint16_t bis_programs;
static RT_DRAM uint16_t i154_programs;
static RT_DRAM uint32_t bis_prog_node;
static RT_DRAM uint8_t start_dispatch_depth;
static RT_DRAM uint8_t retained_fam[16];
typedef struct {
    uint8_t active;
    uint8_t act_id;
    uint16_t orig_max;
    uint16_t orig_min;
} rt_cs_cap_t;
static RT_DRAM rt_cs_cap_t retained_cs_cap[16];
static RT_DRAM c3_rt_sched_air_diag_t g_air_diag;
static RT_DRAM c3_rt_sched_drop_diag_t g_drop_diag;
static RT_DRAM uint32_t held_bis_node;

static inline __attribute__((always_inline)) void rt_restore_cs_cap(unsigned slot)
{
    if (retained_cs_cap[slot].active && g_rt_sched.em_cs_base) {
        volatile uint16_t *cs = (volatile uint16_t *)(g_rt_sched.em_cs_base +
            90u * (uintptr_t)retained_cs_cap[slot].act_id);
        cs[16] = retained_cs_cap[slot].orig_max;
        cs[15] = retained_cs_cap[slot].orig_min;
        retained_cs_cap[slot].active = 0u;
    }
}

static void RT_IRAM rt_air_diag_reset(void)
{
    memset(&g_air_diag, 0, sizeof g_air_diag);
    g_air_diag.acl_node_dur_min_hus = UINT32_MAX;
    g_air_diag.acl_desc_dur_min_hus = UINT32_MAX;
    g_air_diag.acl_air_min_hus = UINT32_MAX;
    g_air_diag.bis_air_min_hus = UINT32_MAX;
}

static void RT_IRAM rt_drop_diag_reset(void)
{
    memset(&g_drop_diag, 0, sizeof g_drop_diag);
}

static inline __attribute__((always_inline)) c3_rt_family_t rt_sched_family(uintptr_t elt)
{
    uintptr_t rbase = (uintptr_t)retained;
    if (elt >= rbase && elt < rbase + sizeof(retained)) {
        return (c3_rt_family_t)(*(const uint32_t *)elt);
    }
    return rt_family(elt);
}

static inline __attribute__((always_inline)) uint32_t rt_bis_guard_after_fam(
    c3_rt_family_t fa, c3_rt_family_t fb)
{
    if ((fa == C3_RT_BIS) == (fb == C3_RT_BIS)) return 0u;
    /* BIS finishes within NODE_DUR (<=1750 hus; ~1456 hus typ on 120B at -150 us),
     * so 900 hus (450 us) after BIS provides ~600 us effective post-air clearance
     * and lets ACL/ADV start promptly in Gap #2. ACL -> BIS keeps 1600 hus (800 us)
     * (+175 us above prog_delay=3 PREP_LATE); ADV/SCAN keeps 2600 hus before BIS. */
    if (fa == C3_RT_BIS) return RT_BIS_NATIVE_GUARD_HUS;
    if (fa == C3_RT_ACL) return RT_BIS_AFTER_ACL_GUARD_HUS;
    return RT_BIS_OPP_GUARD_HUS;
}

enum {
    REL_BEFORE = 0,
    REL_OVERLAP_RIGHT = 1,
    REL_CONTAINS = 2,
    REL_CONTAINED = 3,
    REL_OVERLAP_LEFT = 4,
    REL_AFTER = 5,
};

enum {
    ACT_STOP_BEFORE = 0,
    ACT_WALK_AFTER = 1,
    ACT_DISPLACE_STOP = 2,
    ACT_DISPLACE_WALK = 3,
    ACT_SHIFT = 4,
    ACT_ACTIVE_STOP = 5,
    ACT_ACTIVE_WALK = 6,
    ACT_REFUSE = 7,
};

enum {
    PREP_WAIT = 0,
    PREP_DUE = 1,
    PREP_LATE = 2,
};

static inline __attribute__((always_inline)) unsigned rt_lock(void)
{
#if defined(ESP_PLATFORM)
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    return saved;
#else
    return 0u;
#endif
}

static inline __attribute__((always_inline)) void rt_unlock(unsigned saved)
{
#if defined(ESP_PLATFORM)
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
#else
    (void)saved;
#endif
}

static inline __attribute__((always_inline)) void rt_time_get(uint32_t *c, uint32_t *f)
{
#if defined(ESP_PLATFORM)
    register uint32_t a0 __asm__("a0");
    register uint32_t a1 __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0), "=r"(a1)
                     : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    *c = a0;
    *f = a1;
#else
    *c = g_test_io->now_coarse;
    *f = g_test_io->now_fine;
#endif
}

static inline __attribute__((always_inline)) void rt_hus_set(uint32_t c, uint32_t f)
{
#if defined(ESP_PLATFORM)
    register uint32_t a0 __asm__("a0") = c;
    register uint32_t a1 __asm__("a1") = f;
    __asm__ volatile("call r_rwip_timer_hus_set" : "+r"(a0), "+r"(a1)
                     : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#else
    g_test_io->timer_coarse = c;
    g_test_io->timer_fine = f;
    ++g_test_io->timer_calls;
#endif
}

static inline __attribute__((always_inline)) void rt_sw_int_req(void)
{
#if defined(ESP_PLATFORM)
    __asm__ volatile("call r_rwip_sw_int_req"
                     : : : "ra", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                           "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#else
    ++g_test_io->sw_req_calls;
#endif
}

static inline __attribute__((always_inline)) void rt_sleep_clear(void)
{
#if defined(ESP_PLATFORM)
    register uint32_t a0 __asm__("a0") = 512u;
    __asm__ volatile("call r_rwip_prevent_sleep_clear_hack" : "+r"(a0)
                     : : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#else
    ++g_test_io->sleep_clear_calls;
#endif
}

static inline __attribute__((always_inline)) void rt_call_arb_cb(uint32_t fn, uintptr_t arg, bool is_cancel)
{
#if defined(ESP_PLATFORM)
    (void)is_cancel;
    register uintptr_t a0 __asm__("a0") = arg;
    register uintptr_t entry __asm__("s1") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(entry)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#else
    if (is_cancel) {
        if (g_test_io->on_cb_cancel) g_test_io->on_cb_cancel(fn, arg);
    } else {
        if (g_test_io->on_cb_start) g_test_io->on_cb_start(fn, arg);
    }
#endif
}

static inline __attribute__((always_inline)) void rt_call_prog_cb(uint32_t fn, uint32_t coarse, uint32_t token, uint32_t status)
{
#if defined(ESP_PLATFORM)
    register uint32_t a0 __asm__("a0") = coarse;
    register uint32_t a1 __asm__("a1") = token;
    register uint32_t a2 __asm__("a2") = status;
    register uintptr_t entry __asm__("s1") = fn;
    __asm__ volatile("jalr ra, 0(%3)" : "+r"(a0), "+r"(a1), "+r"(a2) : "r"(entry)
                     : "ra", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#else
    if (g_test_io->on_prog_cbk) g_test_io->on_prog_cbk(fn, coarse, token, status);
#endif
}

static uint32_t RT_IRAM rt_conflict_dur(uintptr_t a, uint32_t a_dur, uintptr_t b, uint32_t b_dur)
{
    uint32_t ac = NODE_COARSE(a), af = NODE_FINE(a);
    uint32_t bc = NODE_COARSE(b), bf = NODE_FINE(b);
    uint32_t d_coarse = (bc - ac) & RT_COARSE_MASK;
    int32_t ticks = ((int32_t)(d_coarse << 4)) >> 4;
    if (ticks >= -2000000 && ticks <= 2000000 &&
        a_dur <= 500000000u && b_dur <= 500000000u) {
        int32_t start = ticks * 625 + (int32_t)bf - (int32_t)af;
        int32_t end = start + (int32_t)b_dur;
        if (start > 0) {
            if ((int32_t)a_dur <= start) return REL_BEFORE;
            return ((int32_t)a_dur > end) ? REL_CONTAINS : REL_OVERLAP_RIGHT;
        }
        if (end <= 0) return REL_AFTER;
        return ((int32_t)a_dur <= end) ? REL_CONTAINED : REL_OVERLAP_LEFT;
    }
    int64_t start = (int64_t)ticks * 625 + (int32_t)bf - (int32_t)af;
    int64_t end = start + (int64_t)b_dur;
    if (start > 0) {
        if ((int64_t)a_dur <= start) return REL_BEFORE;
        return ((int64_t)a_dur > end) ? REL_CONTAINS : REL_OVERLAP_RIGHT;
    }
    if (end <= 0) return REL_AFTER;
    return ((int64_t)a_dur <= end) ? REL_CONTAINED : REL_OVERLAP_LEFT;
}

static inline __attribute__((always_inline)) uint32_t rt_conflict(uintptr_t a, uintptr_t b)
{
    return rt_conflict_dur(a, NODE_DUR(a), b, NODE_DUR(b));
}

static inline __attribute__((always_inline)) uint32_t rt_conflict_sched_fam(
    uintptr_t a, c3_rt_family_t fa, uintptr_t b, c3_rt_family_t fb)
{
    uint32_t ad = NODE_DUR(a) + rt_bis_guard_after_fam(fa, fb);
    uint32_t bd = NODE_DUR(b) + rt_bis_guard_after_fam(fb, fa);
    return rt_conflict_dur(a, ad, b, bd);
}

static inline __attribute__((always_inline)) uint32_t rt_conflict_sched(uintptr_t a, uintptr_t b)
{
    return rt_conflict_sched_fam(a, rt_sched_family(a), b, rt_sched_family(b));
}

static inline __attribute__((always_inline)) uint32_t rt_pair_action(
    uint32_t relation, uint8_t cand_prio, uint8_t exist_prio, bool active, uint8_t mode)
{
    if (relation == REL_BEFORE) return ACT_STOP_BEFORE;
    if (relation == REL_AFTER) return ACT_WALK_AFTER;
    if (cand_prio > exist_prio && !active) {
        return (relation == REL_OVERLAP_RIGHT || relation == REL_CONTAINED)
            ? ACT_DISPLACE_STOP : ACT_DISPLACE_WALK;
    }
    if (mode) return ACT_SHIFT;
    if (cand_prio > exist_prio && active) {
        if (relation == REL_CONTAINED) return ACT_ACTIVE_STOP;
        if (relation == REL_OVERLAP_LEFT) return ACT_ACTIVE_WALK;
    }
    return ACT_REFUSE;
}

static inline __attribute__((always_inline)) uint8_t rt_acl_defer_limit(void)
{
    return g_rt_sched.acl_defer_max ? g_rt_sched.acl_defer_max : 1u;
}

static bool RT_IRAM rt_opportunistic(c3_rt_family_t f)
{
    return f == C3_RT_ADV || f == C3_RT_AUX || f == C3_RT_PER_ADV || f == C3_RT_SCAN;
}

static uint32_t RT_IRAM rt_tier_action_fam(uint32_t rel, c3_rt_family_t family,
                                           c3_rt_family_t other, uint8_t existing_prio,
                                           bool active, unsigned mode, uint32_t native_action)
{
    if (rel == REL_BEFORE || rel == REL_AFTER) return native_action;
    if (other == C3_RT_UNKNOWN) return ACT_REFUSE;
    /* Mode B scanning may shift around any owner, including advertising. */
    if (family == C3_RT_SCAN) return mode ? ACT_SHIFT : ACT_REFUSE;
    if (family == C3_RT_BIS && other == C3_RT_ACL) {
        if (!active && g_rt_sched.acl_skip_streak < rt_acl_defer_limit() &&
            existing_prio < RT_BIS_NATIVE_PRIO) {
            return rt_pair_action(rel, 1, 0, false, mode);
        }
        return ACT_REFUSE;
    }
    if (other == C3_RT_BIS || other == C3_RT_ACL || other == C3_RT_I154) {
        return rt_opportunistic(family) && mode ? ACT_SHIFT : ACT_REFUSE;
    }
    if ((family == C3_RT_BIS || family == C3_RT_ACL || family == C3_RT_I154) && rt_opportunistic(other))
        return active ? ACT_REFUSE : rt_pair_action(rel, 1, 0, false, mode);
    return native_action;
}

static uintptr_t RT_IRAM rt_retained_blocker_fam(uintptr_t node, c3_rt_family_t family,
                                                 c3_rt_family_t *out_blocker_fam)
{
    unsigned mask = retained_mask & ~finishing_mask;
    for (unsigned slot = 0; mask; ++slot, mask >>= 1) {
        if (!(mask & 1u)) continue;
        c3_rt_family_t rfam = (c3_rt_family_t)retained[slot][0];
        uint32_t rel = rt_conflict_sched_fam(node, family, (uintptr_t)retained[slot], rfam);
        if (rel != REL_BEFORE && rel != REL_AFTER) {
            if (out_blocker_fam) *out_blocker_fam = rfam;
            return (uintptr_t)retained[slot];
        }
    }
    return 0;
}

static void RT_IRAM rt_shift_after_sched_fam(uintptr_t elt, c3_rt_family_t efam,
                                             uintptr_t b, c3_rt_family_t bfam)
{
    uint32_t rf = NODE_FINE(elt);
    uint32_t bc = NODE_COARSE(b), bf = NODE_FINE(b), bd = NODE_DUR(b);
    bd += rt_bis_guard_after_fam(bfam, efam);
    uint32_t end_fine = bf + bd;
    uint32_t q;
    if (end_fine < 2500u) {
        q = 0u;
        while (end_fine >= 625u) {
            end_fine -= 625u;
            ++q;
        }
    } else {
        q = end_fine / 625u;
        end_fine %= 625u;
    }
    uint32_t coarse = bc + q;
    if (rf < end_fine) ++coarse;
    NODE_COARSE(elt) = coarse & RT_COARSE_MASK;
}

static void RT_IRAM rt_shift_after_sched(uintptr_t elt, uintptr_t b)
{
    rt_shift_after_sched_fam(elt, rt_sched_family(elt), b, rt_sched_family(b));
}

static inline __attribute__((always_inline)) bool rt_deadline_ok(uintptr_t elt)
{
    uint16_t opt = NODE_OPT(elt);
    uint8_t mode = (uint8_t)(opt >> 14);
    if (mode < 2u) return true;
    uint32_t latest = NODE_LATEST(elt);
    uint32_t coarse = NODE_COARSE(elt);
    uint32_t raw = (latest - coarse) & RT_COARSE_MASK;
    int32_t distance = (raw > 0x08000000u)
        ? -(int32_t)((coarse - latest) & RT_COARSE_MASK)
        : (int32_t)raw;
    return distance >= (int32_t)(NODE_DUR(elt) / 625u);
}

static inline __attribute__((always_inline)) uint32_t rt_prepare_classify(
    uint32_t anchor, uint32_t fine, uint32_t now_c, uint32_t now_f, uint8_t delay)
{
    uint32_t target_c = (anchor - delay) & RT_COARSE_MASK;
    uint32_t late_c = (target_c + 1u) & RT_COARSE_MASK;
    if (((late_c - now_c) & RT_COARSE_MASK) > 0x07fffffeu ||
        (late_c == now_c && fine < now_f)) {
        return PREP_LATE;
    }
    uint32_t early_c = (target_c - 1u) & RT_COARSE_MASK;
    if (((early_c - now_c) & RT_COARSE_MASK) > 0x07fffffeu ||
        (early_c == now_c && now_f >= fine)) {
        return PREP_DUE;
    }
    return PREP_WAIT;
}

static void RT_IRAM rt_prog_timer_at(uint32_t now_c, uint32_t now_f)
{
    uintptr_t head = rt_ptr(ARB_WAIT_FIRST);
    if (!head) {
        rt_hus_set(UINT32_MAX, 0u);
        return;
    }
    uint32_t min_c = now_c, min_f = now_f + 400u;
    if (min_f > 624u) {
        min_f -= 625u;
        min_c = (min_c + 1u) & RT_COARSE_MASK;
    }
    uint32_t pc = NODE_COARSE(head), pf = NODE_FINE(head);
    uint32_t want_c = (pc - g_rt_sched.prog_delay) & RT_COARSE_MASK;
    uint32_t dist = (want_c - min_c) & RT_COARSE_MASK;
    if (dist >= 0x07ffffffu) {
        rt_hus_set(min_c, min_f);
    } else {
        uint32_t tf = (want_c == min_c && pf < min_f) ? min_f : pf;
        rt_hus_set(want_c, tf);
    }
}

static void RT_IRAM rt_prog_timer(void)
{
    if (!ARB_WAIT_FIRST) {
        rt_hus_set(UINT32_MAX, 0u);
        return;
    }
    uint32_t now_c, now_f;
    rt_time_get(&now_c, &now_f);
    rt_prog_timer_at(now_c, now_f);
}

static inline __attribute__((always_inline)) void rt_cancel_append(uintptr_t first, uintptr_t last)
{
    NODE_NEXT(last) = 0u;
    if (!ARB_CANCEL_FIRST) {
        ARB_CANCEL_FIRST = rt_u32(first);
    } else {
        NODE_NEXT(rt_ptr(ARB_CANCEL_LAST)) = rt_u32(first);
    }
    ARB_CANCEL_LAST = rt_u32(last);
    if (first == last && rt_family(first) == C3_RT_ACL &&
        g_rt_sched.acl_skip_streak < 255u) {
        ++g_rt_sched.acl_skip_streak;
    }
}

static void RT_IRAM rt_retry_chain(uintptr_t inserted_elt, uintptr_t pending)
{

    while (pending) {
        uintptr_t v = pending;
        pending = rt_ptr(NODE_NEXT(v));
        NODE_NEXT(v) = 0u;

        uint16_t opt = NODE_OPT(v);
        uint8_t mode = (uint8_t)(opt >> 14);
        unsigned rem = (opt >> 4) & 63u;
        if (!mode || !rem) {
            rt_cancel_append(v, v);
            continue;
        }
        NODE_OPT(v) = (uint16_t)((opt & (uint16_t)~0x03f0u) | ((rem - 1u) << 4));
        NODE_PRIO(v) = (uint8_t)(NODE_PRIO(v) + (opt & 15u));

        uintptr_t prev = 0u, walk = rt_ptr(ARB_WAIT_FIRST);
        while (walk && walk != inserted_elt) {
            prev = walk;
            walk = rt_ptr(NODE_NEXT(walk));
        }
        if (!walk) {
            rt_cancel_append(v, v);
            continue;
        }
        bool deferred = false;
        while (walk) {
            uint32_t rel = rt_conflict_sched(v, walk);
            if (rel == REL_BEFORE) break;
            if (rel != REL_AFTER) {
                rt_shift_after_sched(v, walk);
                if (!rt_deadline_ok(v)) {
                    deferred = true;
                    break;
                }
            }
            prev = walk;
            walk = rt_ptr(NODE_NEXT(walk));
        }
        if (deferred) {
            rt_cancel_append(v, v);
            continue;
        }
        NODE_NEXT(v) = rt_u32(walk);
        if (prev) NODE_NEXT(prev) = rt_u32(v);
        else ARB_WAIT_FIRST = rt_u32(v);
        if (!walk) ARB_WAIT_LAST = rt_u32(v);
    }

    if (ARB_CANCEL_FIRST) {
        rt_sw_int_req();
    }
}

static void RT_IRAM rt_retry_displaced(uintptr_t inserted_elt)
{
    uintptr_t pending = rt_ptr(ARB_CANCEL_FIRST);
    ARB_CANCEL_FIRST = ARB_CANCEL_LAST = 0u;
    rt_retry_chain(inserted_elt, pending);
}

static uint32_t RT_IRAM rt_arb_conflict(uint32_t a, uint32_t b)
{
    if (!a || !b) return 0u;
    return rt_conflict(rt_ptr(a), rt_ptr(b));
}

static void RT_IRAM rt_arb_init(uint32_t reset)
{
    (void)reset;
    unsigned saved = rt_lock();
    ARB_WAIT_FIRST = 0u;
    ARB_WAIT_LAST = 0u;
    ARB_CURR = 0u;
    ARB_CANCEL_FIRST = 0u;
    ARB_CANCEL_LAST = 0u;
    retained_mask = 0u;
    finishing_mask = 0u;
    bis_programs = 0u;
    bis_prog_node = 0u;
    start_dispatch_depth = 0u;
    g_rt_sched.acl_skip_streak = 0u;
    g_rt_sched.acl_defer_max = 1u;
    memset(retained_fam, 0, sizeof retained_fam);
    memset(retained_cs_cap, 0, sizeof retained_cs_cap);
    held_bis_node = 0u;
    rt_air_diag_reset();
    rt_drop_diag_reset();
    rt_unlock(saved);
}

#if defined(ESP_PLATFORM)
static void RT_IRAM rt_arb_prog_timer(void)
{
    unsigned saved = rt_lock();
    rt_prog_timer();
    rt_unlock(saved);
}
#endif

static uint32_t RT_IRAM rt_arb_insert(uint32_t elt_raw)
{
    uintptr_t elt = rt_ptr(elt_raw);
    if (!elt) return 1u;
    unsigned saved = rt_lock();
#if defined(ESP_PLATFORM)
    uint32_t t0 = esp_cpu_get_cycle_count();
#endif
    c3_rt_family_t family = rt_family(elt);
    if (family == C3_RT_UNKNOWN || g_rt_sched.fault) {
        rt_unlock(saved);
        return 1u;
    }
    if (family == C3_RT_ACL) {
        uint32_t d = NODE_DUR(elt);
        ++g_air_diag.acl_ins_count;
        if (d < g_air_diag.acl_node_dur_min_hus) g_air_diag.acl_node_dur_min_hus = d;
        if (d > g_air_diag.acl_node_dur_max_hus) g_air_diag.acl_node_dur_max_hus = d;
        g_air_diag.acl_node_dur_last_hus = d;
    }
#if C3_SCHED_AUDIT
    uintptr_t last = 0;
    unsigned count = 0;
    for (uintptr_t n = rt_ptr(ARB_WAIT_FIRST); n; n = rt_ptr(NODE_NEXT(n))) {
        if (++count > 64 || n == elt) {
            g_rt_sched.fault = 1;
            rt_unlock(saved);
            return 1u;
        }
        last = n;
    }
    if (last != rt_ptr(ARB_WAIT_LAST)) {
        g_rt_sched.fault = 1;
        rt_unlock(saved);
        return 1u;
    }
#endif
    uint32_t now_c, now_f;
    rt_time_get(&now_c, &now_f);

    uint32_t ec = (now_c + g_rt_sched.prog_delay + 1u) & RT_COARSE_MASK;
    uint32_t ef = now_f + 375u;
    if (ef >= 625u) {
        ef -= 625u;
        ec = (ec + 1u) & RT_COARSE_MASK;
    }

    uint32_t cc = NODE_COARSE(elt), cf = NODE_FINE(elt);
    if (cf >= 625u) {
        rt_unlock(saved);
        return 1u;
    }
    uint16_t opt = NODE_OPT(elt);
    uint8_t mode = (uint8_t)(opt >> 14);
    uint8_t prio = NODE_PRIO(elt);

    if (((cc - ec) & RT_COARSE_MASK) >= 0x07ffffffu || (cc == ec && cf < ef)) {
        if (!mode) {
            if (family == C3_RT_BIS) ++g_drop_diag.bis_ins_refuse_early;
            rt_unlock(saved);
            return 1u;
        }
        cc = (ec + (cf < ef)) & RT_COARSE_MASK;
        NODE_COARSE(elt) = cc;
    }
    if (!rt_deadline_ok(elt)) {
        if (family == C3_RT_BIS) ++g_drop_diag.bis_ins_refuse_early;
        rt_unlock(saved);
        return 1u;
    }

    unsigned shifted_programs = 0;
    bool displaced_acl = false;
restart_gap_search:;
    displaced_acl = false;
    uintptr_t blocker;
    c3_rt_family_t blocker_fam = C3_RT_UNKNOWN;
    while ((blocker = rt_retained_blocker_fam(elt, family, &blocker_fam)) != 0) {
        if (!rt_opportunistic(family) || !mode || shifted_programs++ >= 16) {
            if (family == C3_RT_BIS) ++g_drop_diag.bis_ins_refuse_retained;
            if (family == C3_RT_ACL && blocker_fam == C3_RT_BIS &&
                g_rt_sched.acl_skip_streak < 255u) {
                ++g_rt_sched.acl_skip_streak;
            }
            rt_unlock(saved);
            return 1u;
        }
        rt_shift_after_sched_fam(elt, family, blocker, blocker_fam);
        if (!rt_deadline_ok(elt)) {
            rt_unlock(saved);
            return 1u;
        }
    }
    uintptr_t cand_prev = 0u, victim_start = 0u, victim_end = 0u;
    uintptr_t walk = rt_ptr(ARB_WAIT_FIRST);
    uintptr_t curr = rt_ptr(ARB_CURR);

    if (curr) {
        c3_rt_family_t curr_fam = rt_family(curr);
        uint32_t rel = rt_conflict_sched_fam(elt, family, curr, curr_fam);
        uint32_t act = rt_pair_action(rel, prio, NODE_PRIO(curr), true, mode);
        act = rt_tier_action_fam(rel, family, curr_fam, NODE_PRIO(curr), true, mode, act);
        if (act == ACT_REFUSE) {
            if (family == C3_RT_BIS) ++g_drop_diag.bis_ins_refuse_curr;
            if (family == C3_RT_ACL && curr_fam == C3_RT_BIS &&
                g_rt_sched.acl_skip_streak < 255u) {
                ++g_rt_sched.acl_skip_streak;
            }
            rt_unlock(saved);
            return 1u;
        }
        if (act == ACT_SHIFT) {
            rt_shift_after_sched_fam(elt, family, curr, curr_fam);
            if (!rt_deadline_ok(elt)) {
                rt_unlock(saved);
                return 1u;
            }
        }
    }

    while (walk) {
        c3_rt_family_t walk_fam = rt_family(walk);
        uint8_t walk_prio = NODE_PRIO(walk);
        uint32_t rel = rt_conflict_sched_fam(elt, family, walk, walk_fam);
        uint32_t act = rt_pair_action(rel, prio, walk_prio, false, mode);
        act = rt_tier_action_fam(rel, family, walk_fam, walk_prio, false, mode, act);
        if (act == ACT_STOP_BEFORE) {
            break;
        }
        if (act == ACT_DISPLACE_STOP) {
            if (family == C3_RT_BIS && walk_fam == C3_RT_ACL) {
                if (displaced_acl) {
                    ++g_drop_diag.bis_ins_refuse_wait;
                    rt_unlock(saved);
                    return 1u;
                }
                displaced_acl = true;
            }
            if (!victim_start) victim_start = walk;
            victim_end = walk;
            break;
        }
        if (act == ACT_DISPLACE_WALK) {
            if (family == C3_RT_BIS && walk_fam == C3_RT_ACL) {
                if (displaced_acl) {
                    ++g_drop_diag.bis_ins_refuse_wait;
                    rt_unlock(saved);
                    return 1u;
                }
                displaced_acl = true;
            }
            if (!victim_start) victim_start = walk;
            victim_end = walk;
            walk = rt_ptr(NODE_NEXT(walk));
            continue;
        }
        if (act == ACT_SHIFT) {
            victim_start = 0u;
            victim_end = 0u;
            displaced_acl = false;
            rt_shift_after_sched_fam(elt, family, walk, walk_fam);
            if (!rt_deadline_ok(elt)) {
                rt_unlock(saved);
                return 1u;
            }
            cand_prev = walk;
            walk = rt_ptr(NODE_NEXT(walk));
            continue;
        }
        if (act == ACT_REFUSE) {
            if (family == C3_RT_BIS) ++g_drop_diag.bis_ins_refuse_wait;
            if (family == C3_RT_ACL && walk_fam == C3_RT_BIS &&
                g_rt_sched.acl_skip_streak < 255u) {
                ++g_rt_sched.acl_skip_streak;
            }
            rt_unlock(saved);
            return 1u;
        }
        if (!victim_start) cand_prev = walk;
        walk = rt_ptr(NODE_NEXT(walk));
    }

    if (rt_retained_blocker_fam(elt, family, NULL)) goto restart_gap_search;
    uintptr_t after;
    if (victim_start) {
        after = rt_ptr(NODE_NEXT(victim_end));
        NODE_NEXT(victim_end) = 0u;
    } else {
        after = cand_prev ? rt_ptr(NODE_NEXT(cand_prev)) : rt_ptr(ARB_WAIT_FIRST);
    }
    NODE_NEXT(elt) = rt_u32(after);
    bool new_head = (cand_prev == 0u);
    if (cand_prev) NODE_NEXT(cand_prev) = rt_u32(elt);
    else ARB_WAIT_FIRST = rt_u32(elt);
    if (!after) ARB_WAIT_LAST = rt_u32(elt);

    if (victim_start) {
        rt_retry_chain(elt, victim_start);
    }
    if (new_head || victim_start) {
        rt_prog_timer_at(now_c, now_f);
    }
    ++g_rt_sched.accepted[family];
    ++g_rt_sched.inserts;
#if defined(ESP_PLATFORM)
    uint32_t cyc = esp_cpu_get_cycle_count() - t0;
    if (cyc > g_rt_sched.insert_cycles_max) g_rt_sched.insert_cycles_max = cyc;
#endif
    rt_unlock(saved);
    return 0u;
}

static uint32_t RT_IRAM rt_arb_remove(uint32_t elt_raw, uint32_t not_waiting)
{
    uintptr_t elt = rt_ptr(elt_raw);
    if (!elt) return 0u;
    unsigned saved = rt_lock();
    ++g_rt_sched.removes;
    if (rt_ptr(ARB_CURR) == elt) {
        ARB_CURR = 0u;
        if (ARB_WAIT_FIRST && !bis_programs) rt_prog_timer();
        rt_unlock(saved);
        return 0u;
    }
    if (not_waiting) {
        rt_unlock(saved);
        return 0u;
    }
    uintptr_t prev = 0u, cur = rt_ptr(ARB_WAIT_FIRST);
    while (cur) {
        if (cur == elt) {
            uintptr_t nxt = rt_ptr(NODE_NEXT(cur));
            NODE_NEXT(cur) = 0u;
            if (prev) NODE_NEXT(prev) = rt_u32(nxt);
            else ARB_WAIT_FIRST = rt_u32(nxt);
            if (!nxt) ARB_WAIT_LAST = rt_u32(prev);
            if (!prev) rt_prog_timer();
            rt_unlock(saved);
            return 0u;
        }
        prev = cur;
        cur = rt_ptr(NODE_NEXT(cur));
    }
    prev = 0u;
    cur = rt_ptr(ARB_CANCEL_FIRST);
    while (cur) {
        if (cur == elt) {
            uintptr_t nxt = rt_ptr(NODE_NEXT(cur));
            NODE_NEXT(cur) = 0u;
            if (prev) NODE_NEXT(prev) = rt_u32(nxt);
            else ARB_CANCEL_FIRST = rt_u32(nxt);
            if (!nxt) ARB_CANCEL_LAST = rt_u32(prev);
            rt_unlock(saved);
            return 0u;
        }
        prev = cur;
        cur = rt_ptr(NODE_NEXT(cur));
    }
    rt_unlock(saved);
    return 2u;
}

static void RT_IRAM rt_arb_retry(uint32_t elt_raw)
{
    unsigned saved = rt_lock();
    if (elt_raw && ARB_CANCEL_FIRST) {
        rt_retry_displaced(rt_ptr(elt_raw));
        rt_prog_timer();
    }
    rt_unlock(saved);
}

static void rt_prog_skip_isr(void);

static void RT_IRAM rt_arb_event_start_locked(void)
{
    ++start_dispatch_depth;
    uint32_t now_c = 0u, now_f = 0u;
    bool have_time = false;
    bool held_by_barrier = false;
    while (ARB_WAIT_FIRST) {
        uintptr_t head = rt_ptr(ARB_WAIT_FIRST);
        if (!have_time) {
            rt_time_get(&now_c, &now_f);
            have_time = true;
        }
        uint32_t kind = rt_prepare_classify(NODE_COARSE(head), NODE_FINE(head),
                                            now_c, now_f, g_rt_sched.prog_delay);
        if (kind == PREP_WAIT) break;
        /* Hold non-BIS nodes while a BIS program is on air, and hold BIS nodes
         * while a foreign program is on air. Allow a follow-on BIS recovery or
         * ISR-chain node to enter started() and defer cleanly against our own
         * active BIS program rather than timing out into PREP_LATE cancel. */
        const c3_rt_family_t head_fam_peek = rt_family(head);
        const bool head_is_bis = (head_fam_peek == C3_RT_BIS);
        const bool head_is_i154 = (head_fam_peek == C3_RT_I154);
        const bool bis_slot_held = (bis_programs && ARB_CURR && ARB_CURR != bis_prog_node);
        if (kind != PREP_LATE &&
            ((i154_programs) ||
             (bis_programs && (!head_is_bis || bis_slot_held)) ||
             (!bis_programs && PROG_COUNT && (head_is_bis || head_is_i154)))) {
            if (head_is_bis) {
                ++g_drop_diag.bis_barrier_holds;
                held_bis_node = rt_u32(head);
            }
            held_by_barrier = true;
            break;
        }

        ARB_WAIT_FIRST = NODE_NEXT(head);
        if (!ARB_WAIT_FIRST) ARB_WAIT_LAST = 0u;
        NODE_NEXT(head) = 0u;

        if (kind == PREP_LATE) {
            if (head_is_bis) {
                ++g_drop_diag.bis_prep_late;
                if (held_bis_node == rt_u32(head)) {
                    ++g_drop_diag.bis_prep_late_after_barrier;
                    held_bis_node = 0u;
                }
            }
            rt_cancel_append(head, head);
            continue;
        }
        if (held_bis_node == rt_u32(head)) held_bis_node = 0u;

        ARB_CURR = rt_u32(head);
        c3_rt_family_t head_fam = rt_family(head);
        if (head_fam == C3_RT_UNKNOWN || g_rt_sched.fault) {
            g_rt_sched.fault = 1u;
            --start_dispatch_depth;
            return;
        }
        uint32_t cbk = NODE_CB_START(head);
        ++g_rt_sched.starts;
        if (head_fam == C3_RT_ACL) {
            g_rt_sched.acl_skip_streak = 0u;
        }
        if (cbk) {
            rt_call_arb_cb(cbk, head, false);
            have_time = false;
        }
#if defined(ESP_PLATFORM)
        {
            register uint32_t kd __asm__("a0");
            __asm__ volatile("call ble_evt_kick_delay_get" : "=r"(kd)
                             : : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                                 "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
            if (kd) {
                register uint32_t z __asm__("a0") = 0u;
                __asm__ volatile("call ble_evt_kick_delay_update" : "+r"(z)
                                 : : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                                     "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
                rt_prog_skip_isr();
                have_time = false;
            }
        }
#endif
    }
    if (!ARB_WAIT_FIRST) {
        rt_hus_set(UINT32_MAX, 0u);
    } else if (held_by_barrier) {
        /* Arm at head's PREP_LATE boundary instead of polling every 200 us.
         * rt_prog_end_isr / rt_prog_skip_isr re-evaluates immediately on clear. */
        uintptr_t head = rt_ptr(ARB_WAIT_FIRST);
        uint32_t late_c = (NODE_COARSE(head) - g_rt_sched.prog_delay + 1u) & RT_COARSE_MASK;
        uint32_t late_f = NODE_FINE(head);
        uint32_t min_c = now_c, min_f = now_f + 400u;
        if (min_f > 624u) {
            min_f -= 625u;
            min_c = (min_c + 1u) & RT_COARSE_MASK;
        }
        uint32_t dist = (late_c - min_c) & RT_COARSE_MASK;
        if (dist >= 0x07ffffffu) {
            rt_hus_set(min_c, min_f);
        } else {
            uint32_t tf = (late_c == min_c && late_f < min_f) ? min_f : late_f;
            rt_hus_set(late_c, tf);
        }
    } else if (have_time) {
        rt_prog_timer_at(now_c, now_f);
    } else {
        rt_prog_timer();
    }
    if (ARB_CANCEL_FIRST) {
        rt_sw_int_req();
    }
    --start_dispatch_depth;
}

static void RT_IRAM rt_arb_event_start_isr(void)
{
    unsigned saved = rt_lock();
#if defined(ESP_PLATFORM)
    uint32_t t0 = esp_cpu_get_cycle_count();
#endif
    rt_arb_event_start_locked();
#if defined(ESP_PLATFORM)
    uint32_t cyc = esp_cpu_get_cycle_count() - t0;
    if (cyc > g_rt_sched.start_cycles_max) g_rt_sched.start_cycles_max = cyc;
#endif
    rt_unlock(saved);
}

static void RT_IRAM rt_arb_sw_isr(void)
{
    unsigned saved = rt_lock();
    while (ARB_CANCEL_FIRST) {
        uintptr_t head = rt_ptr(ARB_CANCEL_FIRST);
        ARB_CANCEL_FIRST = NODE_NEXT(head);
        if (!ARB_CANCEL_FIRST) ARB_CANCEL_LAST = 0u;
        NODE_NEXT(head) = 0u;
        if (rt_family(head) == C3_RT_UNKNOWN || g_rt_sched.fault) {
            g_rt_sched.fault = 1u;
            rt_unlock(saved);
            return;
        }
        uint32_t cbk = NODE_CB_CANCEL(head);
        ++g_rt_sched.cancels;
        if (cbk) {
            rt_call_arb_cb(cbk, head, true);
        }
    }
    rt_unlock(saved);
}

static bool RT_IRAM rt_prog_push_body(void *descriptor)
{
    if (!g_rt_sched.active || !descriptor || PROG_COUNT >= 14u) {
        g_rt_sched.fault = 1u;
        return false;
    }
    unsigned prod = PROG_PRODUCER;
    uintptr_t node = rt_ptr(ARB_CURR);
    unsigned count = PROG_COUNT;
#if defined(ESP_PLATFORM)
    const uint32_t *words = descriptor;
    if (!rt_dram((uintptr_t)descriptor, 32) ||
        !(
#if C3_CIS_RE_ACL_CONTROLLER_RX
          c3_acl_controller_rx_prepared_program(node, descriptor) ||
#endif
          (g_bis_tx_hooks.prepared_program && g_bis_tx_hooks.prepared_program(node, descriptor)) ||
          (g_i154_hooks.prepared_program && g_i154_hooks.prepared_program(node, descriptor)) ||
          rt_frame_valid(words[0], words[4])) ||
        words[1] > RT_COARSE_MASK || words[2] >= 625) {
        g_rt_sched.fault = 1u;
        return false;
    }
#endif
    c3_rt_family_t p_fam = node ? rt_family(node) : C3_RT_UNKNOWN;
    if (!node || prod >= 16u || PROG_VALID(prod) || (retained_mask & (1u << prod)) ||
        g_rt_sched.fault || p_fam == C3_RT_UNKNOWN) {
        g_rt_sched.fault = 1u;
        return false;
    }
    const uint32_t *desc = descriptor;
    retained_cs_cap[prod].active = 0u;
    if (p_fam == C3_RT_ACL && g_rt_sched.em_cs_base &&
        NODE_DUR(node) < RT_ACL_CONNECT_WIN_MIN_DUR_HUS) {
        uint8_t act_id = ((const uint8_t *)descriptor)[24];
        if (act_id < 12u) {
            uint16_t cap_slots = g_rt_sched.acl_max_evt_slots;
            uintptr_t w = rt_ptr(ARB_WAIT_FIRST);
            for (unsigned hop = 0u; w && hop < 8u; ++hop, w = rt_ptr(NODE_NEXT(w))) {
                if (rt_family(w) != C3_RT_BIS) continue;
                uint32_t dc_raw = (NODE_COARSE(w) - desc[1]) & RT_COARSE_MASK;
                int32_t dc = ((int32_t)(dc_raw << 4)) >> 4;
                if (dc >= 0 && dc <= 2000) {
                    int32_t lead_hus = dc * 625 + (int32_t)NODE_FINE(w) - (int32_t)desc[2];
                    int32_t budget_hus = lead_hus - (int32_t)RT_BIS_AFTER_ACL_GUARD_HUS;
                    uint16_t dyn_cap = (budget_hus > 1250) ? (uint16_t)(budget_hus / 1250) : 1u;
                    if (!cap_slots || dyn_cap < cap_slots) cap_slots = dyn_cap;
                }
                break;
            }
            if (cap_slots > 0u) {
                volatile uint16_t *cs = (volatile uint16_t *)(g_rt_sched.em_cs_base +
                    90u * (uintptr_t)act_id);
                uint16_t orig_max = cs[16];
                uint16_t orig_min = cs[15];
                if (orig_max > cap_slots) {
                    retained_cs_cap[prod].active = 1u;
                    retained_cs_cap[prod].act_id = act_id;
                    retained_cs_cap[prod].orig_max = orig_max;
                    retained_cs_cap[prod].orig_min = orig_min;
                    cs[16] = cap_slots;
                    if (orig_min > cap_slots) cs[15] = cap_slots;
                    ++g_drop_diag.acl_maxevt_caps;
                }
            }
        }
    }
#if defined(ESP_PLATFORM)
    uint16_t ctrl = *(volatile const uint16_t *)(g_rt_sched.em_base + 16u * prod);
    unsigned state = (ctrl >> 3) & 7u;
    if (state == 1u || state == 2u || state == 7u) {
        rt_restore_cs_cap(prod);
        g_rt_sched.fault = 1u;
        return false;
    }
    if (!g_rt_sched.stock_prog_push) {
        rt_restore_cs_cap(prod);
        g_rt_sched.fault = 1u;
        return false;
    }
    register uintptr_t a0 __asm__("a0") = (uintptr_t)descriptor;
    register uintptr_t entry __asm__("s1") = g_rt_sched.stock_prog_push;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(entry)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    (void)a0;
#else
    if (g_test_io->em_base) {
        uint16_t ctrl = *(volatile const uint16_t *)(g_test_io->em_base + 16u * prod);
        unsigned state = (ctrl >> 3) & 7u;
        if (state == 1u || state == 2u || state == 7u) {
            rt_restore_cs_cap(prod);
            g_rt_sched.fault = 1u;
            return false;
        }
    }
    ++g_test_io->rom_push_calls;
    if (g_test_io->on_rom_push && !g_test_io->on_rom_push(descriptor)) {
        rt_restore_cs_cap(prod);
        g_rt_sched.fault = 1u;
        return false;
    }
#endif
    if (!PROG_VALID(prod) || PROG_COUNT != count + 1u || PROG_PRODUCER != ((prod + 1u) & 15u) ||
        PROG_CBK(prod) != desc[0] || PROG_COARSE(prod) != desc[1] || PROG_TOKEN(prod) != desc[4]) {
        rt_restore_cs_cap(prod);
        g_rt_sched.fault = 1u;
        return false;
    }
    bool is_bis = (p_fam == C3_RT_BIS);
    uintptr_t saved = (uintptr_t)retained[prod];
    retained_fam[prod] = (uint8_t)p_fam;
    if (p_fam == C3_RT_ACL) {
        uint32_t dd = desc[3];
        if (dd < g_air_diag.acl_desc_dur_min_hus) g_air_diag.acl_desc_dur_min_hus = dd;
        if (dd > g_air_diag.acl_desc_dur_max_hus) g_air_diag.acl_desc_dur_max_hus = dd;
        g_air_diag.acl_desc_dur_last_hus = dd;
    }
    retained[prod][0] = (uint32_t)p_fam;
    NODE_COARSE(saved) = desc[1];
    NODE_FINE(saved) = desc[2];
    NODE_DUR(saved) = (is_bis && bis_programs)
        ? (desc[3] < 1500u ? 1500u : desc[3])
        : (desc[3] > NODE_DUR(node) ? desc[3] : NODE_DUR(node));
    NODE_PRIO(saved) = NODE_PRIO(node);
    retained_mask |= 1u << prod;
    if (is_bis) {
        bis_programs |= 1u << prod;
        bis_prog_node = rt_u32(node);
    } else if (p_fam == C3_RT_I154) {
        i154_programs |= 1u << prod;
    }
    ++g_rt_sched.pushes;
    return true;
}

#if defined(ESP_PLATFORM)
static void RT_IRAM rt_prog_push_entry(void *descriptor)
{
    unsigned saved = rt_lock();
    (void)rt_prog_push_body(descriptor);
    rt_unlock(saved);
}
#endif

static void RT_IRAM rt_prog_end_isr(void)
{
    unsigned saved = rt_lock();
#if defined(ESP_PLATFORM)
    uint32_t t0 = esp_cpu_get_cycle_count();
#endif
    if (!PROG_COUNT) {
        rt_sleep_clear();
        rt_unlock(saved);
        return;
    }
    unsigned slot = PROG_CONSUMER;
    if (slot >= 16u || !PROG_VALID(slot)) {
        g_rt_sched.fault = 1u;
        rt_unlock(saved);
        return;
    }
#if defined(ESP_PLATFORM)
    uint16_t ctrl = *(volatile const uint16_t *)(g_rt_sched.em_base + 16u * slot);
#else
    uint16_t ctrl = *(volatile const uint16_t *)(g_test_io->em_base + 16u * slot);
#endif
    unsigned state = (ctrl >> 3) & 7u;
    if (state < 3u || state > 5u) {
        rt_unlock(saved);
        return;
    }

    unsigned bit = 1u << slot;
#if defined(ESP_PLATFORM)
    if (!rt_frame_valid(PROG_CBK(slot), PROG_TOKEN(slot))) g_rt_sched.fault = 1u;
#endif
    if (g_rt_sched.fault || !(retained_mask & bit) || (finishing_mask & bit)) {
        g_rt_sched.fault = 1u;
        rt_unlock(saved);
        return;
    }
    finishing_mask |= bit;
    /* Restore any temporary CS+32/CS+30 MAXEVTIME cap before r_lld_con_frm_cbk
     * runs so controller parameter/DLE updates see stock values and cannot be
     * clobbered by a post-callback restore. */
    rt_restore_cs_cap(slot);
    uint32_t coarse = PROG_COARSE(slot);
    uint32_t cbk = PROG_CBK(slot);
    uint32_t token = PROG_TOKEN(slot);
    uint32_t status = (state == 4u) ? 1u : 0u;
    unsigned ticket = g_rt_sched.finish_begin ? g_rt_sched.finish_begin() : 0u;

    if (cbk) {
        rt_call_prog_cb(cbk, coarse, token, status);
    }

    if (g_rt_sched.fault) {
        rt_unlock(saved);
        return;
    }
    uint8_t efam = retained_fam[slot];
    if (efam == C3_RT_ACL || efam == C3_RT_BIS) {
        uint32_t end_c = 0u, end_f = 0u;
        rt_time_get(&end_c, &end_f);
        uintptr_t rs = (uintptr_t)retained[slot];
        uint32_t sc = NODE_COARSE(rs), sf = NODE_FINE(rs);
        int32_t dc = (int32_t)(((end_c - sc) & RT_COARSE_MASK) << 4) >> 4;
        if (dc >= -4 && dc <= 20000) {
            int32_t el = dc * 625 + (int32_t)end_f - (int32_t)sf;
            if (el > 0) {
                uint32_t elu = (uint32_t)el;
                if (efam == C3_RT_ACL) {
                    ++g_air_diag.acl_ends;
                    if (elu < g_air_diag.acl_air_min_hus) g_air_diag.acl_air_min_hus = elu;
                    if (elu > g_air_diag.acl_air_max_hus) g_air_diag.acl_air_max_hus = elu;
                    g_air_diag.acl_air_last_hus = elu;
                    uint32_t decl = NODE_DUR(rs);
                    if (elu > decl) {
                        uint32_t ov = elu - decl;
                        ++g_drop_diag.acl_overrun_count;
                        if (ov > g_drop_diag.acl_overrun_max_hus) g_drop_diag.acl_overrun_max_hus = ov;
                    }
                } else {
                    ++g_air_diag.bis_ends;
                    if (elu < g_air_diag.bis_air_min_hus) g_air_diag.bis_air_min_hus = elu;
                    if (elu > g_air_diag.bis_air_max_hus) g_air_diag.bis_air_max_hus = elu;
                    g_air_diag.bis_air_last_hus = elu;
                }
            }
        }
    }
    bool had_bis_prog = (bis_programs != 0u);
    bool had_i154_prog = (i154_programs != 0u);
    if (efam == C3_RT_I154) {
#if defined(ESP_PLATFORM)
        *(volatile uint32_t *)0x600310d0u = 0u;
        *(volatile uint32_t *)0x60031000u &= ~(1u << 14);
#endif
        if (g_i154_hooks.on_end_hygiene) g_i154_hooks.on_end_hygiene();
    }
    retained_fam[slot] = 0u;
    bis_programs &= ~bit;
    i154_programs &= ~bit;
    if (!bis_programs) bis_prog_node = 0u;
    retained_mask &= ~bit;
    finishing_mask &= ~bit;
    PROG_VALID(slot) = 0u;
    uint8_t n = (uint8_t)(PROG_COUNT - 1u);
    PROG_COUNT = n;
    unsigned prod = PROG_PRODUCER;
    unsigned next = slot;
    do {
        next = (next + 1u) & 15u;
    } while (next != prod && !PROG_VALID(next));
    PROG_CONSUMER = (uint8_t)next;
    if (!n) {
        rt_sleep_clear();
    }
    ++g_rt_sched.ends;
    if (g_rt_sched.finish_end) {
        g_rt_sched.finish_end(ticket);
    }
    if (!g_rt_sched.fault && ARB_WAIT_FIRST &&
        ((had_bis_prog && !bis_programs) || (had_i154_prog && !i154_programs) || !n)) {
        if (!ARB_CURR && !start_dispatch_depth) {
            rt_arb_event_start_locked();
        } else {
            rt_prog_timer();
        }
    }
#if defined(ESP_PLATFORM)
    uint32_t cyc = esp_cpu_get_cycle_count() - t0;
    if (cyc > g_rt_sched.end_cycles_max) g_rt_sched.end_cycles_max = cyc;
#endif
    c3_rt_radio_idle_fn_t idle_cb = NULL;
    if (!g_rt_sched.fault && !n && !had_bis_prog && !ARB_CURR) {
        idle_cb = g_rt_sched.on_foreign_idle;
    }
    rt_unlock(saved);
    if (idle_cb) idle_cb();
}

static void RT_IRAM rt_prog_skip_isr(void)
{
    unsigned saved = rt_lock();
    if (!PROG_COUNT) {
        rt_sleep_clear();
        rt_unlock(saved);
        return;
    }
    unsigned cursor = PROG_CONSUMER;
    if (cursor >= 16u || PROG_PRODUCER >= 16u) {
        g_rt_sched.fault = 1u;
        rt_unlock(saved);
        return;
    }
    bool had_bis_prog = (bis_programs != 0u);
    bool had_i154_prog = (i154_programs != 0u);
    unsigned skipped_count = 0u;
    for (unsigned scanned = 0u; scanned < 16u; ++scanned) {
        if (!PROG_COUNT) break;
        if (cursor == PROG_PRODUCER) {
            /* Verified ECO3 ROM sch_prog.o:r_sch_prog_skip_isr+58..6a:
             * two-to-one scan-end normalization sets producer=(consumer+1)&15
             * when exactly one entry remains (docs/reverse_engineering/scheduler_kick_service.md). */
            if (PROG_COUNT == 1u && PROG_PRODUCER != ((PROG_CONSUMER + 1u) & 15u)) {
                PROG_PRODUCER = (uint8_t)((PROG_CONSUMER + 1u) & 15u);
            }
            break;
        }
        if (PROG_VALID(cursor)) {
#if defined(ESP_PLATFORM)
            uint16_t ctrl = *(volatile const uint16_t *)(g_rt_sched.em_base + 16u * cursor);
#else
            uint16_t ctrl = *(volatile const uint16_t *)(g_test_io->em_base + 16u * cursor);
#endif
            if (((ctrl >> 3) & 7u) == 6u) {
                unsigned bit = 1u << cursor;
#if defined(ESP_PLATFORM)
                if (!rt_frame_valid(PROG_CBK(cursor), PROG_TOKEN(cursor))) g_rt_sched.fault = 1u;
#endif
                if (g_rt_sched.fault || !(retained_mask & bit) || (finishing_mask & bit)) {
                    g_rt_sched.fault = 1u;
                    rt_unlock(saved);
                    return;
                }
                finishing_mask |= bit;
                rt_restore_cs_cap(cursor);
                uint32_t coarse = PROG_COARSE(cursor);
                uint32_t cbk = PROG_CBK(cursor);
                uint32_t token = PROG_TOKEN(cursor);
                /* finish_begin/finish_end are intentionally omitted on skip (status 4):
                 * mixed_sched_activator and speaker_sched restrict finish hooks to
                 * C3_FINISH_END EOF retirement, and c3_acl_controller_rx fails closed
                 * on status > 2. */
                if (cbk) {
                    rt_call_prog_cb(cbk, coarse, token, 4u);
                }
                if (g_rt_sched.fault) {
                    rt_unlock(saved);
                    return;
                }
                if (retained_fam[cursor] == C3_RT_ACL &&
                    g_rt_sched.acl_skip_streak < 255u) {
                    ++g_rt_sched.acl_skip_streak;
                } else if (retained_fam[cursor] == C3_RT_I154) {
#if defined(ESP_PLATFORM)
                    *(volatile uint32_t *)0x600310d0u = 0u;
                    *(volatile uint32_t *)0x60031000u &= ~(1u << 14);
#endif
                    if (g_i154_hooks.on_end_hygiene) g_i154_hooks.on_end_hygiene();
                }
                retained_fam[cursor] = 0u;
                bis_programs &= ~bit;
                i154_programs &= ~bit;
                if (!bis_programs) bis_prog_node = 0u;
                retained_mask &= ~bit;
                finishing_mask &= ~bit;
                ++skipped_count;
                PROG_VALID(cursor) = 0u;
                --PROG_COUNT;
                ++g_rt_sched.skips;
                if (cursor == PROG_CONSUMER) {
                    unsigned prod = PROG_PRODUCER;
                    unsigned next = cursor;
                    do {
                        next = (next + 1u) & 15u;
                    } while (next != prod && !PROG_VALID(next));
                    PROG_CONSUMER = (uint8_t)next;
                }
            }
        }
        cursor = (cursor + 1u) & 15u;
    }
    if (!PROG_COUNT) {
        rt_sleep_clear();
    }
    if (skipped_count && !g_rt_sched.fault && ARB_WAIT_FIRST &&
        ((had_bis_prog && !bis_programs) || (had_i154_prog && !i154_programs) || !PROG_COUNT)) {
        if (!ARB_CURR && !start_dispatch_depth) {
            rt_arb_event_start_locked();
        } else {
            rt_prog_timer();
        }
    }
    c3_rt_radio_idle_fn_t idle_cb = NULL;
    if (skipped_count && !g_rt_sched.fault && !PROG_COUNT && !had_bis_prog && !ARB_CURR) {
        idle_cb = g_rt_sched.on_foreign_idle;
    }
    rt_unlock(saved);
    if (idle_cb) idle_cb();
}

const c3_rt_sched_t *RT_IRAM c3_rt_sched_state(void)
{
    return &g_rt_sched;
}

bool RT_IRAM c3_rt_sched_acl_defer_allowed(void)
{
    return g_rt_sched.acl_skip_streak < rt_acl_defer_limit();
}

uint8_t RT_IRAM c3_rt_sched_acl_skip_streak(void)
{
    return g_rt_sched.acl_skip_streak;
}

void RT_IRAM c3_rt_sched_set_acl_defer_max(uint8_t max_skips)
{
    if (max_skips < 1u) max_skips = 1u;
    if (max_skips > 8u) max_skips = 8u;
    g_rt_sched.acl_defer_max = max_skips;
}

void RT_IRAM c3_rt_sched_set_acl_max_evt_slots(uint16_t max_slots)
{
    unsigned saved = rt_lock();
    g_rt_sched.acl_max_evt_slots = max_slots;
    rt_unlock(saved);
}

void RT_IRAM c3_rt_sched_set_foreign_idle_cb(c3_rt_radio_idle_fn_t cb)
{
    unsigned saved = rt_lock();
    g_rt_sched.on_foreign_idle = cb;
    rt_unlock(saved);
}

void RT_IRAM c3_rt_sched_set_bis_tx_hooks(const c3_rt_bis_tx_hooks_t *hooks)
{
    unsigned saved = rt_lock();
    if (hooks) {
        g_bis_tx_hooks = *hooks;
    } else {
        memset(&g_bis_tx_hooks, 0, sizeof g_bis_tx_hooks);
    }
    rt_unlock(saved);
}

void RT_IRAM c3_rt_sched_set_i154_hooks(const c3_rt_i154_hooks_t *hooks)
{
    unsigned saved = rt_lock();
    if (hooks) {
        g_i154_hooks = *hooks;
    } else {
        memset(&g_i154_hooks, 0, sizeof g_i154_hooks);
    }
    rt_unlock(saved);
}

bool RT_IRAM c3_rt_sched_node_is_deferrable_acl(uintptr_t elt)
{
    return rt_family(elt) == C3_RT_ACL &&
        g_rt_sched.acl_skip_streak < rt_acl_defer_limit() &&
        NODE_PRIO(elt) < RT_BIS_NATIVE_PRIO;
}

#define RT_WRAP_HUS (UINT64_C(625) << 28)

static inline __attribute__((always_inline)) uint64_t rt_elapsed_hus(
    uint64_t after, uint64_t before)
{
    return after >= before ? after - before : RT_WRAP_HUS - (before - after);
}

bool RT_IRAM c3_rt_sched_standalone_cutoff(uint64_t now_hus, bool allow_acl_defer,
                                           uint32_t setup_guard_hus,
                                           c3_rt_sched_cutoff_t *out)
{
    if (!out) return false;
    out->valid = false;
    out->has_cutoff = false;
    out->adv_overlap = false;
    out->acl_deferred = false;
    out->acl_prio_blocked = false;
    out->acl_close_blocked = false;
    out->acl_nondef_blocked = false;
    out->wait_is_acl = false;
    out->acl_prio_seen = 0u;
    out->wait_dur_hus = 0u;
    out->wait_start_hus = 0u;
    out->guarded_hus = 0u;
    out->cutoff_hus = 0u;
    if (now_hus >= RT_WRAP_HUS) return false;
    unsigned saved = rt_lock();
    if (g_rt_sched.fault) {
        rt_unlock(saved);
        return false;
    }
    unsigned active_ret = retained_mask & ~finishing_mask;
    for (unsigned slot = 0u; active_ret; ++slot, active_ret >>= 1) {
        if (!(active_ret & 1u)) continue;
        if ((c3_rt_family_t)retained[slot][0] != C3_RT_BIS) {
            ++g_drop_diag.cutoff_ret_busy;
            rt_unlock(saved);
            return false;
        }
    }
    uintptr_t w = rt_ptr(ARB_WAIT_FIRST);
    bool acl_deferred_one = false;
    unsigned hop = 0u;
    for (; w != 0u && hop < 8u; ++hop) {
#if defined(ESP_PLATFORM)
        if (!rt_dram(w, 36u)) {
            rt_unlock(saved);
            return false;
        }
#endif
        uint32_t wc = NODE_COARSE(w);
        uint32_t wf = NODE_FINE(w);
        if (wc > RT_COARSE_MASK || wf >= 625u) {
            rt_unlock(saved);
            return false;
        }
        uint64_t wait_start = (uint64_t)wc * 625u + wf;
        uint64_t lead = rt_elapsed_hus(wait_start, now_hus);
        uint8_t mode = (uint8_t)(NODE_OPT(w) >> 14);
        uint8_t prio = NODE_PRIO(w);
        c3_rt_family_t wfam = rt_family(w);
        if (mode != 0u && prio < RT_BIS_NATIVE_PRIO &&
            lead >= RT_BIS_OPP_GUARD_HUS && lead < RT_WRAP_HUS / 2u) {
            if (lead < 22000u) {
                out->adv_overlap = true;
                ++g_drop_diag.cutoff_adv_overlap;
            }
            w = rt_ptr(NODE_NEXT(w));
            continue;
        }
        if (allow_acl_defer && !acl_deferred_one && mode == 0u) {
            uint32_t close_hus = ((uint32_t)g_rt_sched.prog_delay + 1u) * 625u + 300u;
            if (prio > out->acl_prio_seen) out->acl_prio_seen = prio;
            if (prio > g_drop_diag.cutoff_acl_prio_max) g_drop_diag.cutoff_acl_prio_max = prio;
            if (prio >= RT_BIS_NATIVE_PRIO) {
                out->acl_prio_blocked = true;
                ++g_drop_diag.cutoff_acl_prio;
            } else if (lead < close_hus || lead >= RT_WRAP_HUS / 2u) {
                out->acl_close_blocked = true;
                ++g_drop_diag.cutoff_acl_close;
            } else {
                if (wfam == C3_RT_ACL && g_rt_sched.acl_skip_streak < rt_acl_defer_limit()) {
                    acl_deferred_one = true;
                    out->acl_deferred = true;
                    w = rt_ptr(NODE_NEXT(w));
                    continue;
                }
                out->acl_nondef_blocked = true;
                ++g_drop_diag.cutoff_acl_nondef;
            }
        }
        uint32_t wait_guard = (setup_guard_hus > RT_BIS_NATIVE_GUARD_HUS)
            ? setup_guard_hus : RT_BIS_NATIVE_GUARD_HUS;
        if (wfam != C3_RT_ACL && wfam != C3_RT_BIS && wait_guard < RT_BIS_OPP_GUARD_HUS) {
            wait_guard = RT_BIS_OPP_GUARD_HUS;
        }
        uint64_t guarded = wait_start >= wait_guard
            ? wait_start - wait_guard
            : RT_WRAP_HUS - (wait_guard - wait_start);
        uint64_t cutoff = rt_elapsed_hus(guarded, now_hus);
        if (!cutoff || cutoff >= RT_WRAP_HUS / 2u) {
            ++g_drop_diag.cutoff_zero;
            rt_unlock(saved);
            return false;
        }
        out->valid = true;
        out->has_cutoff = true;
        out->wait_is_acl = (wfam == C3_RT_ACL);
        out->wait_dur_hus = NODE_DUR(w);
        out->wait_start_hus = wait_start;
        out->guarded_hus = guarded;
        out->cutoff_hus = cutoff;
        rt_unlock(saved);
        return true;
    }
    if (hop == 8u && w != 0u) {
        rt_unlock(saved);
        return false;
    }
    out->valid = true;
    out->has_cutoff = false;
    rt_unlock(saved);
    return true;
}

bool RT_IRAM c3_rt_sched_should_wait_gap_acl(uint64_t now_hus, uint64_t bis_start_hus,
                                             const c3_rt_sched_cutoff_t *cut)
{
    if (!cut || !cut->valid || !cut->has_cutoff || !cut->wait_is_acl ||
        now_hus >= RT_WRAP_HUS || bis_start_hus >= RT_WRAP_HUS) {
        return false;
    }
    uint64_t req_lead = rt_elapsed_hus(bis_start_hus, now_hus);
    uint64_t wait_lead = rt_elapsed_hus(cut->wait_start_hus, now_hus);
    if (req_lead >= RT_WRAP_HUS / 2u || wait_lead >= RT_WRAP_HUS / 2u ||
        wait_lead >= req_lead || req_lead <= 6000u) {
        return false;
    }
    uint64_t est_acl = cut->wait_dur_hus;
    uint64_t min_est = g_rt_sched.acl_max_evt_slots
        ? ((uint64_t)g_rt_sched.acl_max_evt_slots * 1250u + 100u)
        : 2600u;
    if (est_acl < min_est) est_acl = min_est;
    uint64_t gap_to_bis = req_lead - wait_lead;
    return gap_to_bis >= est_acl + 4200u;
}

void c3_rt_sched_get_air_diag(c3_rt_sched_air_diag_t *out, bool reset)
{
    if (!out) return;
    unsigned saved = rt_lock();
    *out = g_air_diag;
    if (out->acl_node_dur_min_hus == UINT32_MAX) out->acl_node_dur_min_hus = 0u;
    if (out->acl_desc_dur_min_hus == UINT32_MAX) out->acl_desc_dur_min_hus = 0u;
    if (out->acl_air_min_hus == UINT32_MAX) out->acl_air_min_hus = 0u;
    if (out->bis_air_min_hus == UINT32_MAX) out->bis_air_min_hus = 0u;
    if (reset) {
        rt_air_diag_reset();
    }
    rt_unlock(saved);
}

void c3_rt_sched_get_drop_diag(c3_rt_sched_drop_diag_t *out, bool reset)
{
    if (!out) return;
    unsigned saved = rt_lock();
    *out = g_drop_diag;
    out->prog_delay = g_rt_sched.prog_delay;
    if (reset) {
        rt_drop_diag_reset();
    }
    rt_unlock(saved);
}

uint32_t RT_IRAM c3_rt_sched_insert(uintptr_t elt)
{
    return rt_arb_insert(rt_u32(elt));
}

uint32_t RT_IRAM c3_rt_sched_remove(uintptr_t elt, uint32_t not_waiting)
{
    return rt_arb_remove(rt_u32(elt), not_waiting);
}

bool RT_IRAM c3_rt_sched_prog_push(void *descriptor)
{
    unsigned saved = rt_lock();
    bool ok = rt_prog_push_body(descriptor);
    rt_unlock(saved);
    return ok;
}

bool RT_IRAM c3_rt_sched_prog_end(void)
{
    if (!g_rt_sched.active || g_rt_sched.fault) return false;
    rt_prog_end_isr();
    return !g_rt_sched.fault;
}

bool RT_IRAM c3_rt_sched_prog_skip(void)
{
    if (!g_rt_sched.active || g_rt_sched.fault) return false;
    rt_prog_skip_isr();
    return !g_rt_sched.fault;
}

bool RT_IRAM c3_rt_sched_reconcile(void)
{
    if (!g_rt_sched.active || g_rt_sched.fault) return false;
    unsigned saved = rt_lock();
    for (unsigned i = 0u; i < 16u; ++i) {
        uint8_t count = PROG_COUNT;
        if (!count) {
            rt_sleep_clear();
            rt_unlock(saved);
            return true;
        }
        unsigned slot = PROG_CONSUMER;
        if (slot >= 16u || !PROG_VALID(slot)) {
            g_rt_sched.fault = 1u;
            rt_unlock(saved);
            return false;
        }
#if defined(ESP_PLATFORM)
        uint16_t ctrl = *(volatile const uint16_t *)(g_rt_sched.em_base + 16u * slot);
#else
        uint16_t ctrl = *(volatile const uint16_t *)(g_test_io->em_base + 16u * slot);
#endif
        unsigned state = (ctrl >> 3) & 7u;
        if (state == 6u) {
            rt_prog_skip_isr();
        } else if (state >= 3u && state <= 5u) {
            rt_prog_end_isr();
        } else {
            break;
        }
        if (g_rt_sched.fault || PROG_COUNT >= count) {
            rt_unlock(saved);
            return false;
        }
    }
    bool empty = (PROG_COUNT == 0u);
    rt_unlock(saved);
    return empty;
}

#if defined(ESP_PLATFORM)
static bool idle_hardware(void)
{
    const uint32_t ctrl = *(volatile const uint32_t *)(uintptr_t)0x6003100cu;
    const uint32_t ble_irq = *(volatile const uint32_t *)(uintptr_t)0x60031010u;
    return !(ARB_WAIT_FIRST | ARB_WAIT_LAST | ARB_CURR | ARB_CANCEL_FIRST | ARB_CANCEL_LAST) &&
        !PROG_COUNT && (PROG_CONSUMER == PROG_PRODUCER) &&
        !(ctrl & 0x800u) && !ble_irq;
}

bool c3_rt_sched_activate(c3_rt_finish_begin_fn_t finish_begin,
                          c3_rt_finish_end_fn_t finish_end)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || g_rt_sched.active) {
        return false;
    }
    const uint8_t delay = *(const volatile uint8_t *)&rwip_prog_delay;
    if (!delay || delay > 10u) return false;

    for (unsigned attempt = 0u; attempt < 25u; ++attempt) {
        if (btdm_power_state_active() && idle_hardware()) break;
        if (attempt == 24u) return false;
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    const uint32_t irq8 = 1u << 8;
    const uint8_t ble_map = REG_READ(INTERRUPT_CORE0_RWBLE_IRQ_MAP_REG) & INTERRUPT_CORE0_RWBLE_IRQ_MAP_M;
    if (ble_map != 8u || !(REG_READ(INTERRUPT_CORE0_CPU_INT_ENABLE_REG) & irq8)) {
        return false;
    }

    vTaskSuspendAll();
    unsigned saved = rt_lock();
    esp_cpu_intr_disable(irq8);

    const uintptr_t stock = (uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p;
    register uintptr_t em_a0 __asm__("a0") = 0u;
    __asm__ volatile("call r_emi_get_mem_addr_by_offset" : "+r"(em_a0)
                     : : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    const uintptr_t em_base = em_a0;
    register uintptr_t cs_a0 __asm__("a0") = 0x0400u;
    __asm__ volatile("call r_emi_get_mem_addr_by_offset" : "+r"(cs_a0)
                     : : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    const uintptr_t em_cs_base = cs_a0;

    bool ok = stock && !(stock & 3u) &&
        esp_ptr_in_dram((const void *)stock) &&
        rt_v3_baseline((const uint32_t *)stock) &&
        em_base && !(em_base & 1u) && esp_ptr_in_dram((const void *)em_base) &&
        em_cs_base && !(em_cs_base & 1u) &&
        esp_ptr_in_dram((const void *)em_cs_base) &&
        esp_ptr_in_dram((const void *)(em_cs_base + 12u * 90u - 1u)) &&
        btdm_power_state_active() && idle_hardware();

    if (ok) {
        memset(&g_rt_sched, 0, sizeof g_rt_sched);
        memset(retained, 0, sizeof retained);
        memset(retained_fam, 0, sizeof retained_fam);
        memset(retained_cs_cap, 0, sizeof retained_cs_cap);
        held_bis_node = 0u;
        rt_air_diag_reset();
        rt_drop_diag_reset();
        retained_mask = 0u;
        finishing_mask = 0u;
        bis_programs = 0u;
        bis_prog_node = 0u;
        start_dispatch_depth = 0u;
        memcpy(g_rt_sched.table, (const void *)stock, sizeof g_rt_sched.table);
        g_rt_sched.stock_table = stock;
        g_rt_sched.stock_prog_push = RT_REAL_PROG_PUSH_ADDR;
        g_rt_sched.em_base = em_base;
        g_rt_sched.em_cs_base = em_cs_base;
        g_rt_sched.prog_delay = delay;
        g_rt_sched.finish_begin = finish_begin;
        g_rt_sched.finish_end = finish_end;

        g_rt_sched.table[0x6a0u / 4u] = (uint32_t)(uintptr_t)rt_arb_conflict;
        g_rt_sched.table[0x6a4u / 4u] = (uint32_t)(uintptr_t)rt_arb_retry;
        g_rt_sched.table[0x6a8u / 4u] = (uint32_t)(uintptr_t)rt_arb_event_start_isr;
        g_rt_sched.table[0x6acu / 4u] = (uint32_t)(uintptr_t)rt_arb_init;
        g_rt_sched.table[0x6b0u / 4u] = (uint32_t)(uintptr_t)rt_arb_insert;
        g_rt_sched.table[0x6b4u / 4u] = (uint32_t)(uintptr_t)rt_arb_prog_timer;
        g_rt_sched.table[0x6b8u / 4u] = (uint32_t)(uintptr_t)rt_arb_remove;
        g_rt_sched.table[0x6bcu / 4u] = (uint32_t)(uintptr_t)rt_arb_sw_isr;
        g_rt_sched.table[0x6c0u / 4u] = (uint32_t)(uintptr_t)rt_prog_end_isr;
        g_rt_sched.table[0x6c8u / 4u] = (uint32_t)(uintptr_t)rt_prog_push_entry;
        g_rt_sched.table[0x6d0u / 4u] = (uint32_t)(uintptr_t)rt_prog_skip_isr;
        g_rt_sched.table[0x904u / 4u] = (uint32_t)(uintptr_t)rt_prog_end_isr;

        __asm__ volatile("fence rw, rw" ::: "memory");
        *(uintptr_t *volatile *)&r_ip_funcs_p = (uintptr_t *)g_rt_sched.table;
        __asm__ volatile("fence rw, rw" ::: "memory");
        g_rt_sched.active = 1u;
    }

    esp_cpu_intr_enable(irq8);
    rt_unlock(saved);
    (void)xTaskResumeAll();
    return ok && (uintptr_t)r_ip_funcs_p == (uintptr_t)g_rt_sched.table;
}

bool c3_rt_sched_retire(c3_rt_sched_stats_t *out)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !g_rt_sched.active) {
        return false;
    }
    bool idle = false;
    for (unsigned wait = 0u; wait < 100u; ++wait) {
        if (idle_hardware()) {
            idle = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!idle) return false;

    const uint32_t irq8 = 1u << 8;
    vTaskSuspendAll();
    unsigned saved = rt_lock();
    esp_cpu_intr_disable(irq8);

    bool ok = idle_hardware() &&
        !g_rt_sched.fault && !retained_mask && !finishing_mask && !bis_programs && !i154_programs &&
        (uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p == (uintptr_t)g_rt_sched.table &&
        g_rt_sched.stock_table != 0u;
    if (ok) {
        *(uintptr_t *volatile *)&r_ip_funcs_p = (uintptr_t *)g_rt_sched.stock_table;
        __asm__ volatile("fence rw, rw" ::: "memory");
        g_rt_sched.active = 0u;
        memset(&g_bis_tx_hooks, 0, sizeof g_bis_tx_hooks);
        memset(&g_i154_hooks, 0, sizeof g_i154_hooks);
    }

    esp_cpu_intr_enable(irq8);
    rt_unlock(saved);
    (void)xTaskResumeAll();

    if (out) {
        *out = (c3_rt_sched_stats_t){
            .inserts = g_rt_sched.inserts,
            .removes = g_rt_sched.removes,
            .starts = g_rt_sched.starts,
            .cancels = g_rt_sched.cancels,
            .pushes = g_rt_sched.pushes,
            .ends = g_rt_sched.ends,
            .skips = g_rt_sched.skips,
            .insert_us_max = g_rt_sched.insert_cycles_max / 160u,
            .start_us_max = g_rt_sched.start_cycles_max / 160u,
            .end_us_max = g_rt_sched.end_cycles_max / 160u,
            .fault = g_rt_sched.fault,
        };
    }
    return ok && (uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p == g_rt_sched.stock_table;
}
#else
bool c3_rt_sched_activate(c3_rt_finish_begin_fn_t finish_begin,
                          c3_rt_finish_end_fn_t finish_end)
{
    (void)finish_begin;
    (void)finish_end;
    return false;
}

bool c3_rt_sched_retire(c3_rt_sched_stats_t *out)
{
    if (out) memset(out, 0, sizeof *out);
    g_rt_sched.active = 0u;
    return true;
}

void c3_rt_sched_test_bind(c3_rt_sched_test_io_t *io,
                            c3_rt_finish_begin_fn_t finish_begin,
                            c3_rt_finish_end_fn_t finish_end)
{
    memset(&g_rt_sched, 0, sizeof g_rt_sched);
    memset(&g_bis_tx_hooks, 0, sizeof g_bis_tx_hooks);
    memset(&g_i154_hooks, 0, sizeof g_i154_hooks);
    retained_mask = finishing_mask = bis_programs = i154_programs = 0;
    bis_prog_node = 0u;
    start_dispatch_depth = 0u;
    memset(retained_fam, 0, sizeof retained_fam);
    memset(retained_cs_cap, 0, sizeof retained_cs_cap);
    held_bis_node = 0u;
    rt_air_diag_reset();
    rt_drop_diag_reset();
    s_host_ptr_count = 0u;
    g_test_io = io;
    if (io) {
        g_rt_sched.prog_delay = io->prog_delay;
        g_rt_sched.em_base = (uintptr_t)io->em_base;
        g_rt_sched.em_cs_base = (uintptr_t)io->em_cs_base;
        g_rt_sched.active = 1u;
    }
    g_rt_sched.finish_begin = finish_begin;
    g_rt_sched.finish_end = finish_end;
}

uint32_t c3_rt_sched_test_track(const void *p) { return rt_u32((uintptr_t)p); }
void c3_rt_sched_test_arb_start_isr(void) { rt_arb_event_start_isr(); }
void c3_rt_sched_test_arb_sw_isr(void) { rt_arb_sw_isr(); }
void c3_rt_sched_test_prog_end_isr(void) { rt_prog_end_isr(); }
void c3_rt_sched_test_prog_skip_isr(void) { rt_prog_skip_isr(); }
void c3_rt_sched_test_arb_init(uint32_t reset) { rt_arb_init(reset); }
uint32_t c3_rt_sched_test_arb_conflict(uintptr_t a, uintptr_t b)
{
    return rt_arb_conflict(rt_u32(a), rt_u32(b));
}
void c3_rt_sched_test_arb_retry(uintptr_t elt)
{
    rt_arb_retry(rt_u32(elt));
}
#endif
