#include "c3_rt_sched.h"
#include "c3_iso_scheduler.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Native prefix fields used by the flat arbiter, with naturally aligned storage. */
static uint32_t acl[9], bis[9], bis2[9], bis3[9], scan[9], adv[9], aux[9], per_adv[9], sync_elt[9], i154_elt[9], unknown[9];
static uint32_t arb[5], prog[65], em[64];
static uint16_t em_cs[12 * 45];
static uint8_t *const queue = (uint8_t *)prog;
static c3_rt_family_t family(uintptr_t node)
{
    if (node == (uintptr_t)bis || node == (uintptr_t)bis2 || node == (uintptr_t)bis3) return C3_RT_BIS;
    if (node == (uintptr_t)acl) return C3_RT_ACL;
    if (node == (uintptr_t)scan) return C3_RT_SCAN;
    if (node == (uintptr_t)adv) return C3_RT_ADV;
    if (node == (uintptr_t)aux) return C3_RT_AUX;
    if (node == (uintptr_t)per_adv) return C3_RT_PER_ADV;
    if (node == (uintptr_t)sync_elt) return C3_RT_SYNC;
    return C3_RT_UNKNOWN;
}

static bool publish(void *raw)
{
    uint32_t *descriptor = raw;
    unsigned slot = queue[257];
    if (slot >= 16u || queue[slot * 16u + 12u]) return false;
    prog[slot * 4u + 0u] = descriptor[1];
    prog[slot * 4u + 1u] = descriptor[0];
    prog[slot * 4u + 2u] = descriptor[4];
    queue[slot * 16u + 12u] = 1u;
    queue[257] = (uint8_t)((slot + 1u) & 15u);
    ++queue[258];
    return true;
}

static unsigned s_cancel_count;
static uintptr_t s_cancel_order[4];
static bool s_reenter_done;
static bool s_reinsert_on_prog;
static uint32_t s_reinsert_rc;
static unsigned s_reinsert_calls;

static void on_prog_reinsert_acl(uintptr_t cbk, uint32_t coarse, uint32_t token, uint32_t status)
{
    (void)cbk;
    (void)coarse;
    (void)token;
    (void)status;
    ++s_reinsert_calls;
    if (s_reinsert_on_prog) {
        s_reinsert_on_prog = false;
        s_reinsert_rc = c3_rt_sched_insert((uintptr_t)acl);
    }
}

static void reset_hw(c3_rt_sched_test_io_t *io)
{
    memset(arb, 0, sizeof arb);
    memset(prog, 0, sizeof prog);
    memset(em, 0, sizeof em);
    memset(em_cs, 0, sizeof em_cs);
    memset(acl, 0, sizeof acl);
    memset(bis, 0, sizeof bis);
    memset(bis2, 0, sizeof bis2);
    memset(bis3, 0, sizeof bis3);
    memset(scan, 0, sizeof scan);
    memset(adv, 0, sizeof adv);
    memset(aux, 0, sizeof aux);
    memset(per_adv, 0, sizeof per_adv);
    memset(sync_elt, 0, sizeof sync_elt);
    io->now_coarse = 100u;
    io->now_fine = 0u;
    io->on_cb_cancel = NULL;
    io->on_prog_cbk = NULL;
    io->on_rom_push = publish;
    io->em_cs_base = (uint8_t *)em_cs;
    io->timer_coarse = 0u;
    io->timer_fine = 0u;
    s_reinsert_on_prog = false;
    s_reinsert_rc = 99u;
    s_reinsert_calls = 0u;
    c3_rt_sched_test_bind(io, NULL, NULL);
}

static void on_cancel_reenter(uintptr_t cbk, uintptr_t elt)
{
    (void)cbk;
    if (s_cancel_count < 4u) s_cancel_order[s_cancel_count++] = elt;
    if (!s_reenter_done && elt == (uintptr_t)adv) {
        s_reenter_done = true;
        acl[1] = 120u;
        acl[4] = 1250u;
        acl[5] = 245u << 16;
        assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    }
}

static unsigned s_foreign_idle_calls;
static void on_foreign_idle_cb(void)
{
    ++s_foreign_idle_calls;
}

static bool mock_tx_is_node(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb)
{
    return node == (uintptr_t)bis3 && start_cb == 0xaaaau && cancel_cb == 0xbbbbu;
}

static uint16_t s_seen_cs_max_on_push;
static uint16_t s_seen_cs_min_on_push;
static uint16_t s_seen_cs_max_on_cbk;
static uint16_t s_seen_cs_min_on_cbk;
static bool s_fail_next_push;

static bool publish_capture_cs(void *raw)
{
    uint8_t act_id = ((const uint8_t *)raw)[24];
    s_seen_cs_max_on_push = em_cs[act_id * 45u + 16u];
    s_seen_cs_min_on_push = em_cs[act_id * 45u + 15u];
    if (s_fail_next_push) {
        s_fail_next_push = false;
        return false;
    }
    return publish(raw);
}

static void on_prog_capture_cs(uintptr_t cbk, uint32_t coarse, uint32_t token, uint32_t status)
{
    (void)cbk;
    (void)coarse;
    (void)token;
    (void)status;
    /* Verify CS+32/CS+30 are restored BEFORE r_lld_con_frm_cbk executes. */
    s_seen_cs_max_on_cbk = em_cs[2u * 45u + 16u];
    s_seen_cs_min_on_cbk = em_cs[2u * 45u + 15u];
}

