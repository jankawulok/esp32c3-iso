#include "c3_acl_epoch.h"
#include "c3_acl_protection.h"
#include "c3_bis_isr_rearm.h"
#include "c3_rmt_copy_recovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_recovery_build(void)
{
    const uint64_t wrap = C3_BT_CLOCK_WRAP_HUS;
    uint64_t anchor = wrap - 1000u;

    c3_bis_plan_t plan = {
        .anchor_hus = anchor,
        .payload_count = 777u,
        .access_address = 0x12345678u,
        .crc_init = 0xABCDEFu,
        .event_counter = 10u,
        .bis_index = 1u,
        .count = 3u,
        .channel = {4u, 17u, 29u},
        .start_hus = {
            anchor,
            (anchor + 2396u) % wrap,
            (anchor + 4792u) % wrap,
        },
    };

    c3_rmt_copy_recovery_plan_t rec;
    assert(c3_rmt_copy_recovery_build(&plan, 0u, 1600u, 650u, &rec));
    assert(rec.valid);
    assert(rec.copy_count == 3u);
    assert(rec.rmt_prog.count == 3u);
    assert(rec.rmt_prog.loop_count == 1u);
    assert(rec.rmt_prog.hops[0].tag == (C3_RMT_REC_TAG_DEADLINE_BASE | 0u));
    assert(rec.rmt_prog.hops[0].delay_us == 2250u);
    assert(rec.rmt_prog.hops[1].tag == (C3_RMT_REC_TAG_DEADLINE_BASE | 1u));
    assert(rec.rmt_prog.hops[1].delay_us == 1198u);
    assert(rec.rmt_prog.hops[2].tag == (C3_RMT_REC_TAG_DEADLINE_BASE | 2u));
    assert(rec.rmt_prog.hops[2].delay_us == 1198u);
    assert(rec.safety_timeout_us == 1600u + 2396u + 650u + 400u);
    assert(rec.channels[0] == 4u && rec.channels[1] == 17u && rec.channels[2] == 29u);

    /* 2-copy plan starting from copy 1 */
    assert(c3_rmt_copy_recovery_build(&plan, 1u, 1500u, 650u, &rec));
    assert(rec.copy_count == 2u && rec.rmt_prog.count == 2u);
    assert(rec.copy_indices[0] == 1u && rec.copy_indices[1] == 2u);

    /* 1-copy plan starting from copy 2 */
    assert(c3_rmt_copy_recovery_build(&plan, 2u, 1500u, 650u, &rec));
    assert(rec.copy_count == 1u && rec.rmt_prog.count == 1u);

    /* Negative bounds */
    assert(!c3_rmt_copy_recovery_build(NULL, 0u, 1500u, 650u, &rec));
    assert(!c3_rmt_copy_recovery_build(&plan, 3u, 1500u, 650u, &rec));
    assert(!c3_rmt_copy_recovery_build(&plan, 0u, 1500u, 199u, &rec));

    c3_bis_plan_t tight = plan;
    tight.start_hus[1] = (anchor + 800u) % wrap; /* 400 us < 500 us min hop */
    assert(!c3_rmt_copy_recovery_build(&tight, 0u, 1500u, 650u, &rec));
}

