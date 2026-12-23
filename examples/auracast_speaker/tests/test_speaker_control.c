#include "speaker_control.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_bass_handoff_and_dynamic_bis(void)
{
    speaker_control_t ctrl;
    speaker_control_init(&ctrl, true, true, 2u, 1000LL);
    assert(speaker_control_poll(&ctrl, true, 1000LL + SPEAKER_AUTO_SCAN_US) ==
           SPEAKER_POLL_START_FIRST_BIS);

    speaker_control_on_acl_connected(&ctrl);
    assert(speaker_control_poll(&ctrl, true, 100000000LL) == SPEAKER_POLL_NONE);

    /* BASS Add Source selecting BIS 2 specifically (bis_sync_req = 0x02) */
    c3_le_audio_bass_slot_t snap = {
        .occupied = true,
        .src_id = 1u,
        .addr_type = 1u,
        .addr = {1u, 2u, 3u, 4u, 5u, 6u},
        .adv_sid = 2u,
        .broadcast_id = 0xABCDEFu,
        .pa_sync_req = 2u,
        .bis_sync_req = 0x02u,
    };
    bool req_stop = false;
    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED, 0u, &snap, 5000000LL, &req_stop);
    assert(req_stop);
    /* Grace period prevents premature disconnect */
    assert(speaker_control_poll(&ctrl, true, 5100000LL) == SPEAKER_POLL_NONE);
    assert(speaker_control_poll(&ctrl, true, 5000000LL + SPEAKER_BASS_GRACE_US) ==
           SPEAKER_POLL_DISCONNECT_ACL);

    speaker_control_on_acl_disconnected(&ctrl, 5400000LL);
    assert(speaker_control_poll(&ctrl, true, 5400000LL) == SPEAKER_POLL_START_BASS_BIS);
    speaker_control_mark_bass_started(&ctrl, 0x02u);

    /* BIGInfo arrives with 2 BIS available unencrypted -> honors phone's BIS 2 pick */
    speaker_big_decision_t dec;
    speaker_control_resolve_biginfo(&ctrl, 2u, false, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.num_bis == 1u && dec.bis_bitfield == 0x02u);

    /* Explicit 0-indexed BASS BIS_Sync wire masks: 0x1, 0x2, 0x3, 0xFFFFFFFF */
    ctrl.pending_bis_sync = 0x00000001u;
    speaker_control_resolve_biginfo(&ctrl, 2u, false, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.num_bis == 1u && dec.bis_bitfield == 0x01u);

    ctrl.pending_bis_sync = 0x00000003u;
    speaker_control_resolve_biginfo(&ctrl, 2u, false, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.num_bis == 2u && dec.bis_bitfield == 0x03u);

    /* When phone leaves bis_sync_req = NO_PREF and broadcast has 2 BIS -> dual BIS1+BIS2 */
    ctrl.pending_bis_sync = C3_LE_AUDIO_BASS_NO_PREF;
    speaker_control_resolve_biginfo(&ctrl, 2u, false, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.num_bis == 2u && dec.bis_bitfield == 0x03u);

    /* Runtime fallback to 1-BIS when broadcast only offers 1 BIS on a dual build */
    speaker_control_resolve_biginfo(&ctrl, 1u, false, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.num_bis == 1u && dec.bis_bitfield == 0x01u);

    bool clear_bass = false;
    uint8_t slot = 99u;
    speaker_control_on_session_complete(&ctrl, 9000000LL, &clear_bass, &slot);
    assert(clear_bass && slot == 0u);
}

static void test_encrypted_bcode_flow(void)
{
    speaker_control_t ctrl;
    speaker_control_init(&ctrl, false, true, 1u, 0LL);
    speaker_control_on_acl_connected(&ctrl);

    c3_le_audio_bass_slot_t snap = {
        .occupied = true,
        .src_id = 2u,
        .broadcast_id = 0x112233u,
        .pa_sync_req = 2u,
        .bis_sync_req = C3_LE_AUDIO_BASS_NO_PREF,
    };
    bool req_stop = false;
    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED, 1u, &snap, 1000LL, &req_stop);
    speaker_control_on_acl_disconnected(&ctrl, 400000LL);
    assert(speaker_control_poll(&ctrl, true, 400000LL) == SPEAKER_POLL_START_BASS_BIS);
    speaker_control_mark_bass_started(&ctrl, 0x01u);

    /* Encrypted broadcast without bcode triggers NEED_BCODE */
    speaker_big_decision_t dec;
    speaker_control_resolve_biginfo(&ctrl, 1u, true, &dec);
    assert(dec.action == SPEAKER_BIG_NEED_BCODE && ctrl.waiting_bcode);

    /* Session completes preserving BASS slot for password entry */
    bool clear_bass = true;
    uint8_t slot = 0u;
    speaker_control_on_session_complete(&ctrl, 500000LL, &clear_bass, &slot);
    assert(!clear_bass && slot == 1u);

    /* Phone reconnects and writes 16-byte Broadcast_Code */
    speaker_control_on_acl_connected(&ctrl);
    snap.has_bcode = true;
    for (unsigned i = 0u; i < 16u; ++i) {
        snap.bcode[i] = (uint8_t)(0x50u + i);
    }
    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_BCODE_UPDATED, 1u, &snap, 600000LL, &req_stop);
    assert(!ctrl.waiting_bcode && ctrl.bass_pending);
    assert(speaker_control_poll(&ctrl, true, 600000LL + SPEAKER_BASS_GRACE_US) ==
           SPEAKER_POLL_DISCONNECT_ACL);
    speaker_control_on_acl_disconnected(&ctrl, 1000000LL);
    assert(speaker_control_poll(&ctrl, true, 1000000LL) == SPEAKER_POLL_START_BASS_BIS);
    speaker_control_mark_bass_started(&ctrl, 0x01u);

    speaker_control_resolve_biginfo(&ctrl, 1u, true, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.encrypted);
    assert(memcmp(dec.bcode, snap.bcode, 16u) == 0);
}