static void test_acl_coex_guards_maxevt_and_drop_diag(c3_rt_sched_test_io_t *io)
{
    c3_rt_sched_drop_diag_t dd;

    /* 1. Asymmetric guards: BIS -> ACL = 900 hus, ACL -> BIS = 1600 hus. */
    reset_hw(io);
    c3_rt_sched_set_acl_defer_max(1u);
    /* BIS at 110*625 (68750), dur=625 -> end=69375; +900 = 70275 = 112*625 + 275. */
    bis[1] = 110u; bis[2] = 0u; bis[4] = 625u; bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    /* ACL at 112*625 + 274 (gap = 899 hus) -> refused. */
    acl[1] = 112u; acl[2] = 274u; acl[4] = 625u; acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 1u);
    /* ACL at 112*625 + 275 (gap = 900 hus) -> accepted. */
    acl[1] = 112u; acl[2] = 275u; acl[4] = 625u; acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    /* Now reverse direction: ACL at 110*625 (68750), dur=625 -> end=69375.
     * With ACL -> BIS = 1600 hus, earliest non-colliding BIS is 70975 = 113*625 + 350. */
    reset_hw(io);
    c3_rt_sched_set_acl_defer_max(1u);
    acl[1] = 110u; acl[2] = 0u; acl[4] = 625u; acl[5] = 250u << 16; /* non-deferrable prio */
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    /* Gap = 1599 hus (113*625 + 349) -> refused even though > 900 hus. */
    bis[1] = 113u; bis[2] = 349u; bis[4] = 625u; bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u);
    c3_rt_sched_get_drop_diag(&dd, false);
    assert(dd.bis_ins_refuse_wait == 1u);
    /* Gap = 1600 hus (113*625 + 350) -> accepted cleanly. */
    bis[1] = 113u; bis[2] = 350u; bis[4] = 625u; bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(!c3_rt_sched_state()->fault);

    /* 2. Consecutive phase-collision deferrals with acl_defer_max = 4. */
    reset_hw(io);
    c3_rt_sched_set_acl_defer_max(4u);
    for (unsigned s = 1u; s <= 4u; ++s) {
        acl[1] = 110u + 10u * s; acl[2] = 0u; acl[4] = 1250u; acl[5] = 31u << 16;
        assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
        bis[1] = 110u + 10u * s; bis[2] = 0u; bis[4] = 1250u; bis[5] = 250u << 16;
        assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
        assert(c3_rt_sched_state()->acl_skip_streak == s);
        c3_rt_sched_test_arb_sw_isr();
        assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    }
    /* 5th consecutive collision refused; ACL start resets streak back to 0. */
    acl[1] = 160u; acl[2] = 0u; acl[4] = 1250u; acl[5] = 31u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    bis[1] = 160u; bis[2] = 0u; bis[4] = 1250u; bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u);
    io->now_coarse = 158u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(acl));
    assert(c3_rt_sched_state()->acl_skip_streak == 0u && c3_rt_sched_acl_defer_allowed());

    /* 3. Barrier hold + PREP_LATE under extended ACL + overrun accounting. */
    reset_hw(io);
    io->prog_delay = 3u;
    c3_rt_sched_test_bind(io, NULL, NULL);
    acl[1] = 110u; acl[2] = 0u; acl[4] = 1250u; acl[5] = 31u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    uint32_t d_acl[8] = {0x1111u, 110u, 0u, 1250u, 2u, 0u, 2u, 0u};
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    /* BIS at 116*625 (gap = 2500 > 1800). At now=113 it is PREP_DUE (prog_delay=3)
     * and held by PROG_COUNT barrier. */
    bis[1] = 116u; bis[2] = 0u; bis[4] = 1250u; bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    io->now_coarse = 113u; io->now_fine = 0u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[0] == c3_rt_sched_test_track(bis) && !arb[2]);
    /* ACL overruns past BIS's PREP_LATE boundary (116 - 3 + 1 = 114, now=115). */
    io->now_coarse = 115u; io->now_fine = 0u;
    c3_rt_sched_test_arb_start_isr();
    assert(!arb[0] && arb[3] == c3_rt_sched_test_track(bis));
    c3_rt_sched_test_arb_sw_isr();
    /* ACL finishes at 115*625 -> actual air = 5*625 = 3125 hus vs decl 1250 -> overrun 1875. */
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    c3_rt_sched_get_drop_diag(&dd, false);
    assert(dd.prog_delay == 3u);
    assert(dd.bis_barrier_holds == 1u);
    assert(dd.bis_prep_late == 1u);
    assert(dd.bis_prep_late_after_barrier == 1u);
    assert(dd.acl_overrun_count == 1u && dd.acl_overrun_max_hus == 1875u);

    /* 4. EM_BLE_CS->MAXEVTIME (CS+32) & MINEVTIME (CS+30) static cap, dynamic cap,
     * pre-callback restore on end/skip, failed-push restore, and CONNECT_IND skip. */
    reset_hw(io);
    io->prog_delay = 2u;
    c3_rt_sched_test_bind(io, NULL, NULL);
    io->on_rom_push = publish_capture_cs;
    io->on_prog_cbk = on_prog_capture_cs;
    em_cs[2u * 45u + 16u] = 110u; /* stock MAXEVTIME */
    em_cs[2u * 45u + 15u] = 4u;   /* stock MINEVTIME */
    c3_rt_sched_set_acl_max_evt_slots(2u);
    acl[1] = 110u; acl[2] = 0u; acl[4] = 3260u; acl[5] = 31u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    uint32_t d_cap[8] = {0x1111u, 110u, 0u, 3260u, 2u, 0u, 2u, 0u}; /* act_id=2 at byte 24 */
    assert(c3_rt_sched_prog_push(d_cap));
    assert(s_seen_cs_max_on_push == 2u && s_seen_cs_min_on_push == 2u);
    assert(em_cs[2u * 45u + 16u] == 2u && em_cs[2u * 45u + 15u] == 2u);
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(s_seen_cs_max_on_cbk == 110u && s_seen_cs_min_on_cbk == 4u);
    assert(em_cs[2u * 45u + 16u] == 110u && em_cs[2u * 45u + 15u] == 4u);
    c3_rt_sched_get_drop_diag(&dd, false);
    assert(dd.acl_maxevt_caps == 1u);

    /* Dynamic cap against waiting BIS (static cap = 0) + restore on skip. */
    c3_rt_sched_set_acl_max_evt_slots(0u);
    bis[1] = 117u; bis[2] = 0u; bis[4] = 1250u; bis[5] = 250u << 16; /* 4375 hus after 110 */
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    acl[1] = 110u; acl[2] = 0u; acl[4] = 1250u; acl[5] = 31u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    uint32_t d_dyn[8] = {0x1111u, 110u, 0u, 1250u, 2u, 0u, 2u, 0u};
    /* budget = 4375 - 1800 = 2575 -> 2575/1250 = 2 slots. */
    assert(c3_rt_sched_prog_push(d_dyn));
    assert(s_seen_cs_max_on_push == 2u && s_seen_cs_min_on_push == 2u);
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[1u * 4u] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(s_seen_cs_max_on_cbk == 110u && s_seen_cs_min_on_cbk == 4u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);

    /* CONNECT_IND exemption (NODE_DUR >= 12000 hus must NOT be capped). */
    c3_rt_sched_set_acl_max_evt_slots(1u);
    acl[1] = 120u; acl[2] = 0u; acl[4] = 21546u; acl[5] = 31u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    uint32_t d_conn[8] = {0x1111u, 120u, 0u, 21546u, 2u, 0u, 2u, 0u};
    assert(c3_rt_sched_prog_push(d_conn));
    assert(s_seen_cs_max_on_push == 110u && s_seen_cs_min_on_push == 4u);
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[2u * 4u] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();

    /* Failed stock_prog_push restores CS+32/CS+30 immediately. */
    acl[1] = 130u; acl[2] = 0u; acl[4] = 3260u; acl[5] = 31u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    s_fail_next_push = true;
    assert(!c3_rt_sched_prog_push(d_cap));
    assert(em_cs[2u * 45u + 16u] == 110u && em_cs[2u * 45u + 15u] == 4u);

    /* 5. Dynamic prog_delay close_hus in c3_rt_sched_standalone_cutoff(). */
    reset_hw(io);
    io->prog_delay = 3u;
    c3_rt_sched_test_bind(io, NULL, NULL);
    c3_rt_sched_set_acl_defer_max(4u);
    c3_rt_sched_cutoff_t cut;
    /* close_hus = (3+1)*625 + 300 = 2800 hus. ACL at 105*625 (lead=3125) is deferrable! */
    acl[1] = 105u; acl[2] = 0u; acl[4] = 1250u; acl[5] = 31u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(100u * 625u, true, 1400u, &cut));
    assert(cut.valid && cut.acl_deferred && !cut.acl_close_blocked);
    /* Lead = 2500 (< 2800) -> acl_close_blocked. */
    assert(c3_rt_sched_standalone_cutoff(101u * 625u, true, 1400u, &cut));
    assert(cut.valid && cut.has_cutoff && cut.acl_close_blocked && !cut.acl_deferred);
    io->prog_delay = 2u;
}