static void test_recovery_state_machine_paths(void)
{
    c3_bis_plan_t plan = {
        .bis_index = 1u,
        .count = 3u,
        .channel = {2u, 15u, 28u},
        .start_hus = {10000u, 12396u, 14792u},
    };
    c3_rmt_copy_recovery_plan_t rec;
    assert(c3_rmt_copy_recovery_build(&plan, 0u, 1500u, 650u, &rec));

    c3_rmt_copy_recovery_state_t st;
    memset(&st, 0, sizeof(st));

    /* Path A: Copy 1 good -> early cancel -> Copy 2/3 skip */
    c3_rmt_rec_begin(&st, &rec);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, true) == C3_RMT_REC_ACT_STOP_AND_DONE);
    uint8_t next = 99u, from_em = 99u;
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(!st.active && st.recovered && st.finished);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 1u, true) == C3_RMT_REC_ACT_SKIP_RF);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 2u, true) == C3_RMT_REC_ACT_SKIP_RF);
    c3_rmt_rec_note_canceled(&st, 2u);
    assert(st.copy1_good == 1u && st.early_cancels == 1u && st.skips_after_win == 4u);

    /* Path B: Copy 1 miss -> RMT deadline -> Copy 2 recovers -> Copy 3 skips */
    c3_rmt_rec_begin(&st, &rec);
    assert(c3_rmt_rec_on_hop(&st, &rec, C3_RMT_REC_TAG_DEADLINE_BASE | 0u) == C3_RMT_REC_ACT_ABORT_RX);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    assert(next == 1u && from_em == 0u);
    c3_rmt_rec_note_em_armed(&st, 1u);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 1u, true) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, true) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 2u, true) == C3_RMT_REC_ACT_SKIP_RF);
    assert(st.copy2_recovered == 1u && st.deadlines_fired == 1u && st.rearms_applied == 1u);

    /* Path C: Copy 1 & 2 miss -> Copy 3 recovers */
    c3_rmt_rec_begin(&st, &rec);
    assert(c3_rmt_rec_on_hop(&st, &rec, C3_RMT_REC_TAG_DEADLINE_BASE | 0u) == C3_RMT_REC_ACT_ABORT_RX);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    assert(next == 1u && from_em == 0u);
    c3_rmt_rec_note_em_armed(&st, 1u);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 1u, true) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_hop(&st, &rec, C3_RMT_REC_TAG_DEADLINE_BASE | 1u) == C3_RMT_REC_ACT_ABORT_RX);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    assert(next == 2u && from_em == 1u);
    c3_rmt_rec_note_em_armed(&st, 2u);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 2u, true) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, true) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(st.copy3_recovered == 1u && st.last_em_idx == 2u);

    /* Path D: All 3 miss */
    c3_rmt_rec_begin(&st, &rec);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    c3_rmt_rec_note_em_armed(&st, 1u);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 1u, true) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    c3_rmt_rec_note_em_armed(&st, 2u);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 2u, true) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(st.all_missed == 1u && st.finished && !st.active);

    /* Path E: Copy 2 skipped late -> Copy 3 still runs cleanly; stale hop ignored */
    c3_rmt_rec_begin(&st, &rec);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    c3_rmt_rec_note_em_armed(&st, 1u);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 1u, false) == C3_RMT_REC_ACT_SKIP_RF);
    /* Stale hop for copy 1 is ignored because active_idx advanced to 2 */
    assert(c3_rmt_rec_on_hop(&st, &rec, C3_RMT_REC_TAG_DEADLINE_BASE | 1u) == C3_RMT_REC_ACT_NONE);
    assert(c3_rmt_rec_on_slot_start(&st, &rec, 2u, true) == C3_RMT_REC_ACT_NONE);
    assert(st.last_em_idx == 1u);
    assert(c3_rmt_rec_on_hop(&st, &rec, C3_RMT_REC_TAG_DEADLINE_BASE | 2u) == C3_RMT_REC_ACT_ABORT_RX);
    assert(c3_rmt_rec_on_copy_eof(&st, &rec, false) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(c3_rmt_rec_on_copy_retired(&st, &rec, &next, &from_em) == C3_RMT_REC_ACT_STOP_AND_DONE);
    assert(st.skips_late == 1u && st.all_missed == 2u);
}

static void test_multistep_em_rearm(void)
{
    uint16_t rec[45], exp[45], saved[45], rx_reset[3] = {0x1111u, 0x2222u, 0x3333u};
    for (unsigned i = 0u; i < 45u; ++i) {
        rec[i] = exp[i] = saved[i] = (uint16_t)(0x100u + i);
    }
    rec[1] = exp[1] = 0x55AAu;
    rec[6] = exp[6] = 0x3456u;
    rec[7] = exp[7] = 0x1234u;
    rec[8] = exp[8] = 0xDEF0u;
    rec[9] = exp[9] = 0x42BCu;
    rec[11] = exp[11] = (uint16_t)(0x0400u | 5u);
    rec[43] = exp[43] = saved[43] = 0x0000u;

    uint16_t virt0[45], virt1[45], virt2[45];
    memcpy(virt0, exp, sizeof(virt0));
    memcpy(virt1, exp, sizeof(virt1));
    virt1[11] = (uint16_t)((virt1[11] & ~63u) | 18u);
    memcpy(virt2, exp, sizeof(virt2));
    virt2[11] = (uint16_t)((virt2[11] & ~63u) | 31u);

    c3_bis_isr_rearm_t s01, s12, s02, chain2;
    assert(c3_bis_isr_rearm_prepare((uintptr_t)rec, virt0, saved, rx_reset, 0x12343456u, 0xBCDEF0u, 18u, &s01));
    assert(c3_bis_isr_rearm_prepare((uintptr_t)rec, virt1, saved, rx_reset, 0x12343456u, 0xBCDEF0u, 31u, &s12));
    assert(c3_bis_isr_rearm_prepare((uintptr_t)rec, virt0, saved, rx_reset, 0x12343456u, 0xBCDEF0u, 31u, &s02));
    assert(c3_bis_isr_rearm_prepare((uintptr_t)rec, virt2, saved, rx_reset, 0xAABBCCDDu, 0x112233u, 9u, &chain2));

    assert(c3_bis_isr_rearm_apply(&s01, rec, exp));
    assert((rec[11] & 63u) == 18u);
    assert(c3_bis_isr_rearm_apply(&s12, rec, exp));
    assert((rec[11] & 63u) == 31u);
    assert(c3_bis_isr_rearm_apply(&chain2, rec, exp));
    assert((rec[11] & 63u) == 9u && rec[6] == 0xCCDDu && rec[7] == 0xAABBu);
    (void)s02;
}

