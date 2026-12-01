#include "c3_rt_sched.h"
#include "c3_iso_scheduler.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t next;
    uint32_t coarse;
    uint32_t fine;
    uint32_t latest;
    uint32_t dur;
    uint16_t opt;
    uint8_t prio;
    uint8_t op23;
    uint32_t cb_start;
    uint32_t op28;
    uint32_t cb_cancel;
} __attribute__((packed)) fake_elt_t;

_Static_assert(sizeof(fake_elt_t) == 36u, "Arbiter prefix must be 36 bytes");

static uint8_t s_arb_env[20];
static uint8_t s_prog_env[259];
static uint8_t s_em_base[256];
static c3_rt_sched_test_io_t s_io;

static uintptr_t s_cb_args[8];
static uintptr_t s_cb_fns[8];
static uint8_t s_cb_is_cancel[8];
static unsigned s_cb_count;

static uint32_t s_prog_coarse[8];
static uint32_t s_prog_token[8];
static uint32_t s_prog_status[8];
static unsigned s_prog_count;

static unsigned s_seq_log[8];
static unsigned s_seq_idx;
static unsigned s_begin_ticket;

static void reset_env(uint8_t delay, uint32_t now_c, uint32_t now_f)
{
    memset(s_arb_env, 0, sizeof s_arb_env);
    memset(s_prog_env, 0, sizeof s_prog_env);
    memset(s_em_base, 0, sizeof s_em_base);
    memset(&s_io, 0, sizeof s_io);
    s_io.sch_arb_env = s_arb_env;
    s_io.sch_prog_env = s_prog_env;
    s_io.em_base = s_em_base;
    s_io.prog_delay = delay;
    s_io.now_coarse = now_c;
    s_io.now_fine = now_f;
    s_cb_count = 0u;
    s_prog_count = 0u;
    s_seq_idx = 0u;
    s_begin_ticket = 42u;
    c3_rt_sched_test_bind(&s_io, NULL, NULL);
}

static uint32_t arb_word(unsigned off)
{
    uint32_t v;
    memcpy(&v, s_arb_env + off, 4u);
    return v;
}

static fake_elt_t make_elt(uint32_t c, uint32_t f, uint32_t dur, uint8_t prio,
                           uint8_t mode, unsigned retries, uint8_t prio_inc,
                           uint32_t latest, uint32_t cb_s, uint32_t cb_c)
{
    return (fake_elt_t){
        .coarse = c, .fine = f, .latest = latest, .dur = dur,
        .opt = (uint16_t)(((uint16_t)(mode & 3u) << 14) |
                          ((uint16_t)(retries & 63u) << 4) |
                          (prio_inc & 15u)),
        .prio = prio,
        .cb_start = cb_s,
        .cb_cancel = cb_c,
    };
}

static void on_cb_start(uintptr_t cbk, uintptr_t elt)
{
    s_cb_fns[s_cb_count] = cbk;
    s_cb_args[s_cb_count] = elt;
    s_cb_is_cancel[s_cb_count] = 0u;
    ++s_cb_count;
}

static void on_cb_cancel(uintptr_t cbk, uintptr_t elt)
{
    s_cb_fns[s_cb_count] = cbk;
    s_cb_args[s_cb_count] = elt;
    s_cb_is_cancel[s_cb_count] = 1u;
    ++s_cb_count;
}

static unsigned test_finish_begin(void)
{
    s_seq_log[s_seq_idx++] = 1u;
    return s_begin_ticket;
}

static void on_prog_cbk(uintptr_t cbk, uint32_t coarse, uint32_t token, uint32_t status)
{
    (void)cbk;
    s_prog_coarse[s_prog_count] = coarse;
    s_prog_token[s_prog_count] = token;
    s_prog_status[s_prog_count] = status;
    ++s_prog_count;
    s_seq_log[s_seq_idx++] = 2u;
    assert(s_prog_env[258] >= 1u);
}

static void test_finish_end(unsigned ticket)
{
    assert(ticket == s_begin_ticket);
    s_seq_log[s_seq_idx++] = 3u;
    assert(s_prog_env[258] == 0u);
}