static void test_per_adv_and_bis_tx(c3_rt_sched_test_io_t *io)
{
    reset_hw(io);
    /* Register broadcaster BIS TX hook on bis3 node. */
    c3_rt_bis_tx_hooks_t hooks = {.is_node = mock_tx_is_node};
    c3_rt_sched_set_bis_tx_hooks(&hooks);

    /* Opportunistic PER_ADV yields/shifts behind BIS TX with RT_BIS_NATIVE_GUARD_HUS (900 hus). */
    bis3[1] = 110u;
    bis3[4] = 1500u;
    bis3[5] = 250u << 16;
    bis3[6] = 0xaaaau;
    bis3[8] = 0xbbbbu;
    per_adv[1] = 112u;
    per_adv[4] = 1250u;
    per_adv[5] = (200u << 16) | (1u << 14);
    assert(c3_rt_sched_insert((uintptr_t)bis3) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)per_adv) == 0u);
    /* BIS3 ends at 110*625 + 1500 + 900 = 71150 -> ceil(71150/625) = 114. */
    assert(per_adv[1] == 114u);

    /* Waiting PER_ADV overlapping an incoming BIS TX is displaced cleanly. */
    assert(c3_rt_sched_remove((uintptr_t)bis3, 0u) == 0u);
    bis3[1] = 115u;
    bis3[4] = 1250u;
    assert(c3_rt_sched_insert((uintptr_t)bis3) == 0u);
    assert(arb[3] == c3_rt_sched_test_track(per_adv));
    c3_rt_sched_test_arb_sw_isr();

    /* Push & retire BIS TX program through retained_mask, verifying clean empty state. */
    uint32_t d_tx[8] = {0x4444u, 115u, 0u, 1250u, 99u, 0u, 0u, 0u};
    io->now_coarse = 113u;
    c3_rt_sched_test_arb_start_isr();
    assert(c3_rt_sched_prog_push(d_tx));
    assert(c3_rt_sched_remove((uintptr_t)bis3, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(queue[258] == 0u && !c3_rt_sched_state()->fault);
    c3_rt_sched_set_bis_tx_hooks(NULL);
}

static void test_foreign_idle_callback(c3_rt_sched_test_io_t *io)
{
    uint32_t d_acl[8] = {0x1111u, 112u, 0u, 625u, 1u, 0u, 0u, 0u};
    uint32_t d_bis[8] = {0x2222u, 120u, 0u, 625u, 2u, 0u, 0u, 0u};
    uint32_t d_acl2[8] = {0x3333u, 114u, 0u, 625u, 3u, 0u, 0u, 0u};

    /* Foreign ACL prog_end when queue becomes empty and !ARB_CURR fires callback. */
    reset_hw(io);
    s_foreign_idle_calls = 0u;
    c3_rt_sched_set_foreign_idle_cb(on_foreign_idle_cb);
    acl[1] = 112u; acl[4] = 625u; acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    io->now_coarse = 110u;
    c3_rt_sched_test_arb_start_isr();
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(s_foreign_idle_calls == 1u);

    /* Foreign ACL prog_skip when queue becomes empty and !ARB_CURR fires callback. */
    reset_hw(io);
    s_foreign_idle_calls = 0u;
    c3_rt_sched_set_foreign_idle_cb(on_foreign_idle_cb);
    acl[1] = 112u; acl[4] = 625u; acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    io->now_coarse = 110u;
    c3_rt_sched_test_arb_start_isr();
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[0] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(s_foreign_idle_calls == 1u);

    /* BIS prog_end must NOT invoke on_foreign_idle. */
    reset_hw(io);
    s_foreign_idle_calls = 0u;
    c3_rt_sched_set_foreign_idle_cb(on_foreign_idle_cb);
    bis[1] = 120u; bis[4] = 625u; bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    io->now_coarse = 118u;
    c3_rt_sched_test_arb_start_isr();
    assert(c3_rt_sched_prog_push(d_bis));
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(s_foreign_idle_calls == 0u);

    /* Foreign ACL prog_end while another program remains queued (PROG_COUNT > 0) must NOT fire. */
    reset_hw(io);
    s_foreign_idle_calls = 0u;
    c3_rt_sched_set_foreign_idle_cb(on_foreign_idle_cb);
    acl[1] = 112u; acl[4] = 625u; acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    io->now_coarse = 110u;
    c3_rt_sched_test_arb_start_isr();
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_prog_push(d_acl2));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(queue[258] == 1u);
    assert(s_foreign_idle_calls == 0u);
}

static void test_conflict_equivalence(c3_rt_sched_test_io_t *io)
{
    reset_hw(io);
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
                    uint32_t ea[9] = {0}, eb[9] = {0};
                    ea[1] = (uint32_t)((starts[ia] / 625u) % wrap_c);
                    ea[2] = (uint32_t)(starts[ia] % 625u);
                    ea[4] = durs[da];
                    eb[1] = (uint32_t)((starts[ib] / 625u) % wrap_c);
                    eb[2] = (uint32_t)(starts[ib] % 625u);
                    eb[4] = durs[db];
                    c3_iso_sched_request_t ra = {.start_hus = starts[ia], .duration_hus = durs[da]};
                    c3_iso_sched_request_t rb = {.start_hus = starts[ib], .duration_hus = durs[db]};
                    c3_iso_native_relation_t expected = C3_ISO_REL_BEFORE;
                    assert(c3_iso_scheduler_native_conflict(&ra, &rb, &expected));
                    uint32_t got = c3_rt_sched_test_arb_conflict((uintptr_t)ea, (uintptr_t)eb);
                    assert(got == (uint32_t)expected);
                }
            }
        }
    }
}

static unsigned s_i154_hygiene_calls;
static bool i154_test_is_node(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb)
{
    return node == (uintptr_t)i154_elt && start_cb == 0x1541u && cancel_cb == 0x1542u;
}
static bool i154_test_verify_frame(uint32_t cb, uint32_t token)
{
    return cb == 0x1543u && token == 0x515400u;
}
static void i154_test_hygiene(void)
{
    ++s_i154_hygiene_calls;
}