static void test_acl_protection_three_copy(void)
{
    c3_iso_scheduler_t s = {0};
    c3_iso_sched_request_t req[4] = {
        {.start_hus = 66000u, .duration_hus = 1900u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 99u},
        {.start_hus = 68396u, .duration_hus = 1900u, .token = 2u, .bis = 1u, .copy = 1u, .payload_count = 99u},
        {.start_hus = 70792u, .duration_hus = 1900u, .token = 3u, .bis = 1u, .copy = 2u, .payload_count = 99u},
        {.start_hus = 73188u, .duration_hus = 3000u, .token = 4u, .bis = 2u, .copy = 0u, .payload_count = 99u},
    };
    uint8_t first = 99u, omitted = 99u;
    assert(c3_iso_scheduler_load(&s, 1u, req, 3u, NULL, 0u, 62500u, 3075u));
    assert(c3_acl_protection_selection(&s, 1u, &first, &omitted));
    assert(first == 0u && omitted == 0u);

    assert(c3_iso_scheduler_load(&s, 2u, req, 4u, NULL, 0u, 62500u, 3075u));
    assert(c3_acl_protection_selection(&s, 2u, &first, &omitted));
    assert(first == 0u && omitted == 0u);
    s.entries[3].request.duration_hus = 1900u;
    assert(c3_acl_protection_selection(&s, 2u, &first, &omitted));
    s.entries[3].request.duration_hus = 3000u;

    /* 6-node dual-3-copy stereo batch */
    c3_iso_sched_request_t req6[6] = {
        {.start_hus = 66000u, .duration_hus = 1900u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 99u},
        {.start_hus = 68396u, .duration_hus = 1900u, .token = 2u, .bis = 1u, .copy = 1u, .payload_count = 99u},
        {.start_hus = 70792u, .duration_hus = 1900u, .token = 3u, .bis = 1u, .copy = 2u, .payload_count = 99u},
        {.start_hus = 73188u, .duration_hus = 1900u, .token = 4u, .bis = 2u, .copy = 0u, .payload_count = 99u},
        {.start_hus = 75584u, .duration_hus = 1900u, .token = 5u, .bis = 2u, .copy = 1u, .payload_count = 99u},
        {.start_hus = 77980u, .duration_hus = 1900u, .token = 6u, .bis = 2u, .copy = 2u, .payload_count = 99u},
    };
    c3_iso_scheduler_t s6 = {0};
    assert(c3_iso_scheduler_load(&s6, 1u, req6, 6u, NULL, 0u, 62500u, 3075u));
    assert(c3_acl_protection_selection(&s6, 1u, &first, &omitted));
    assert(first == 0u && omitted == 0u);
    s6.entries[4].request.duration_hus = 3000u;
    assert(!c3_acl_protection_selection(&s6, 1u, &first, &omitted));
    s6.entries[4].request.duration_hus = 1900u;
    s6.entries[5].request.bis = 1u;
    assert(!c3_acl_protection_selection(&s6, 1u, &first, &omitted));
    s6.entries[5].request.bis = 2u;
    s6.entries[4].request.payload_count = 100u;
    assert(!c3_acl_protection_selection(&s6, 1u, &first, &omitted));
    s6.entries[4].request.payload_count = 99u;
    s6.entries[5].request.start_hus = s6.entries[4].request.start_hus + 1000u;
    assert(!c3_acl_protection_selection(&s6, 1u, &first, &omitted));

    /* 6-node horizon: anchor_lead=10000 HUS places out[5] end at now+23880 HUS (> 23075 HUS) */
    const uint64_t now = 62500u;
    const uint64_t a0 = now + 10000u;
    c3_iso_sched_request_t req6_h[6] = {
        {.start_hus = a0,          .duration_hus = 1900u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 99u},
        {.start_hus = a0 + 2396u,  .duration_hus = 1900u, .token = 2u, .bis = 1u, .copy = 1u, .payload_count = 99u},
        {.start_hus = a0 + 4792u,  .duration_hus = 1900u, .token = 3u, .bis = 1u, .copy = 2u, .payload_count = 99u},
        {.start_hus = a0 + 7188u,  .duration_hus = 1900u, .token = 4u, .bis = 2u, .copy = 0u, .payload_count = 99u},
        {.start_hus = a0 + 9584u,  .duration_hus = 1900u, .token = 5u, .bis = 2u, .copy = 1u, .payload_count = 99u},
        {.start_hus = a0 + 11980u, .duration_hus = 1900u, .token = 6u, .bis = 2u, .copy = 2u, .payload_count = 99u},
    };
    c3_iso_scheduler_t s6_h = {0};
    assert(c3_iso_scheduler_load(&s6_h, 1u, req6_h, 6u, NULL, 0u, now, 3075u));
    c3_acl_timing_snapshot_t snap_a = {
        .captured_coarse = 100u, .captured_fine = 0u,
        .scheduled_coarse = 140u, .scheduled_fine = 0u, .duration_hus = 2000u,
        .start_callback = 1u, .cancel_callback = 2u, .frame_callback = 3u,
    };
    snap_a.identity = (c3_coex_identity_t){
        .count = 5u, .flags = 7u, .manager = 0x1000u,
        .link_env = 0x2000u, .record = 0x3000u, .link_mask = 2u, .link_id = 1u, .record_id = 0x801u,
        .arbiter_pending = 0x2000u,
    };
    snap_a.identity.states[1] = 9u;
    assert(c3_acl_epoch_current(&snap_a.lifecycle_epoch));
    c3_acl_timing_snapshot_t snap_b = snap_a;
    assert(c3_acl_protection_check_before_anchor(&s6_h, 1u, &snap_a, &snap_b, 1u, now, 2000u, 500u, 500u, 3075u) == C3_ACL_ADMIT_OK);
    snap_a.scheduled_coarse = snap_b.scheduled_coarse = 132u; /* now + 20000 HUS: ACL overlap still wins */
    assert(c3_acl_protection_check_before_anchor(&s6_h, 1u, &snap_a, &snap_b, 1u, now, 2000u, 500u, 500u, 3075u) == C3_ACL_ADMIT_OVERLAP);

    /* Reject bad duration or copy order */
    s.entries[1].request.duration_hus = 3000u;
    assert(!c3_acl_protection_selection(&s, 2u, &first, &omitted));
    s.entries[1].request.duration_hus = 1900u;
    s.entries[3].request.payload_count = 100u;
    assert(!c3_acl_protection_selection(&s, 2u, &first, &omitted));

    /* Interleaved 6-node (3+3) and 4-node (2+2) stereo batches */
    const uint64_t ilv_a0 = now + 4000u;
    /* bis_spacing = 1500 us (3000 hus), sub_interval = 3300 us (6600 hus) */
    c3_iso_sched_request_t ilv6[6] = {
        {.start_hus = ilv_a0,          .duration_hus = 1900u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 3000u,  .duration_hus = 1900u, .token = 2u, .bis = 2u, .copy = 0u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 6600u,  .duration_hus = 1900u, .token = 3u, .bis = 1u, .copy = 1u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 9600u,  .duration_hus = 1900u, .token = 4u, .bis = 2u, .copy = 1u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 13200u, .duration_hus = 1900u, .token = 5u, .bis = 1u, .copy = 2u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 16200u, .duration_hus = 1900u, .token = 6u, .bis = 2u, .copy = 2u, .payload_count = 123u},
    };
    c3_iso_scheduler_t sil6 = {0};
    assert(c3_iso_scheduler_load(&sil6, 1u, ilv6, 6u, NULL, 0u, now, 3075u));
    assert(c3_acl_protection_selection(&sil6, 1u, &first, &omitted));
    assert(first == 0u && omitted == 0u);
    snap_a.scheduled_coarse = snap_b.scheduled_coarse = 140u; /* beyond horizon */
    assert(c3_acl_protection_check_before_anchor(&sil6, 1u, &snap_a, &snap_b, 1u, now, 2000u, 500u, 500u, 3075u) == C3_ACL_ADMIT_OK);
    snap_a.scheduled_coarse = snap_b.scheduled_coarse = 128u; /* now + 17500 HUS: overlaps B2c2 */
    assert(c3_acl_protection_check_before_anchor(&sil6, 1u, &snap_a, &snap_b, 1u, now, 2000u, 500u, 500u, 3075u) == C3_ACL_ADMIT_OVERLAP);

    /* Interleaved 4-node (2+2) slice */
    c3_iso_scheduler_t sil4 = {0};
    assert(c3_iso_scheduler_load(&sil4, 1u, ilv6, 4u, NULL, 0u, now, 3075u));
    assert(c3_acl_protection_selection(&sil4, 1u, &first, &omitted));
    assert(first == 0u && omitted == 0u);
    assert(c3_acl_protection_check_before_anchor(&sil4, 1u, &snap_a, &snap_b, 1u, now, 2000u, 500u, 500u, 3075u) == C3_ACL_ADMIT_OK);

    /* Wide single-BIS 3-copy (sub_interval = 3300 us = 6600 hus) */
    c3_iso_sched_request_t wide3[3] = {
        {.start_hus = ilv_a0,          .duration_hus = 1900u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 6600u,  .duration_hus = 1900u, .token = 2u, .bis = 1u, .copy = 1u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 13200u, .duration_hus = 1900u, .token = 3u, .bis = 1u, .copy = 2u, .payload_count = 123u},
    };
    c3_iso_scheduler_t sw3 = {0};
    assert(c3_iso_scheduler_load(&sw3, 1u, wide3, 3u, NULL, 0u, now, 3075u));
    assert(c3_acl_protection_selection(&sw3, 1u, &first, &omitted));

    /* Interleaved 2-slot c0_pair at tight 950 us (1900 hus) bis_spacing */
    c3_iso_sched_request_t ilv2[2] = {
        {.start_hus = ilv_a0,         .duration_hus = 1900u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 1900u, .duration_hus = 1900u, .token = 2u, .bis = 2u, .copy = 0u, .payload_count = 123u},
    };
    c3_iso_scheduler_t sil2 = {0};
    assert(c3_iso_scheduler_load(&sil2, 1u, ilv2, 2u, NULL, 0u, now, 3075u));
    assert(c3_acl_protection_selection(&sil2, 1u, &first, &omitted));
    assert(first == 0u && omitted == 0u);
    sil2.entries[1].request.start_hus = ilv_a0 + 1899u;
    assert(!c3_acl_protection_selection(&sil2, 1u, &first, &omitted));

    /* Strided 3-slot dual-BIS for tight Max_PDU==SDU (120B Interleaved: bis_spacing=674us=1348hus ->
     * [B1c0 (0), B1c1 (2696), B2c2 (6740)] at 1750 hus dur) and Sequential ([B1c0 (0), B1c2 (2696), B2c1 (5392)]). */
    c3_iso_sched_request_t str3_ilv[3] = {
        {.start_hus = ilv_a0,         .duration_hus = 1750u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 2696u, .duration_hus = 1750u, .token = 2u, .bis = 1u, .copy = 1u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 6740u, .duration_hus = 1750u, .token = 3u, .bis = 2u, .copy = 2u, .payload_count = 123u},
    };
    c3_iso_scheduler_t sstr3 = {0};
    assert(c3_iso_scheduler_load(&sstr3, 1u, str3_ilv, 3u, NULL, 0u, now, 3075u));
    assert(c3_acl_protection_selection(&sstr3, 1u, &first, &omitted));
    assert(first == 0u && omitted == 0u);
    /* Reject strided 3-slot if spacing < 1750 hus or copy order regresses */
    sstr3.entries[1].request.start_hus = ilv_a0 + 1749u;
    assert(!c3_acl_protection_selection(&sstr3, 1u, &first, &omitted));
    sstr3.entries[1].request.start_hus = ilv_a0 + 2696u;
    sstr3.entries[1].request.copy = 0u;
    assert(!c3_acl_protection_selection(&sstr3, 1u, &first, &omitted));

    c3_iso_sched_request_t str3_seq[3] = {
        {.start_hus = ilv_a0,         .duration_hus = 1750u, .token = 1u, .bis = 1u, .copy = 0u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 2696u, .duration_hus = 1750u, .token = 2u, .bis = 1u, .copy = 2u, .payload_count = 123u},
        {.start_hus = ilv_a0 + 5392u, .duration_hus = 1750u, .token = 3u, .bis = 2u, .copy = 1u, .payload_count = 123u},
    };
    c3_iso_scheduler_t sstr3s = {0};
    assert(c3_iso_scheduler_load(&sstr3s, 1u, str3_seq, 3u, NULL, 0u, now, 3075u));
    assert(c3_acl_protection_selection(&sstr3s, 1u, &first, &omitted));

    /* Negative interleaved validation */
    sil6.entries[3].request.copy = 2u;
    assert(!c3_acl_protection_selection(&sil6, 1u, &first, &omitted));
    sil6.entries[3].request.copy = 1u;
    sil6.entries[4].request.bis = 2u;
    assert(!c3_acl_protection_selection(&sil6, 1u, &first, &omitted));
    sil6.entries[4].request.bis = 1u;
    sil6.entries[5].request.duration_hus = 3000u;
    assert(!c3_acl_protection_selection(&sil6, 1u, &first, &omitted));
    sil6.entries[5].request.duration_hus = 1900u;
    sil6.entries[5].request.start_hus = ilv_a0 + 20001u;
    assert(!c3_acl_protection_selection(&sil6, 1u, &first, &omitted));
}