static void test_conflict_equivalence(void)
{
    reset_env(2u, 100u, 0u);
    const uint32_t wrap_c = 0x10000000u;
    const uint64_t wrap = C3_ISO_SCHED_WRAP;
    uint64_t starts[6] = {
        wrap - 1000u,
        wrap - 200u,
        100u,
        1500u,
        5000u,
        62500u,
    };
    uint32_t durs[3] = {625u, 1900u, 3000u};
    for (unsigned ia = 0; ia < 6; ++ia) {
        for (unsigned ib = 0; ib < 6; ++ib) {
            for (unsigned da = 0; da < 3; ++da) {
                for (unsigned db = 0; db < 3; ++db) {
                    fake_elt_t ea = make_elt((uint32_t)((starts[ia] / 625u) % wrap_c),
                                             (uint32_t)(starts[ia] % 625u),
                                             durs[da], 1u, 0u, 0u, 0u, 0u, 0u, 0u);
                    fake_elt_t eb = make_elt((uint32_t)((starts[ib] / 625u) % wrap_c),
                                             (uint32_t)(starts[ib] % 625u),
                                             durs[db], 1u, 0u, 0u, 0u, 0u, 0u, 0u);
                    c3_iso_sched_request_t ra = {.start_hus = starts[ia], .duration_hus = durs[da]};
                    c3_iso_sched_request_t rb = {.start_hus = starts[ib], .duration_hus = durs[db]};
                    c3_iso_native_relation_t expected = C3_ISO_REL_BEFORE;
                    assert(c3_iso_scheduler_native_conflict(&ra, &rb, &expected));
                    uint32_t got = c3_rt_sched_test_arb_conflict((uintptr_t)&ea, (uintptr_t)&eb);
                    assert(got == (uint32_t)expected);
                }
            }
        }
    }
}

static void test_insert_remove_and_displace(void)
{
    reset_env(2u, 100u, 0u);
    fake_elt_t b = make_elt(120u, 0u, 1900u, 2u, 0u, 0u, 0u, 0u, 0x1110u, 0x2220u);
    fake_elt_t a = make_elt(110u, 0u, 1900u, 2u, 0u, 0u, 0u, 0u, 0x1112u, 0x2222u);
    fake_elt_t c = make_elt(130u, 0u, 1900u, 2u, 0u, 0u, 0u, 0u, 0x1114u, 0x2224u);

    assert(c3_rt_sched_insert((uintptr_t)&b) == 0u);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&b && arb_word(4u) == (uint32_t)(uintptr_t)&b);
    assert(s_io.timer_calls == 1u && s_io.timer_coarse == 118u && s_io.timer_fine == 0u);

    /* New head rearms timer */
    assert(c3_rt_sched_insert((uintptr_t)&a) == 0u);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&a && a.next == (uint32_t)(uintptr_t)&b);
    assert(s_io.timer_calls == 2u && s_io.timer_coarse == 108u);

    /* Append at tail does NOT rearm timer */
    assert(c3_rt_sched_insert((uintptr_t)&c) == 0u);
    assert(arb_word(4u) == (uint32_t)(uintptr_t)&c && b.next == (uint32_t)(uintptr_t)&c);
    assert(s_io.timer_calls == 2u);

    /* Late fixed-mode node is refused */
    fake_elt_t late = make_elt(102u, 0u, 625u, 5u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&late) == 1u);

    /* Overlapping equal-prio fixed-mode node is refused */
    fake_elt_t ov = make_elt(120u, 100u, 1000u, 2u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&ov) == 1u);

    /* Higher-priority node displaces b cleanly and sends b to cancel (mode=0) */
    fake_elt_t hi = make_elt(121u, 0u, 1200u, 5u, 0u, 0u, 0u, 0u, 0x1116u, 0x2226u);
    assert(c3_rt_sched_insert((uintptr_t)&hi) == 0u);
    assert(a.next == (uint32_t)(uintptr_t)&hi && hi.next == (uint32_t)(uintptr_t)&c);
    assert(arb_word(12u) == (uint32_t)(uintptr_t)&b && arb_word(16u) == (uint32_t)(uintptr_t)&b);
    assert(s_io.sw_req_calls == 1u);

    /* Drain cancel via SW ISR */
    s_io.on_cb_cancel = on_cb_cancel;
    c3_rt_sched_test_arb_sw_isr();
    assert(s_cb_count == 1u && s_cb_is_cancel[0] == 1u &&
           s_cb_args[0] == (uintptr_t)&b && s_cb_fns[0] == 0x2220u);
    assert(arb_word(12u) == 0u && arb_word(16u) == 0u);

    /* Displacing a retry-eligible node reinserts it shifted after winner */
    fake_elt_t adv = make_elt(140u, 0u, 1250u, 1u, 2u, 2u, 1u, 160u, 0x1118u, 0x2228u);
    fake_elt_t bis = make_elt(140u, 0u, 1900u, 6u, 0u, 0u, 0u, 0u, 0x111au, 0x222au);
    assert(c3_rt_sched_insert((uintptr_t)&adv) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)&bis) == 0u);
    assert(bis.next == (uint32_t)(uintptr_t)&adv);
    assert(adv.coarse == 144u && adv.prio == 2u && ((adv.opt >> 4) & 63u) == 1u);

    /* Remove head (a) with mode=0 advances wait head & rearms timer */
    uint32_t prev_t = s_io.timer_calls;
    assert(c3_rt_sched_remove((uintptr_t)&a, 0u) == 0u);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&hi);
    assert(s_io.timer_calls == prev_t + 1u && s_io.timer_coarse == 119u);

    /* Remove absent node returns 2 on mode=0, 0 on mode=1 */
    assert(c3_rt_sched_remove((uintptr_t)&a, 0u) == 2u);
    assert(c3_rt_sched_remove((uintptr_t)&a, 1u) == 0u);
}