static void test_concurrent_acl_bis_mode(void)
{
    speaker_control_t ctrl;
    speaker_control_init(&ctrl, true, true, 2u, 1000LL);
    speaker_control_set_concurrent_acl_bis(&ctrl, true);

    speaker_control_on_acl_connected(&ctrl);
    assert(ctrl.acl_connected);
    assert(speaker_control_poll(&ctrl, true, 1000LL + SPEAKER_AUTO_SCAN_US) == SPEAKER_POLL_NONE);

    c3_le_audio_bass_slot_t snap = {
        .occupied = true,
        .src_id = 3u,
        .addr_type = 0u,
        .addr = {0x10u, 0x20u, 0x30u, 0x40u, 0x50u, 0x60u},
        .adv_sid = 1u,
        .broadcast_id = 0x123456u,
        .pa_sync_req = 2u,
        .bis_sync_req = C3_LE_AUDIO_BASS_NO_PREF,
    };
    bool req_stop = false;
    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED, 0u, &snap, 2000000LL, &req_stop);
    assert(req_stop);
    assert(speaker_control_poll(&ctrl, true, 2100000LL) == SPEAKER_POLL_NONE);
    /* Mode B starts BIS directly after grace period without disconnecting ACL */
    assert(speaker_control_poll(&ctrl, true, 2000000LL + SPEAKER_BASS_GRACE_US) ==
           SPEAKER_POLL_START_BASS_BIS);
    assert(ctrl.acl_connected);
    speaker_control_mark_bass_started(&ctrl, 0x03u);

    speaker_big_decision_t dec;
    speaker_control_resolve_biginfo(&ctrl, 2u, false, &dec);
    assert(dec.action == SPEAKER_BIG_SYNC && dec.num_bis == 2u && dec.bis_bitfield == 0x03u);

    /* Encrypted broadcast without Broadcast_Code preserves slot for BCODE_UPDATED over live ACL */
    speaker_control_resolve_biginfo(&ctrl, 2u, true, &dec);
    assert(dec.action == SPEAKER_BIG_NEED_BCODE && ctrl.waiting_bcode);
    bool clear_bass = true;
    uint8_t slot = 99u;
    speaker_control_on_session_complete(&ctrl, 3000000LL, &clear_bass, &slot);
    assert(!clear_bass && slot == 0u);
    assert(ctrl.acl_connected);

    snap.has_bcode = true;
    memset(snap.bcode, 0xA5, sizeof(snap.bcode));
    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_BCODE_UPDATED, 0u, &snap, 3500000LL, &req_stop);
    assert(!ctrl.waiting_bcode && ctrl.bass_pending);
    assert(speaker_control_poll(&ctrl, true, 3500000LL + SPEAKER_BASS_GRACE_US) ==
           SPEAKER_POLL_START_BASS_BIS);
    assert(ctrl.acl_connected);
    speaker_control_mark_bass_started(&ctrl, 0x03u);

    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED, 0u, &snap, 4000000LL, &req_stop);
    assert(req_stop);
    assert(!ctrl.bass_session_active);
    assert(ctrl.acl_connected);

    /* Multi-session switching while ACL remains connected: session complete, then second source. */
    speaker_control_on_session_complete(&ctrl, 4500000LL, &clear_bass, &slot);
    assert(!clear_bass && slot == 0u);
    c3_le_audio_bass_slot_t snap2 = {
        .occupied = true,
        .src_id = 2u,
        .addr_type = 1u,
        .addr = {0x66u, 0x55u, 0x44u, 0x33u, 0x22u, 0x11u},
        .adv_sid = 3u,
        .broadcast_id = 0xabcdefu,
        .pa_sync_req = 2u,
        .bis_sync_req = 0x00000001u,
    };
    speaker_control_on_bass_action(
        &ctrl, C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED, 0u, &snap2, 5000000LL, &req_stop);
    assert(req_stop);
    assert(speaker_control_poll(&ctrl, true, 5000000LL + SPEAKER_BASS_GRACE_US) ==
           SPEAKER_POLL_START_BASS_BIS);
    assert(ctrl.acl_connected);
    speaker_control_mark_bass_started(&ctrl, 0x01u);

    speaker_control_on_session_complete(&ctrl, 6000000LL, &clear_bass, &slot);
    assert(clear_bass && slot == 0u);
    assert(ctrl.acl_connected);
}

int main(void)
{
    test_bass_handoff_and_dynamic_bis();
    test_encrypted_bcode_flow();
    test_concurrent_acl_bis_mode();
    puts("Auracast speaker control state machine (BASS, BIS resolve, BCODE): PASS");
    return 0;
}