static void test_interleaved_state_machine_and_em(void)
{
    static const uint8_t bis6[6] = {0u, 1u, 0u, 1u, 0u, 1u};
    static const uint8_t copy6[6] = {0u, 0u, 1u, 1u, 2u, 2u};
    c3_rmt_ilv_state_t ilv;
    c3_rmt_copy_recovery_state_t st[2];
    memset(st, 0, sizeof(st));

    /* Invalid init checks */
    assert(!c3_rmt_ilv_init(&ilv, bis6, copy6, 2u));
    assert(!c3_rmt_ilv_init(&ilv, bis6, copy6, 5u));
    uint8_t bad_bis[6] = {0u, 0u, 0u, 1u, 1u, 1u};
    assert(!c3_rmt_ilv_init(&ilv, bad_bis, copy6, 6u));
    uint8_t mono3_bis[6] = {0u, 0u, 0u, 0u, 0u, 0u};
    assert(!c3_rmt_ilv_init(&ilv, mono3_bis, copy6, 3u));

    /* Strided 3-slot dual-BIS [B1c0, B1c1, B2c2]: B1c0 wins -> cancels B1c1 -> jumps 0->2 to B2c2 */
    static const uint8_t str_bis[6] = {0u, 0u, 1u, 0u, 0u, 0u};
    static const uint8_t str_copy[6] = {0u, 1u, 2u, 0u, 0u, 0u};
    uint8_t scb = 99u, sfe = 99u;
    assert(c3_rmt_ilv_init(&ilv, str_bis, str_copy, 3u));
    assert(ilv.last_slot[0] == 1u && ilv.last_slot[1] == 2u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &scb) && scb == 0u);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &sfe) == C3_RMT_REC_ACT_SKIP_RF);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, true, &sfe) == C3_RMT_REC_ACT_REARM_NEXT && sfe == 0u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 2u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 2u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, true, &scb)); /* last slot of B2: no extra cancel */
    assert(ilv.good[0] && ilv.good[1] && ilv.done[0] && ilv.done[1]);
    /* Strided 3-slot [B1c0, B1c1, B2c2]: B1c0 misses -> B1c1 recovers -> jumps 1->2 to B2c2 */
    assert(c3_rmt_ilv_init(&ilv, str_bis, str_copy, 3u));
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &scb));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &sfe) == C3_RMT_REC_ACT_REARM_NEXT && sfe == 0u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 1u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 1u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, true, &scb));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, true, &sfe) == C3_RMT_REC_ACT_REARM_NEXT && sfe == 1u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 2u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 2u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, true, &scb));
    assert(ilv.good[0] && ilv.good[1]);
    memset(st, 0, sizeof(st));

    /* Path 1: Both B1c0 & B2c0 win -> remaining 4 slots skip */
    uint8_t cancel_bis = 99u, from_em = 99u;
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 6u));
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis) && cancel_bis == 0u);
    assert(ilv.good[0] && ilv.done[0] && !ilv.done[1]);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    assert(from_em == 0u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 1u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 1u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis) && cancel_bis == 1u);
    assert(ilv.good[1] && ilv.done[1]);
    for (uint8_t s = 2u; s < 6u; ++s) {
        assert(c3_rmt_ilv_on_slot_start(&ilv, st, s, true, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    }
    assert(st[0].copy1_good == 1u && st[1].copy1_good == 1u);
    assert(st[0].skips_after_win == 2u && st[1].skips_after_win == 2u);

    /* Path 2: B1c0 good, B2c0 miss (RMT hop) -> B1c1 skips, B2c1 jumps EM 1->3 & recovers */
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 6u));
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis) && cancel_bis == 0u);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT && from_em == 0u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 1u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 1u);
    assert(!c3_rmt_ilv_on_hop(&ilv, st, C3_RMT_REC_TAG_DEADLINE_BASE | 0u)); /* stale hop ignored */
    assert(c3_rmt_ilv_on_hop(&ilv, st, C3_RMT_REC_TAG_DEADLINE_BASE | 1u));
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, true, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 3u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT && from_em == 1u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 3u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 3u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis) && cancel_bis == 1u);
    assert(st[1].copy2_recovered == 1u && st[1].deadlines_fired == 1u && st[1].rearms_applied == 1u);

    /* Path 3: B1c0 miss, B2c0 good -> B1c1 miss, B2c1 skip, B1c2 (last_slot) jumps 2->4 & recovers (no early_cancel) */
    uint32_t b0_early_before = st[0].early_cancels;
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 6u));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 0u, true, &from_em) == C3_RMT_REC_ACT_NONE);
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT && from_em == 0u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 1u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 1u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis) && cancel_bis == 1u);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT && from_em == 1u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 2u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 2u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 3u, true, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 4u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT && from_em == 2u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 4u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 4u);
    /* Winning on last_slot[0] == 4 must return false and not increment early_cancels */
    assert(!c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis));
    assert(st[0].early_cancels == b0_early_before);
    assert(st[0].copy3_recovered == 1u && ilv.good[0] && ilv.good[1]);

    /* Path 4: B1c0 good, ALL BIS2 slots skipped late -> skipped_all[1] == true */
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 6u));
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(!ilv.skipped_all[1] && !ilv.done[1]);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 3u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(!ilv.skipped_all[1] && !ilv.done[1]);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 5u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(ilv.skipped_all[1] && ilv.done[1] && !ilv.started[1] && st[1].all_missed == 1u);

    /* Path 5: 4-slot (2+2) interleaved batch; B1c1 (last_slot=2) win must not increment early_cancels */
    b0_early_before = st[0].early_cancels;
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 4u));
    assert(ilv.last_slot[0] == 2u && ilv.last_slot[1] == 3u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    c3_rmt_ilv_note_em_armed(&ilv, st, 1u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 1u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    c3_rmt_ilv_note_em_armed(&ilv, st, 2u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 2u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis));
    assert(st[0].early_cancels == b0_early_before);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 3u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT);
    c3_rmt_ilv_note_em_armed(&ilv, st, 3u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 3u);
    assert(!c3_rmt_ilv_on_eof(&ilv, st, false, &cancel_bis));
    assert(ilv.done[0] && ilv.good[0] && ilv.done[1] && !ilv.good[1] && st[1].all_missed == 2u);

    /* Path 6: PREP_LATE cancel on final BIS2 slot (after earlier !lead_ok, and all-canceled) */
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 6u));
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 3u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    uint32_t b1_miss_before = st[1].all_missed;
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 5u);
    assert(ilv.done[1] && ilv.skipped_all[1] && !ilv.started[1] && st[1].all_missed == b1_miss_before + 1u);
    /* Cancel on already-done BIS1 is a no-op */
    uint32_t b0_late_before = st[0].skips_late;
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 4u);
    assert(st[0].skips_late == b0_late_before);

    /* Path 6b: All BIS2 slots canceled via PREP_LATE in 4-slot (2+2) batch */
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 4u));
    c3_rmt_ilv_on_rf_start(&ilv, st, 0u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis));
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 1u);
    assert(!ilv.done[1] && !ilv.skipped_all[1]);
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 3u);
    assert(ilv.done[1] && ilv.skipped_all[1] && !ilv.started[1]);

    /* Path 7: BIS1 all-late/canceled (started[0]==false, skipped_all[0]==true) while BIS2 wins */
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 6u));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 0u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    assert(!ilv.started[0] && !ilv.done[0] && ilv.em_slot == 0u);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 1u, true, &from_em) == C3_RMT_REC_ACT_REARM_NEXT && from_em == 0u);
    c3_rmt_ilv_note_em_armed(&ilv, st, 1u);
    c3_rmt_ilv_on_rf_start(&ilv, st, 1u);
    assert(c3_rmt_ilv_on_eof(&ilv, st, true, &cancel_bis) && cancel_bis == 1u);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 4u);
    assert(!ilv.started[0] && ilv.skipped_all[0] && ilv.done[0]);
    assert(ilv.started[1] && ilv.good[1] && ilv.done[1] && !ilv.skipped_all[1]);

    /* Path 8: Entire batch canceled/late (skipped_all[0] && skipped_all[1]) */
    assert(c3_rmt_ilv_init(&ilv, bis6, copy6, 4u));
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 0u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 1u);
    assert(c3_rmt_ilv_on_slot_start(&ilv, st, 2u, false, &from_em) == C3_RMT_REC_ACT_SKIP_RF);
    c3_rmt_ilv_on_slot_cancel(&ilv, st, 3u);
    assert(!ilv.started[0] && ilv.skipped_all[0] && ilv.done[0]);
    assert(!ilv.started[1] && ilv.skipped_all[1] && ilv.done[1]);

    /* Verify 15-entry upper-triangular EM rearm matrix with non-adjacent jumps */
    uint16_t rec[45], exp[45], saved[45], rx_reset[3] = {0x1111u, 0x2222u, 0x3333u};
    const uint32_t aa[6] = {0x11112222u, 0xAABBCCDDu, 0x11112222u, 0xAABBCCDDu, 0x11112222u, 0xAABBCCDDu};
    const uint32_t crc[6] = {0x123456u, 0x654321u, 0x123456u, 0x654321u, 0x123456u, 0x654321u};
    const uint8_t ch[6] = {3u, 11u, 17u, 23u, 29u, 35u};
    for (unsigned i = 0u; i < 45u; ++i) rec[i] = exp[i] = saved[i] = (uint16_t)(0x100u + i);
    rec[1] = exp[1] = 0x55AAu;
    rec[43] = exp[43] = saved[43] = 0u;
    rec[6] = exp[6] = (uint16_t)aa[0];
    rec[7] = exp[7] = (uint16_t)(aa[0] >> 16);
    rec[8] = exp[8] = (uint16_t)crc[0];
    rec[9] = exp[9] = (uint16_t)((exp[9] & 0xff00u) | (crc[0] >> 16));
    rec[11] = exp[11] = (uint16_t)((exp[11] & ~63u) | ch[0]);

    c3_bis_isr_rearm_t steps[C3_RMT_ILV_EM_STEPS];
    for (uint8_t to = 1u; to < 6u; ++to) {
        for (uint8_t from = 0u; from < to; ++from) {
            uint16_t virt[45];
            memcpy(virt, exp, sizeof(virt));
            virt[6] = (uint16_t)aa[from];
            virt[7] = (uint16_t)(aa[from] >> 16);
            virt[8] = (uint16_t)crc[from];
            virt[9] = (uint16_t)((virt[9] & 0xff00u) | (crc[from] >> 16));
            virt[11] = (uint16_t)((virt[11] & ~63u) | ch[from]);
            unsigned idx = c3_rmt_ilv_em_index(from, to);
            assert(idx < C3_RMT_ILV_EM_STEPS);
            assert(c3_bis_isr_rearm_prepare((uintptr_t)rec, virt, saved, rx_reset,
                aa[to], crc[to], ch[to], &steps[idx]));
        }
    }
    /* Jump 0 -> 3 (skip B2c0 late & B1c1 won), then 3 -> 5 */
    assert(c3_bis_isr_rearm_apply(&steps[c3_rmt_ilv_em_index(0u, 3u)], rec, exp));
    assert((rec[11] & 63u) == 23u && rec[6] == 0xCCDDu && rec[7] == 0xAABBu);
    assert(c3_bis_isr_rearm_apply(&steps[c3_rmt_ilv_em_index(3u, 5u)], rec, exp));
    assert((rec[11] & 63u) == 35u && rec[6] == 0xCCDDu && rec[7] == 0xAABBu);
    /* Reusing an already consumed step fails closed */
    assert(!c3_bis_isr_rearm_apply(&steps[c3_rmt_ilv_em_index(3u, 5u)], rec, exp));
}

int main(void)
{
    test_recovery_build();
    test_recovery_state_machine_paths();
    test_multistep_em_rearm();
    test_acl_protection_three_copy();
    test_interleaved_state_machine_and_em();
    puts("rmt_copy_recovery: PASS");
    return 0;
}