static void test_shift_and_active_conflict(void)
{
    reset_env(2u, 200u, 0u);
    fake_elt_t cur = make_elt(200u, 0u, 2500u, 3u, 0u, 0u, 0u, 0u, 0u, 0u);
    /* Active node overlaps cur (200..204): shifting candidate mode=1 moves past cur */
    uint32_t ptr = c3_rt_sched_test_track(&cur);
    memcpy(s_arb_env + 8u, &ptr, 4u);

    fake_elt_t cand = make_elt(202u, 0u, 1250u, 1u, 1u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&cand) == 0u);
    assert(cand.coarse == 204u && cand.fine == 0u);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&cand);

    /* Fixed-mode active conflicts against ARB_CURR must match ROM parity. */
    reset_env(2u, 190u, 0u);
    ptr = c3_rt_sched_test_track(&cur);
    memcpy(s_arb_env + 8u, &ptr, 4u);

    /* REL_OVERLAP_RIGHT (199..201 vs active 200..204): refused even when cand_prio > exist_prio */
    fake_elt_t ov_right = make_elt(199u, 0u, 1250u, 6u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&ov_right) == 1u);
    assert(arb_word(0u) == 0u);

    /* REL_CONTAINS (199..205.4 vs active 200..204): refused even when cand_prio > exist_prio */
    fake_elt_t contains = make_elt(199u, 0u, 4000u, 6u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&contains) == 1u);
    assert(arb_word(0u) == 0u);

    /* REL_CONTAINED (201..202.6 inside active 200..204): ACT_ACTIVE_STOP */
    fake_elt_t contained = make_elt(201u, 0u, 1000u, 6u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&contained) == 0u);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&contained);

    /* REL_OVERLAP_LEFT (202..206.8 vs active 200..204): ACT_ACTIVE_WALK */
    reset_env(2u, 190u, 0u);
    ptr = c3_rt_sched_test_track(&cur);
    memcpy(s_arb_env + 8u, &ptr, 4u);
    fake_elt_t ov_left = make_elt(202u, 0u, 3000u, 6u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(c3_rt_sched_insert((uintptr_t)&ov_left) == 0u);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&ov_left);
}