static void test_i154_family_and_hygiene(c3_rt_sched_test_io_t *io)
{
    reset_hw(io);
    s_i154_hygiene_calls = 0u;
    c3_rt_i154_hooks_t hooks = {
        .is_node = i154_test_is_node,
        .verify_frame = i154_test_verify_frame,
        .prepared_program = NULL,
        .on_end_hygiene = i154_test_hygiene,
    };
    c3_rt_sched_set_i154_hooks(&hooks);

    /* Unrecognized node callback fails closed as C3_RT_UNKNOWN. */
    memset(i154_elt, 0, sizeof(i154_elt));
    i154_elt[1] = 120u;
    i154_elt[4] = 1250u;
    i154_elt[5] = 250u << 16;
    i154_elt[6] = 0x9999u;
    i154_elt[8] = 0x1542u;
    assert(c3_rt_sched_insert((uintptr_t)i154_elt) != 0u);

    /* Valid C3_RT_I154 node displaces overlapping opportunistic ADV. */
    adv[1] = 120u;
    adv[2] = 0u;
    adv[4] = 1250u;
    adv[5] = 100u << 16;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    i154_elt[6] = 0x1541u;
    assert(c3_rt_sched_insert((uintptr_t)i154_elt) == 0u);
    assert(arb[0] == c3_rt_sched_test_track(i154_elt));

    /* End ISR calls on_end_hygiene() unconditionally. */
    io->now_coarse = 118u;
    c3_rt_sched_test_arb_start_isr();
    uint32_t d_i154[8] = {0x1543u, 120u, 0u, 1250u, 0x515400u, 0u, 0u, 0u};
    assert(c3_rt_sched_prog_push(d_i154));
    assert(c3_rt_sched_remove((uintptr_t)i154_elt, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(s_i154_hygiene_calls == 1u && !c3_rt_sched_state()->fault);

    /* Skip ISR also calls on_end_hygiene() unconditionally. */
    i154_elt[1] = 130u;
    assert(c3_rt_sched_insert((uintptr_t)i154_elt) == 0u);
    io->now_coarse = 128u;
    c3_rt_sched_test_arb_start_isr();
    d_i154[1] = 130u;
    assert(c3_rt_sched_prog_push(d_i154));
    assert(c3_rt_sched_remove((uintptr_t)i154_elt, 1u) == 0u);
    em[4] = 6u << 3; /* slot 1 */
    c3_rt_sched_test_prog_skip_isr();
    assert(s_i154_hygiene_calls == 2u && !c3_rt_sched_state()->fault);

    /* Refuses overlapping ACL (no silent preemption). */
    acl[1] = 140u;
    acl[2] = 0u;
    acl[4] = 1250u;
    acl[5] = 200u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    i154_elt[1] = 140u;
    assert(c3_rt_sched_insert((uintptr_t)i154_elt) != 0u);

    c3_rt_sched_set_i154_hooks(NULL);
}

static void test_early_rearm_gap2_acl_coex(c3_rt_sched_test_io_t *io)
{
    c3_rt_sched_cutoff_t cut;
    const uint64_t anchor = 100u * 625u;
    const uint64_t now = anchor + 4000u;       /* t = 2.00 ms (early rearm) */
    const uint64_t bis_next = anchor + 20000u; /* t = 10.00 ms (N+1) */

    /* Positive case: Gap #2 ACL at t = 4.50 ms with 2000 hus dur leaves
     * 11000 hus >= max(2000, 2600) + 4200 -> wait instead of displacing ACL. */
    reset_hw(io);
    c3_rt_sched_set_acl_defer_max(8u);
    c3_rt_sched_set_acl_max_evt_slots(2u);
    acl[1] = 114u;
    acl[2] = 250u; /* anchor + 9000 hus = t = 4.50 ms */
    acl[4] = 2000u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now, false, 1400u, &cut));
    assert(cut.valid && cut.has_cutoff && cut.wait_is_acl);
    assert(cut.wait_dur_hus == 2000u && cut.wait_start_hus == anchor + 9000u);
    assert(c3_rt_sched_should_wait_gap_acl(now, bis_next, &cut));

    /* Let the Gap #2 ACL run cleanly; streak stays 0 and N+1 admits cleanly. */
    io->now_coarse = 113u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(acl));
    uint32_t d_acl[8] = {0u, 114u, 250u, 2000u, 7u};
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(c3_rt_sched_acl_skip_streak() == 0u);
    assert(c3_rt_sched_standalone_cutoff(anchor + 11500u, false, 1400u, &cut));
    assert(cut.valid && !cut.has_cutoff);
    bis[1] = 132u;
    bis[2] = 0u;
    bis[4] = 1900u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(c3_rt_sched_acl_skip_streak() == 0u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);

    /* Positive case: Gap #2 ACL at t = 6.25 ms (gap_to_bis = 7500 >= 6800). */
    reset_hw(io);
    c3_rt_sched_set_acl_max_evt_slots(2u);
    acl[1] = 120u;
    acl[2] = 0u; /* anchor + 12500 hus = t = 6.25 ms */
    acl[4] = 2000u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now, false, 1400u, &cut));
    assert(c3_rt_sched_should_wait_gap_acl(now, bis_next, &cut));
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    /* Negative case 1: ACL at t = 6.875 ms is too close to N+1 (6250 < 2600 + 4200 = 6800). */
    acl[1] = 122u;
    acl[2] = 0u; /* anchor + 13750 hus = t = 6.875 ms */
    acl[4] = 2000u;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now, false, 1400u, &cut));
    assert(!c3_rt_sched_should_wait_gap_acl(now, bis_next, &cut));
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    /* Negative case 2: wide ACL NODE_DUR = 7000 at t = 5.00 ms overlaps guard (10000 < 7000 + 4200). */
    acl[1] = 116u;
    acl[2] = 0u; /* anchor + 10000 hus = t = 5.00 ms */
    acl[4] = 7000u;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now, false, 1400u, &cut));
    assert(cut.wait_dur_hus == 7000u);
    assert(!c3_rt_sched_should_wait_gap_acl(now, bis_next, &cut));
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    /* Negative case 3: req_lead <= 6000 hus must not wait. */
    acl[1] = 125u;
    acl[2] = 375u; /* anchor + 16000 hus */
    acl[4] = 1000u;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(anchor + 14000u, false, 1400u, &cut));
    assert(!c3_rt_sched_should_wait_gap_acl(anchor + 14000u, bis_next, &cut));
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    /* Negative case 4: ACL after bis_next must not wait. */
    acl[1] = 138u;
    acl[2] = 250u; /* anchor + 24000 hus > bis_next */
    acl[4] = 2000u;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now, false, 1400u, &cut));
    assert(!c3_rt_sched_should_wait_gap_acl(now, bis_next, &cut));
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    /* Negative case 5: non-ACL rigid waiter must not trigger ACL gap wait. */
    sync_elt[1] = 114u;
    sync_elt[2] = 250u;
    sync_elt[4] = 2000u;
    sync_elt[5] = 240u << 16;
    assert(c3_rt_sched_insert((uintptr_t)sync_elt) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now, false, 1400u, &cut));
    assert(cut.valid && cut.has_cutoff && !cut.wait_is_acl);
    assert(!c3_rt_sched_should_wait_gap_acl(now, bis_next, &cut));
    assert(c3_rt_sched_remove((uintptr_t)sync_elt, 0u) == 0u);
}

