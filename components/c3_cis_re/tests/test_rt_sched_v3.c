#include "c3_rt_sched.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Native prefix fields used by the flat arbiter, with naturally aligned storage. */
static uint32_t acl[9], bis[9], bis2[9], bis3[9], scan[9], adv[9], aux[9], sync_elt[9], unknown[9];
static uint32_t arb[5], prog[65], em[64];
static uint8_t *const queue = (uint8_t *)prog;
static c3_rt_family_t family(uintptr_t node)
{
    if (node == (uintptr_t)bis || node == (uintptr_t)bis2 || node == (uintptr_t)bis3) return C3_RT_BIS;
    if (node == (uintptr_t)acl) return C3_RT_ACL;
    if (node == (uintptr_t)scan) return C3_RT_SCAN;
    if (node == (uintptr_t)adv) return C3_RT_ADV;
    if (node == (uintptr_t)aux) return C3_RT_AUX;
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

static void reset_hw(c3_rt_sched_test_io_t *io)
{
    memset(arb, 0, sizeof arb);
    memset(prog, 0, sizeof prog);
    memset(em, 0, sizeof em);
    memset(acl, 0, sizeof acl);
    memset(bis, 0, sizeof bis);
    memset(bis2, 0, sizeof bis2);
    memset(bis3, 0, sizeof bis3);
    memset(scan, 0, sizeof scan);
    memset(adv, 0, sizeof adv);
    memset(aux, 0, sizeof aux);
    memset(sync_elt, 0, sizeof sync_elt);
    io->now_coarse = 100u;
    io->now_fine = 0u;
    io->on_cb_cancel = NULL;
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

    /* Non-BIS node with prio 250 must not defeat the 2600 HUS BIS guard. */
    reset_hw(&io);
    bis[1] = 110u;
    bis[4] = 625u;
    bis[5] = 250u << 16;
    adv[1] = 113u;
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
    puts("rt_sched_v3: PASS");
}