static void test_start_isr_and_prog_end_skip(void)
{
    reset_env(2u, 108u, 0u);
    s_io.on_cb_start = on_cb_start;
    s_io.on_cb_cancel = on_cb_cancel;
    s_io.on_prog_cbk = on_prog_cbk;
    c3_rt_sched_test_bind(&s_io, test_finish_begin, test_finish_end);

    fake_elt_t late = make_elt(100u, 0u, 1000u, 2u, 0u, 0u, 0u, 0u, 0x100u, 0x200u);
    fake_elt_t due  = make_elt(110u, 0u, 1900u, 2u, 0u, 0u, 0u, 0u, 0x300u, 0x400u);
    fake_elt_t wait = make_elt(120u, 0u, 1900u, 2u, 0u, 0u, 0u, 0u, 0x500u, 0x600u);

    /* Link late -> due -> wait directly via wait list pointers */
    late.next = c3_rt_sched_test_track(&due);
    due.next = c3_rt_sched_test_track(&wait);
    uint32_t wf = c3_rt_sched_test_track(&late), wl = c3_rt_sched_test_track(&wait);
    memcpy(s_arb_env + 0u, &wf, 4u);
    memcpy(s_arb_env + 4u, &wl, 4u);

    c3_rt_sched_test_arb_start_isr();
    /* late -> cancel, due -> started + curr, wait -> timer rearmed */
    assert(arb_word(12u) == (uint32_t)(uintptr_t)&late);
    assert(arb_word(8u) == (uint32_t)(uintptr_t)&due);
    assert(arb_word(0u) == (uint32_t)(uintptr_t)&wait);
    assert(s_cb_count == 1u && s_cb_is_cancel[0] == 0u && s_cb_args[0] == (uintptr_t)&due);
    assert(s_io.sw_req_calls == 1u && s_io.timer_coarse == 118u);

    /* Populate programmer slot 3 (consumer=3, producer=4, count=1), EM state=4 (status 1) */
    uint32_t slot3_c = 110u, slot3_cb = 0xdeadbeefu, slot3_tok = 0x531105u;
    memcpy(s_prog_env + 16u * 3u + 0u, &slot3_c, 4u);
    memcpy(s_prog_env + 16u * 3u + 4u, &slot3_cb, 4u);
    memcpy(s_prog_env + 16u * 3u + 8u, &slot3_tok, 4u);
    s_prog_env[16u * 3u + 12u] = 1u;
    s_prog_env[256] = 3u;
    s_prog_env[257] = 4u;
    s_prog_env[258] = 1u;
    uint16_t ctrl = (uint16_t)(4u << 3);
    memcpy(s_em_base + 16u * 3u, &ctrl, 2u);

    c3_rt_sched_test_prog_end_isr();
    assert(s_prog_count == 1u && s_prog_coarse[0] == 110u &&
           s_prog_token[0] == 0x531105u && s_prog_status[0] == 1u);
    assert(s_seq_idx == 3u && s_seq_log[0] == 1u && s_seq_log[1] == 2u && s_seq_log[2] == 3u);
    assert(s_prog_env[16u * 3u + 12u] == 0u && s_prog_env[256] == 4u &&
           s_prog_env[257] == 4u && s_prog_env[258] == 0u);
    assert(s_io.sleep_clear_calls == 1u);

    /* Test skip ISR normalizing 2->1 survivor (slot 0 active/state=2, slot 1 skipped/state=6) */
    memset(s_prog_env, 0, sizeof s_prog_env);
    memset(s_em_base, 0, sizeof s_em_base);
    s_prog_env[0u + 12u] = 1u;
    s_prog_env[16u + 12u] = 1u;
    s_prog_env[256] = 0u;
    s_prog_env[257] = 2u;
    s_prog_env[258] = 2u;
    uint16_t ctrl0 = (uint16_t)(2u << 3), ctrl1 = (uint16_t)(6u << 3);
    memcpy(s_em_base + 0u, &ctrl0, 2u);
    memcpy(s_em_base + 16u, &ctrl1, 2u);
    uint32_t s1_cb = 0xcafebabeu, s1_tok = 0x777u;
    memcpy(s_prog_env + 16u + 4u, &s1_cb, 4u);
    memcpy(s_prog_env + 16u + 8u, &s1_tok, 4u);

    c3_rt_sched_test_prog_skip_isr();
    assert(s_prog_count == 2u && s_prog_token[1] == 0x777u && s_prog_status[1] == 4u);
    assert(s_prog_env[16u + 12u] == 0u && s_prog_env[258] == 1u &&
           s_prog_env[256] == 0u && s_prog_env[257] == 1u);

    /* Push guard checks */
    uint8_t dummy_desc[32] = {0};
    assert(c3_rt_sched_prog_push(dummy_desc));
    s_em_base[16u * 1u] = (uint8_t)(1u << 3); /* state=1 busy at producer=1 */
    assert(!c3_rt_sched_prog_push(dummy_desc));
}

int main(void)
{
    test_conflict_equivalence();
    test_insert_remove_and_displace();
    test_shift_and_active_conflict();
    test_start_isr_and_prog_end_skip();
    puts("rt_sched: PASS");
    return 0;
}
