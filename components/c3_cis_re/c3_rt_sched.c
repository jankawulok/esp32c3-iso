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
#define RT_BIS_NATIVE_GUARD_HUS 2600u

static inline __attribute__((always_inline)) bool rt_is_bis_node(uintptr_t elt)
{
    return NODE_PRIO(elt) == RT_BIS_NATIVE_PRIO;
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

static inline __attribute__((always_inline)) uint32_t rt_conflict_sched(uintptr_t a, uintptr_t b)
{
    uint32_t ad = NODE_DUR(a), bd = NODE_DUR(b);
    if (rt_is_bis_node(a) != rt_is_bis_node(b)) {
        ad += RT_BIS_NATIVE_GUARD_HUS;
        bd += RT_BIS_NATIVE_GUARD_HUS;
    }
    return rt_conflict_dur(a, ad, b, bd);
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

static void RT_IRAM rt_shift_after_sched(uintptr_t elt, uintptr_t b)
{
    uint32_t rf = NODE_FINE(elt);
    uint32_t bc = NODE_COARSE(b), bf = NODE_FINE(b), bd = NODE_DUR(b);
    if (rt_is_bis_node(elt) != rt_is_bis_node(b)) {
        bd += RT_BIS_NATIVE_GUARD_HUS;
    }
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
}

static void RT_IRAM rt_retry_displaced(uintptr_t inserted_elt)
{
    uintptr_t pending = rt_ptr(ARB_CANCEL_FIRST);
    if (!pending) return;
    ARB_CANCEL_FIRST = 0u;
    ARB_CANCEL_LAST = 0u;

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
    uint32_t now_c, now_f;
    rt_time_get(&now_c, &now_f);

    uint32_t ec = (now_c + g_rt_sched.prog_delay + 1u) & RT_COARSE_MASK;
    uint32_t ef = now_f + 375u;
    if (ef >= 625u) {
        ef -= 625u;
        ec = (ec + 1u) & RT_COARSE_MASK;
    }

    uint32_t cc = NODE_COARSE(elt), cf = NODE_FINE(elt);
    uint16_t opt = NODE_OPT(elt);
    uint8_t mode = (uint8_t)(opt >> 14);
    uint8_t prio = NODE_PRIO(elt);

    if (((cc - ec) & RT_COARSE_MASK) >= 0x07ffffffu || (cc == ec && cf < ef)) {
        if (!mode) {
            rt_unlock(saved);
            return 1u;
        }
        cc = (ec + (cf < ef)) & RT_COARSE_MASK;
        NODE_COARSE(elt) = cc;
    }
    if (!rt_deadline_ok(elt)) {
        rt_unlock(saved);
        return 1u;
    }

    uintptr_t cand_prev = 0u, victim_start = 0u, victim_end = 0u;
    uintptr_t walk = rt_ptr(ARB_WAIT_FIRST);
    uintptr_t curr = rt_ptr(ARB_CURR);

    if (curr) {
        uint32_t rel = rt_conflict_sched(elt, curr);
        uint32_t act = rt_pair_action(rel, prio, NODE_PRIO(curr), true, mode);
        if (act == ACT_REFUSE) {
            rt_unlock(saved);
            return 1u;
        }
        if (act == ACT_STOP_BEFORE || act == ACT_ACTIVE_STOP) {
            goto splice;
        }
        if (act == ACT_SHIFT) {
            rt_shift_after_sched(elt, curr);
            if (!rt_deadline_ok(elt)) {
                rt_unlock(saved);
                return 1u;
            }
        }
    }

    while (walk) {
        uint32_t rel = rt_conflict_sched(elt, walk);
        uint32_t act = rt_pair_action(rel, prio, NODE_PRIO(walk), false, mode);
        if (act == ACT_STOP_BEFORE) {
            break;
        }
        if (act == ACT_DISPLACE_STOP) {
            if (!victim_start) victim_start = walk;
            victim_end = walk;
            break;
        }
        if (act == ACT_DISPLACE_WALK) {
            if (!victim_start) victim_start = walk;
            victim_end = walk;
            walk = rt_ptr(NODE_NEXT(walk));
            continue;
        }
        if (act == ACT_SHIFT) {
            victim_start = 0u;
            victim_end = 0u;
            rt_shift_after_sched(elt, walk);
            if (!rt_deadline_ok(elt)) {
                rt_unlock(saved);
                return 1u;
            }
            cand_prev = walk;
            walk = rt_ptr(NODE_NEXT(walk));
            continue;
        }
        if (act == ACT_REFUSE) {
            rt_unlock(saved);
            return 1u;
        }
        if (!victim_start) cand_prev = walk;
        walk = rt_ptr(NODE_NEXT(walk));
    }

splice:;
    uintptr_t after;
    if (victim_start) {
        after = rt_ptr(NODE_NEXT(victim_end));
        rt_cancel_append(victim_start, victim_end);
    } else {
        after = cand_prev ? rt_ptr(NODE_NEXT(cand_prev)) : rt_ptr(ARB_WAIT_FIRST);
    }
    NODE_NEXT(elt) = rt_u32(after);
    bool new_head = (cand_prev == 0u);
    if (cand_prev) NODE_NEXT(cand_prev) = rt_u32(elt);
    else ARB_WAIT_FIRST = rt_u32(elt);
    if (!after) ARB_WAIT_LAST = rt_u32(elt);

    if (victim_start) {
        rt_retry_displaced(elt);
    }
    if (new_head || victim_start) {
        rt_prog_timer_at(now_c, now_f);
    }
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

static void RT_IRAM rt_arb_event_start_isr(void)
{
    unsigned saved = rt_lock();
    uint32_t now_c = 0u, now_f = 0u;
    bool have_time = false;
    while (ARB_WAIT_FIRST) {
        uintptr_t head = rt_ptr(ARB_WAIT_FIRST);
        if (!have_time) {
            rt_time_get(&now_c, &now_f);
            have_time = true;
        }
        uint32_t kind = rt_prepare_classify(NODE_COARSE(head), NODE_FINE(head),
                                            now_c, now_f, g_rt_sched.prog_delay);
        if (kind == PREP_WAIT) break;

        ARB_WAIT_FIRST = NODE_NEXT(head);
        if (!ARB_WAIT_FIRST) ARB_WAIT_LAST = 0u;
        NODE_NEXT(head) = 0u;

        if (kind == PREP_LATE) {
            rt_cancel_append(head, head);
            continue;
        }

        ARB_CURR = rt_u32(head);
        uint32_t cbk = NODE_CB_START(head);
        ++g_rt_sched.starts;
        if (!rt_is_bis_node(head) && (NODE_OPT(head) >> 14) == 0u) {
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
    } else if (have_time) {
        rt_prog_timer_at(now_c, now_f);
    } else {
        rt_prog_timer();
    }
    if (ARB_CANCEL_FIRST) {
        rt_sw_int_req();
    }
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
        uint32_t cbk = NODE_CB_CANCEL(head);
        ++g_rt_sched.cancels;
        if (!rt_is_bis_node(head) && (NODE_OPT(head) >> 14) == 0u &&
            g_rt_sched.acl_skip_streak < 255u) {
            ++g_rt_sched.acl_skip_streak;
        }
        if (cbk) {
            rt_call_arb_cb(cbk, head, true);
        }
    }
    rt_unlock(saved);
}

static bool RT_IRAM rt_prog_push_body(void *descriptor)
{
    if (!descriptor || PROG_COUNT >= 14u) {
        g_rt_sched.fault = 1u;
        return false;
    }
    unsigned prod = PROG_PRODUCER;
    if (prod >= 16u) {
        g_rt_sched.fault = 1u;
        return false;
    }
#if defined(ESP_PLATFORM)
    uint16_t ctrl = *(volatile const uint16_t *)(g_rt_sched.em_base + 16u * prod);
    unsigned state = (ctrl >> 3) & 7u;
    if (state == 1u || state == 2u || state == 7u) {
        g_rt_sched.fault = 1u;
        return false;
    }
    register uintptr_t a0 __asm__("a0") = (uintptr_t)descriptor;
    register uintptr_t entry __asm__("s1") = 0x40001540u;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(entry)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    (void)a0;
#else
    if (g_test_io->em_base) {
        uint16_t ctrl = *(volatile const uint16_t *)(g_test_io->em_base + 16u * prod);
        unsigned state = (ctrl >> 3) & 7u;
        if (state == 1u || state == 2u || state == 7u) {
            g_rt_sched.fault = 1u;
            return false;
        }
    }
    ++g_test_io->rom_push_calls;
    if (g_test_io->on_rom_push && !g_test_io->on_rom_push(descriptor)) {
        g_rt_sched.fault = 1u;
        return false;
    }
#endif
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

    uint32_t coarse = PROG_COARSE(slot);
    uint32_t cbk = PROG_CBK(slot);
    uint32_t token = PROG_TOKEN(slot);
    uint32_t status = (state == 4u) ? 1u : 0u;
    unsigned ticket = g_rt_sched.finish_begin ? g_rt_sched.finish_begin() : 0u;

    if (cbk) {
        rt_call_prog_cb(cbk, coarse, token, status);
    }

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
    rt_unlock(saved);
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
    for (unsigned scanned = 0u; scanned < 16u; ++scanned) {
        if (!PROG_COUNT) break;
        if (cursor == PROG_PRODUCER) {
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
                uint32_t coarse = PROG_COARSE(cursor);
                uint32_t cbk = PROG_CBK(cursor);
                uint32_t token = PROG_TOKEN(cursor);
                if (cbk) {
                    rt_call_prog_cb(cbk, coarse, token, 4u);
                }
                if (cursor == PROG_CONSUMER) {
                    PROG_CONSUMER = (uint8_t)((cursor + 1u) & 15u);
                }
                PROG_VALID(cursor) = 0u;
                --PROG_COUNT;
                ++g_rt_sched.skips;
            }
        }
        cursor = (cursor + 1u) & 15u;
    }
    if (!PROG_COUNT) {
        rt_sleep_clear();
    }
    rt_unlock(saved);
}

const c3_rt_sched_t *RT_IRAM c3_rt_sched_state(void)
{
    return &g_rt_sched;
}

bool RT_IRAM c3_rt_sched_acl_defer_allowed(void)
{
    return g_rt_sched.acl_skip_streak == 0u;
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

    bool ok = stock && !(stock & 3u) &&
        esp_ptr_in_dram((const void *)stock) &&
        em_a0 && !(em_a0 & 1u) && esp_ptr_in_dram((const void *)em_a0) &&
        btdm_power_state_active() && idle_hardware();

    if (ok) {
        memset(&g_rt_sched, 0, sizeof g_rt_sched);
        memcpy(g_rt_sched.table, (const void *)stock, sizeof g_rt_sched.table);
        g_rt_sched.stock_table = stock;
        g_rt_sched.em_base = em_a0;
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
        (uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p == (uintptr_t)g_rt_sched.table &&
        g_rt_sched.stock_table != 0u;
    if (ok) {
        *(uintptr_t *volatile *)&r_ip_funcs_p = (uintptr_t *)g_rt_sched.stock_table;
        __asm__ volatile("fence rw, rw" ::: "memory");
        g_rt_sched.active = 0u;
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
    s_host_ptr_count = 0u;
    g_test_io = io;
    if (io) {
        g_rt_sched.prog_delay = io->prog_delay;
        g_rt_sched.em_base = (uintptr_t)io->em_base;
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