static void test_f3_et_multi_prog_retained_duration(c3_rt_sched_test_io_t *io)
{
    /* FORMAT=3 upfront multi-CS ET batch: 1 arbiter node covers 6+1 ETs spanning
     * ~8800 hus. Trailing ETs (bis_programs != 0) must clamp retained[] duration
     * to max(desc[3], 1500u) instead of NODE_DUR(node), so an ACL placed cleanly
     * after the batch end is not falsely rejected by ET[6]'s retained window. */
    reset_hw(io);
    bis[1] = 100u;
    bis[2] = 0u;
    bis[4] = 8800u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);

    /* Push 7 upfront ETs spaced by 1348 hus (674 us) from coarse=100, fine=200. */
    for (unsigned i = 0u; i < 7u; ++i) {
        uint64_t sh = 100u * 625u + 200u + (uint64_t)i * 1348u;
        uint32_t d[8] = {0x1234u, (uint32_t)(sh / 625u), (uint32_t)(sh % 625u), 200u, 0x53f300u + i};
        assert(c3_rt_sched_prog_push(d));
    }
    assert(queue[258] == 7u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);

    /* Batch ends at ~100*625 + 200 + 6*1348 + 1500 = 72288 hus (~coarse 116).
     * An ACL at coarse 122 (76250 hus, >3900 hus after ET[6] end) MUST be
     * admitted; if ET[6] had inherited NODE_DUR=8800 hus it would have extended
     * to 79588 hus and falsely collided! */
    acl[1] = 122u;
    acl[2] = 0u;
    acl[4] = 2000u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(arb[0] == c3_rt_sched_test_track(acl));

    /* Pop all 7 ETs in order; fault must remain 0 and queue must empty cleanly. */
    for (unsigned i = 0u; i < 7u; ++i) {
        em[i * 4u] = 3u << 3;
        c3_rt_sched_test_prog_end_isr();
    }
    assert(queue[258] == 0u);
    assert(!c3_rt_sched_state()->fault);
}

int main(void)
{
    c3_rt_sched_test_io_t io = {
        .sch_arb_env = (uint8_t *)arb, .sch_prog_env = queue, .em_base = (uint8_t *)em,
        .prog_delay = 2, .now_coarse = 100, .family = family, .on_rom_push = publish
    };
    c3_rt_sched_test_bind(&io, NULL, NULL);
    acl[1] = scan[1] = adv[1] = 110;
    acl[4] = scan[4] = adv[4] = 1250;
    scan[5] = (240u << 16) | (1u << 14);
    adv[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)unknown) == 1);
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0);
    assert(c3_rt_sched_insert((uintptr_t)scan) == 0 && scan[1] == 112);
    assert(c3_rt_sched_insert((uintptr_t)adv) == 1);
    assert(c3_rt_sched_remove((uintptr_t)scan, 0) == 0);
    assert(c3_rt_sched_remove((uintptr_t)acl, 0) == 0);

    /* A higher native priority cannot evict an admitted hard reservation.
     * A hard arrival can reclaim a waiting opportunistic interval. */
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0);
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0);
    assert(arb[3] == (uint32_t)(uintptr_t)adv);
    c3_rt_sched_test_arb_sw_isr();
    assert(c3_rt_sched_remove((uintptr_t)acl, 0) == 0);
    arb[2] = c3_rt_sched_test_track(acl);
    uint32_t descriptor[8] = {0, 110, 0, 1250, 7};
    assert(c3_rt_sched_prog_push(descriptor));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1) == 0);
    acl[1] = 200; /* Producer reuses its node. Program timing is still retained. */
    assert(c3_rt_sched_insert((uintptr_t)adv) == 1);
    scan[1] = 110;
    assert(c3_rt_sched_insert((uintptr_t)scan) == 0 && scan[1] == 112);
    assert(c3_rt_sched_remove((uintptr_t)scan, 0) == 0);
    c3_rt_sched_test_prog_end_isr(); /* Hardware has not retired the slot. */
    assert(queue[258] == 1 && c3_rt_sched_insert((uintptr_t)adv) == 1);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(queue[258] == 0 && c3_rt_sched_insert((uintptr_t)adv) == 0);
    assert(!c3_rt_sched_state()->fault);
    /* An advertised RF window is clear, but its prepare timer fires before
     * BIS END. It must not replace the live BIS owner. */
    memset(arb, 0, sizeof arb);
    memset(prog, 0, sizeof prog);
    memset(em, 0, sizeof em);
    c3_rt_sched_test_bind(&io, NULL, NULL);
    bis[1] = 110;
    bis[4] = 625;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(descriptor));
    adv[1] = 125;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0);
    io.now_coarse = 123;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == (uint32_t)(uintptr_t)bis && arb[0] == (uint32_t)(uintptr_t)adv);
    assert(c3_rt_sched_remove((uintptr_t)bis, 1) == 0);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == (uint32_t)(uintptr_t)adv && !arb[0]);
#if C3_SCHED_AUDIT
    arb[0] = c3_rt_sched_test_track(adv);
    arb[1] = 0; /* A broken tail cannot be used to admit another node. */
    assert(c3_rt_sched_insert((uintptr_t)acl) == 1 && c3_rt_sched_state()->fault);
#endif

    /* Bounded 1-event ACL deferral in V3: initial state, single displacement,
     * consecutive skip block, non-ACL invariance, ACL-start reset, prio/active
     * protection, and incoming-ACL refusal streak tracking. */
    reset_hw(&io);
    acl[5] = 245u << 16;
    adv[5] = 245u << 16;
    sync_elt[5] = 245u << 16;
    assert(c3_rt_sched_acl_defer_allowed());
    assert(c3_rt_sched_node_is_deferrable_acl((uintptr_t)acl));
    assert(!c3_rt_sched_node_is_deferrable_acl((uintptr_t)adv));
    assert(!c3_rt_sched_node_is_deferrable_acl((uintptr_t)sync_elt));

    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(arb[3] == c3_rt_sched_test_track(acl));
    assert(c3_rt_sched_state()->acl_skip_streak == 1u);
    assert(!c3_rt_sched_acl_defer_allowed());
    assert(!c3_rt_sched_node_is_deferrable_acl((uintptr_t)acl));
    c3_rt_sched_test_arb_sw_isr();
    assert(!arb[3] && c3_rt_sched_state()->acl_skip_streak == 1u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);

    acl[1] = 120u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    bis2[1] = 120u;
    bis2[4] = 625u;
    bis2[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis2) == 1u);
    assert(arb[0] == c3_rt_sched_test_track(acl) && !arb[3]);

    adv[1] = 110u;
    adv[4] = 625u;
    adv[5] = 200u << 16;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    io.now_coarse = 108u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(adv));
    assert(c3_rt_sched_state()->acl_skip_streak == 1u);
    assert(c3_rt_sched_remove((uintptr_t)adv, 1u) == 0u);

    adv[1] = 113u;
    adv[4] = 625u;
    adv[5] = 200u << 16;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    bis[1] = 113u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    c3_rt_sched_test_arb_sw_isr();
    assert(c3_rt_sched_state()->acl_skip_streak == 1u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);

    io.now_coarse = 118u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(acl));
    assert(c3_rt_sched_state()->acl_skip_streak == 0u && c3_rt_sched_acl_defer_allowed());
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);

    reset_hw(&io);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 250u << 16;
    assert(!c3_rt_sched_node_is_deferrable_acl((uintptr_t)acl));
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u);
    assert(c3_rt_sched_remove((uintptr_t)acl, 0u) == 0u);

    acl[5] = 245u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u);
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);

    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 1u);
    assert(c3_rt_sched_state()->acl_skip_streak == 1u && !c3_rt_sched_acl_defer_allowed());
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);

    /* Non-BIS node with prio 250 must not defeat the BIS -> ADV (900 hus) or ADV -> BIS (2600 hus) guard. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    adv[1] = 112u; /* gap = 625 hus < 900 hus -> refused */
    adv[4] = 625u;
    adv[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)adv) == 1u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    arb[2] = c3_rt_sched_test_track(bis);
    uint32_t d_bis[8] = {0, 110u, 0, 625u, 8u};
    assert(c3_rt_sched_prog_push(d_bis));
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);
    bis[1] = 200u;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 1u);
    adv[1] = 116u;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(!c3_rt_sched_state()->fault);

    /* ADV with flexible shift must not splice into Gap #1 of c0_pair. */
    reset_hw(&io);
    adv[1] = 110u;
    adv[2] = 0u;
    adv[4] = 1800u;
    adv[5] = (200u << 16) | (1u << 14) | (4u << 4);
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    bis[1] = 110u;
    bis[2] = 0u;
    bis[4] = 2000u;
    bis[5] = 250u << 16;
    bis2[1] = 121u;
    bis2[2] = 313u;
    bis2[4] = 2000u;
    bis2[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis2) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    c3_rt_sched_test_arb_sw_isr();
    assert(!c3_rt_sched_state()->fault);
    assert(bis[0] == c3_rt_sched_test_track(bis2));
    assert(adv[1] > bis2[1]);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    assert(c3_rt_sched_remove((uintptr_t)bis2, 0u) == 0u);
    assert(c3_rt_sched_remove((uintptr_t)adv, 0u) == 0u);

    /* Reentrant insert from sw_isr cancel callback preserves unrelated canceled nodes. */
    reset_hw(&io);
    s_cancel_count = 0u;
    s_reenter_done = false;
    io.on_cb_cancel = on_cancel_reenter;
    adv[1] = 110u;
    adv[4] = 625u;
    adv[5] = 200u << 16;
    adv[8] = 0x1111u;
    aux[1] = 112u;
    aux[4] = 625u;
    aux[5] = 200u << 16;
    aux[8] = 0x2222u;
    scan[1] = 120u;
    scan[4] = 1250u;
    scan[5] = 240u << 16;
    scan[8] = 0x3333u;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)aux) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)scan) == 0u);
    bis[1] = 110u;
    bis[4] = 2500u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    assert(arb[3] == (uint32_t)(uintptr_t)adv);
    c3_rt_sched_test_arb_sw_isr();
    assert(s_reenter_done && s_cancel_count == 3u);
    assert(s_cancel_order[0] == (uintptr_t)adv);
    assert(s_cancel_order[1] == (uintptr_t)aux);
    assert(s_cancel_order[2] == (uintptr_t)scan);
    assert(!arb[3] && !arb[4] && arb[0] == (uint32_t)(uintptr_t)acl && !c3_rt_sched_state()->fault);

    /* restart_gap_search after wait-walk shift lands in a retained program, plus ASAP_LIMIT bound. */
    reset_hw(&io);
    adv[1] = 112u;
    adv[4] = 1250u;
    adv[5] = 245u << 16;
    arb[2] = c3_rt_sched_test_track(adv);
    uint32_t d_adv[8] = {0, 112u, 0, 1250u, 9u};
    assert(c3_rt_sched_prog_push(d_adv));
    assert(c3_rt_sched_remove((uintptr_t)adv, 1u) == 0u);
    sync_elt[1] = 110u;
    sync_elt[4] = 1250u;
    sync_elt[5] = 242u << 16;
    assert(c3_rt_sched_insert((uintptr_t)sync_elt) == 0u);
    scan[1] = 110u;
    scan[4] = 1250u;
    scan[5] = (uint32_t)((240u << 16) | (1u << 14));
    assert(c3_rt_sched_insert((uintptr_t)scan) == 0u && scan[1] == 114u);
    aux[1] = 110u;
    aux[3] = 113u; /* NODE_LATEST expired once shifted past retained adv at 114. */
    aux[4] = 1250u;
    aux[5] = (uint32_t)((240u << 16) | (2u << 14));
    assert(c3_rt_sched_insert((uintptr_t)aux) == 1u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(!c3_rt_sched_state()->fault);

    /* Sparse skip of slot 1 followed by slot 0 must skip the invalid hole to slot 2. */
    reset_hw(&io);
    for (unsigned s = 0u; s < 3u; ++s) {
        acl[1] = 110u + 5u * s;
        acl[4] = 625u;
        acl[5] = 245u << 16;
        arb[2] = c3_rt_sched_test_track(acl);
        uint32_t ds[8] = {0, acl[1], 0, 625u, 10u + s};
        assert(c3_rt_sched_prog_push(ds));
    }
    assert(queue[256] == 0u && queue[257] == 3u && queue[258] == 3u);
    em[1u * 4u] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(queue[256] == 0u && queue[258] == 2u && queue[1u * 16u + 12u] == 0u);
    em[0u * 4u] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(queue[256] == 2u && queue[258] == 1u && !c3_rt_sched_state()->fault);
    em[2u * 4u] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(queue[256] == 3u && queue[257] == 3u && queue[258] == 0u && !c3_rt_sched_state()->fault);

    /* A PREP_LATE head cancels immediately even while bis_programs is active. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(d_bis));
    adv[1] = 116u;
    adv[4] = 625u;
    adv[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    io.now_coarse = 116u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == (uint32_t)(uintptr_t)bis && arb[0] == 0u && arb[3] == (uint32_t)(uintptr_t)adv);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);

    /* AUX shifts around ACL, SYNC inserts, and arb_init clears retained/bis state. */
    acl[1] = 130u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    aux[1] = 130u;
    aux[4] = 625u;
    aux[5] = (uint32_t)((240u << 16) | (1u << 14));
    assert(c3_rt_sched_insert((uintptr_t)aux) == 0u && aux[1] == 131u);
    sync_elt[1] = 135u;
    sync_elt[4] = 625u;
    sync_elt[5] = 242u << 16;
    assert(c3_rt_sched_insert((uintptr_t)sync_elt) == 0u);
    /* BIS-to-BIS follow-on (recovery/ISR chain) dispatches to started() while
     * our BIS program is active, whereas foreign programs still hold BIS in wait. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(d_bis));
    bis2[1] = 114u;
    bis2[4] = 625u;
    bis2[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis2) == 0u);
    io.now_coarse = 112u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(bis2) && !arb[0] && !arb[3] &&
           !c3_rt_sched_state()->fault);
    assert(c3_rt_sched_remove((uintptr_t)bis2, 1u) == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(!c3_rt_sched_state()->fault);

    /* 3-copy BIS overrun: do not overwrite a held deferred BIS node in ARB_CURR. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(d_bis));
    bis2[1] = 114u;
    bis2[4] = 625u;
    bis2[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis2) == 0u);
    bis3[1] = 118u;
    bis3[4] = 625u;
    bis3[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis3) == 0u);
    io.now_coarse = 112u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(bis2) &&
           arb[0] == c3_rt_sched_test_track(bis3) &&
           !arb[3] && !c3_rt_sched_state()->fault);
    io.now_coarse = 116u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(bis2) &&
           arb[0] == c3_rt_sched_test_track(bis3) &&
           !arb[3] && !c3_rt_sched_state()->fault);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(c3_rt_sched_remove((uintptr_t)bis2, 1u) == 0u);
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(bis3) && !arb[0] &&
           !c3_rt_sched_state()->fault);
    assert(c3_rt_sched_remove((uintptr_t)bis3, 1u) == 0u);

    reset_hw(&io);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    uint32_t d_acl[8] = {0, 110u, 0, 625u, 7u};
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    bis[1] = 116u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    io.now_coarse = 114u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[0] == c3_rt_sched_test_track(bis) && !arb[2] && !arb[3] &&
           !c3_rt_sched_state()->fault);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(bis) && !arb[0] && !c3_rt_sched_state()->fault);

    /* Dynamic ACL defer cap (interval-aware clamp and bounded consecutive skips). */
    reset_hw(&io);
    c3_rt_sched_set_acl_defer_max(0u);
    assert(c3_rt_sched_state()->acl_defer_max == 1u);
    c3_rt_sched_set_acl_defer_max(20u);
    assert(c3_rt_sched_state()->acl_defer_max == 8u);
    c3_rt_sched_set_acl_defer_max(3u);
    assert(c3_rt_sched_state()->acl_defer_max == 3u);

    for (unsigned s = 1u; s <= 3u; ++s) {
        acl[1] = 110u + 10u * s;
        acl[4] = 625u;
        acl[5] = 245u << 16;
        assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
        bis[1] = 110u + 10u * s;
        bis[4] = 625u;
        bis[5] = 250u << 16;
        assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
        assert(c3_rt_sched_state()->acl_skip_streak == s);
        c3_rt_sched_test_arb_sw_isr();
        assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    }
    assert(!c3_rt_sched_acl_defer_allowed());
    acl[1] = 150u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    bis[1] = 150u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u);
    assert(!c3_rt_sched_node_is_deferrable_acl((uintptr_t)acl));

    io.now_coarse = 148u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(acl));
    assert(c3_rt_sched_state()->acl_skip_streak == 0u && c3_rt_sched_acl_defer_allowed());
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);

    acl[5] = 250u << 16;
    assert(!c3_rt_sched_node_is_deferrable_acl((uintptr_t)acl));
    c3_rt_sched_set_acl_defer_max(1u);
    assert(c3_rt_sched_state()->acl_defer_max == 1u);

    c3_rt_sched_test_arb_init(0u);
    assert(!arb[0] && !arb[2] && !arb[3] && !c3_rt_sched_state()->fault);

    /* Handoff 1 test 1: wait-list ordering with active curr (must not goto splice). */
    reset_hw(&io);
    sync_elt[1] = 130u;
    sync_elt[4] = 625u;
    sync_elt[5] = 240u << 16;
    arb[2] = c3_rt_sched_test_track(sync_elt);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    bis2[1] = 115u;
    bis2[4] = 625u;
    bis2[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(c3_rt_sched_insert((uintptr_t)bis2) == 0u);
    assert(arb[0] == c3_rt_sched_test_track(bis));
    assert(bis[0] == c3_rt_sched_test_track(bis2));
    assert(bis2[0] == 0u);
    bis3[1] = 112u;
    bis3[4] = 2500u;
    bis3[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis3) == 1u);
    assert(arb[0] == c3_rt_sched_test_track(bis));
    assert(bis[0] == c3_rt_sched_test_track(bis2));
    assert(!c3_rt_sched_state()->fault);

    /* Handoff 1 test 2: re-insertion inside rt_prog_end_isr & rt_prog_skip_isr
     * callback ignores the finishing slot (finishing_mask excluded from blocker). */
    reset_hw(&io);
    io.on_prog_cbk = on_prog_reinsert_acl;
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    uint32_t d_fin[8] = {0x1234u, 110u, 0u, 625u, 21u};
    assert(c3_rt_sched_prog_push(d_fin));
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    s_reinsert_on_prog = true;
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(s_reinsert_calls == 1u && s_reinsert_rc == 0u);
    assert(c3_rt_sched_state()->acl_skip_streak == 0u);
    assert(arb[0] == c3_rt_sched_test_track(acl) && !c3_rt_sched_state()->fault);

    reset_hw(&io);
    io.on_prog_cbk = on_prog_reinsert_acl;
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(d_fin));
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    s_reinsert_on_prog = true;
    em[0] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(s_reinsert_calls == 1u && s_reinsert_rc == 0u);
    assert(c3_rt_sched_state()->acl_skip_streak == 0u);
    assert(arb[0] == c3_rt_sched_test_track(acl) && !c3_rt_sched_state()->fault);

    /* Handoff 1 test 3: barrier release immediately dispatches held head without
     * waiting for a 200 us fallback timer, and held timer targets PREP_LATE. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(d_bis));
    assert(c3_rt_sched_remove((uintptr_t)bis, 1u) == 0u);
    adv[1] = 116u;
    adv[4] = 625u;
    adv[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    io.now_coarse = 114u;
    io.now_fine = 0u;
    c3_rt_sched_test_arb_start_isr();
    /* Held by bis_programs: timer armed at PREP_LATE (116 - 2 + 1 = 115), not 114,400. */
    assert(arb[0] == c3_rt_sched_test_track(adv) && !arb[2]);
    assert(io.timer_coarse == 115u && io.timer_fine == 0u);
    em[0] = 3u << 3;
    c3_rt_sched_test_prog_end_isr();
    assert(arb[2] == c3_rt_sched_test_track(adv) && !arb[0] && !c3_rt_sched_state()->fault);

    reset_hw(&io);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    arb[2] = c3_rt_sched_test_track(acl);
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    bis[1] = 116u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    io.now_coarse = 114u;
    io.now_fine = 0u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[0] == c3_rt_sched_test_track(bis) && !arb[2]);
    assert(io.timer_coarse == 115u && io.timer_fine == 0u);
    em[0] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(arb[2] == c3_rt_sched_test_track(bis) && !arb[0] && !c3_rt_sched_state()->fault);

    /* Handoff 1 test 4: ACL hardware skip increments acl_skip_streak and blocks
     * subsequent BIS deferral when acl_defer_max is reached. */
    reset_hw(&io);
    c3_rt_sched_set_acl_defer_max(1u);
    acl[1] = 110u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    io.now_coarse = 108u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[2] == c3_rt_sched_test_track(acl) && c3_rt_sched_state()->acl_skip_streak == 0u);
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    em[0] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(c3_rt_sched_state()->acl_skip_streak == 1u);
    assert(!c3_rt_sched_acl_defer_allowed());
    acl[1] = 120u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    bis[1] = 120u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u);
    assert(!c3_rt_sched_state()->fault);

    /* Handoff 1 test 5: reject invalid NODE_FINE >= 625 and isolate bis_prog_node
     * across consecutive c3_rt_sched_test_bind() calls. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[2] = 625u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 1u && !c3_rt_sched_state()->fault);
    bis[2] = 0u;
    arb[2] = c3_rt_sched_test_track(bis);
    assert(c3_rt_sched_prog_push(d_bis));
    /* Reset without ending BIS program; stale bis_prog_node must not leak. */
    reset_hw(&io);
    bis2[1] = 110u;
    bis2[4] = 625u;
    bis2[5] = 250u << 16;
    arb[2] = c3_rt_sched_test_track(bis2);
    assert(c3_rt_sched_prog_push(d_bis));
    assert(c3_rt_sched_remove((uintptr_t)bis2, 1u) == 0u);
    arb[2] = c3_rt_sched_test_track(bis); /* Old node address must NOT match bis_prog_node. */
    bis3[1] = 114u;
    bis3[4] = 625u;
    bis3[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis3) == 0u);
    io.now_coarse = 112u;
    c3_rt_sched_test_arb_start_isr();
    assert(arb[0] == c3_rt_sched_test_track(bis3) && arb[2] == c3_rt_sched_test_track(bis));
    assert(!c3_rt_sched_state()->fault);

    /* Handoff 2 test: shared c3_rt_sched_standalone_cutoff() helper. */
    reset_hw(&io);
    c3_rt_sched_cutoff_t cut;
    uint64_t now_hus = 100u * 625u;
    /* Empty wait queue -> valid, no cutoff. */
    assert(c3_rt_sched_standalone_cutoff(now_hus, false, 1400u, &cut));
    assert(cut.valid && !cut.has_cutoff && !cut.adv_overlap);
    /* Flexible ADV within 22000 hus is skipped with adv_overlap=true. */
    adv[1] = 115u;
    adv[2] = 0u;
    adv[4] = 1250u;
    adv[5] = (200u << 16) | (1u << 14);
    assert(c3_rt_sched_insert((uintptr_t)adv) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now_hus, false, 1400u, &cut));
    assert(cut.valid && !cut.has_cutoff && cut.adv_overlap);
    /* Close ADV (<2600 hus) becomes a rigid cutoff (invalid when guard > lead). */
    assert(!c3_rt_sched_standalone_cutoff(112u * 625u, false, 1400u, &cut));
    assert(!cut.valid);
    assert(c3_rt_sched_remove((uintptr_t)adv, 0u) == 0u);
    /* Deferrable ACL: rigid without allow_acl_defer, skipped with allow_acl_defer. */
    c3_rt_sched_set_acl_defer_max(1u);
    acl[1] = 112u;
    acl[2] = 0u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(now_hus, false, 1400u, &cut));
    assert(cut.valid && cut.has_cutoff && !cut.acl_deferred);
    assert(c3_rt_sched_standalone_cutoff(now_hus, true, 1400u, &cut));
    assert(cut.valid && !cut.has_cutoff && cut.acl_deferred);
    /* Non-deferrable ACL once acl_skip_streak == acl_defer_max. */
    bis[1] = 125u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    assert(c3_rt_sched_insert((uintptr_t)bis) == 0u);
    assert(c3_rt_sched_remove((uintptr_t)bis, 0u) == 0u);
    /* Trigger skip streak via hardware skip of ACL. */
    io.now_coarse = 110u;
    c3_rt_sched_test_arb_start_isr();
    assert(c3_rt_sched_prog_push(d_acl));
    assert(c3_rt_sched_remove((uintptr_t)acl, 1u) == 0u);
    /* Active non-BIS retained slot blocks cutoff until finishing_mask excludes it. */
    assert(!c3_rt_sched_standalone_cutoff(110u * 625u, true, 1400u, &cut) && !cut.valid);
    em[0] = 6u << 3;
    c3_rt_sched_test_prog_skip_isr();
    assert(c3_rt_sched_state()->acl_skip_streak == 1u);
    assert(c3_rt_sched_standalone_cutoff(110u * 625u, true, 1400u, &cut) && cut.valid);
    acl[1] = 130u;
    acl[2] = 0u;
    acl[4] = 625u;
    acl[5] = 245u << 16;
    assert(c3_rt_sched_insert((uintptr_t)acl) == 0u);
    assert(c3_rt_sched_standalone_cutoff(118u * 625u, true, 1400u, &cut));
    assert(cut.valid && cut.has_cutoff && cut.acl_nondef_blocked && !cut.acl_deferred);

    test_per_adv_and_bis_tx(&io);
    test_i154_family_and_hygiene(&io);
    test_foreign_idle_callback(&io);
    test_acl_coex_guards_maxevt_and_drop_diag(&io);
    test_early_rearm_gap2_acl_coex(&io);
    test_f3_et_multi_prog_retained_duration(&io);
    test_conflict_equivalence(&io);
    puts("rt_sched_v3: PASS");
}
