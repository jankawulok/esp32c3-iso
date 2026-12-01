#include "c3_le_audio_gatt_core.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_vcs(void)
{
    c3_le_audio_vcs_state_t vcs;
    c3_le_audio_vcs_init(&vcs, 192u, 16u);
    assert(vcs.volume == 192u && vcs.mute == 0u && vcs.change_counter == 0u && vcs.flags == 0x01u);

    uint8_t enc[3] = {0};
    c3_le_audio_vcs_encode_state(&vcs, enc);
    assert(enc[0] == 192u && enc[1] == 0u && enc[2] == 0u);

    bool changed = true;
    const uint8_t bad_op[] = {0x07u, 0x00u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, bad_op, sizeof(bad_op), &changed) ==
           C3_LE_AUDIO_VCS_ERR_BAD_OPCODE);
    assert(!changed);

    const uint8_t bad_len[] = {0x04u, 0x00u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, bad_len, sizeof(bad_len), &changed) ==
           C3_LE_AUDIO_ATT_ERR_INVALID_LEN);

    const uint8_t set_abs[] = {0x04u, 0x00u, 250u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, set_abs, sizeof(set_abs), &changed) == 0u);
    assert(changed && vcs.volume == 250u && vcs.change_counter == 1u);

    assert(c3_le_audio_vcs_handle_cp(&vcs, set_abs, sizeof(set_abs), &changed) ==
           C3_LE_AUDIO_VCS_ERR_INVALID_CNT);

    const uint8_t rel_up[] = {0x01u, 0x01u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, rel_up, sizeof(rel_up), &changed) == 0u);
    assert(changed && vcs.volume == 255u && vcs.change_counter == 2u);

    const uint8_t rel_down[] = {0x00u, 0x02u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, rel_down, sizeof(rel_down), &changed) == 0u);
    assert(changed && vcs.volume == 239u && vcs.change_counter == 3u);

    const uint8_t mute[] = {0x06u, 0x03u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, mute, sizeof(mute), &changed) == 0u);
    assert(changed && vcs.mute == 1u && vcs.change_counter == 4u);

    const uint8_t unmute_up[] = {0x03u, 0x04u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, unmute_up, sizeof(unmute_up), &changed) == 0u);
    assert(changed && vcs.mute == 0u && vcs.volume == 255u && vcs.change_counter == 5u);

    const uint8_t unmute_down[] = {0x02u, 0x05u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, unmute_down, sizeof(unmute_down), &changed) == 0u);
    assert(changed && vcs.mute == 0u && vcs.volume == 239u && vcs.change_counter == 6u);

    const uint8_t unmute[] = {0x05u, 0x06u};
    assert(c3_le_audio_vcs_handle_cp(&vcs, unmute, sizeof(unmute), &changed) == 0u);
    assert(!changed && vcs.change_counter == 6u);
}

static void test_bass_two_slots_and_metadata(void)
{
    c3_le_audio_bass_t bass;
    c3_le_audio_bass_init(&bass);

    uint8_t state[C3_LE_AUDIO_BASS_RECV_STATE_MAX];
    assert(c3_le_audio_bass_encode_recv_state(&bass, 0u, state, sizeof(state)) == 0u);
    assert(c3_le_audio_bass_encode_recv_state(&bass, 1u, state, sizeof(state)) == 0u);

    c3_le_audio_bass_action_t act = C3_LE_AUDIO_BASS_ACTION_NONE;
    uint8_t slot = 99u;
    const uint8_t scan_start[] = {0x01u};
    assert(c3_le_audio_bass_handle_cp(&bass, scan_start, sizeof(scan_start), &act, &slot) == 0u);
    assert(bass.scanning_remote);

    /* Add Source 1 with 4-byte subgroup metadata -> allocates slot 0 (src_id=1) */
    const uint8_t add_src1[] = {
        0x02u, 0x01u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u,
        0x03u, 0x56u, 0x34u, 0x12u, 0x02u, 0xE8u, 0x03u, 0x01u,
        0x02u, 0x00u, 0x00u, 0x00u, /* BIS_Sync = BIS2 (bit 1) */
        0x04u, 0x03u, 0x01u, 0x04u, 0x00u, /* Metadata len=4 */
    };
    assert(c3_le_audio_bass_handle_cp(&bass, add_src1, sizeof(add_src1), &act, &slot) == 0u);
    assert(slot == 0u && bass.slots[0].occupied && bass.slots[0].src_id == 1u);
    assert(bass.slots[0].bis_sync_req == 2u && bass.slots[0].metadata_len == 4u);
    assert(act == C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED);

    /* Encode slot 0 echoes 4-byte metadata */
    size_t enc_len = c3_le_audio_bass_encode_recv_state(&bass, 0u, state, sizeof(state));
    assert(enc_len == 24u);
    assert(state[19] == 0x04u && state[20] == 0x03u && state[21] == 0x01u && state[22] == 0x04u);

    /* Add Source 2 -> allocates slot 1 (src_id=2) independently */
    uint8_t add_src2[sizeof(add_src1)];
    memcpy(add_src2, add_src1, sizeof(add_src1));
    add_src2[9] = 0xAAu;
    assert(c3_le_audio_bass_handle_cp(&bass, add_src2, sizeof(add_src2), &act, &slot) == 0u);
    assert(slot == 1u && bass.slots[1].occupied && bass.slots[1].src_id == 2u);
    assert(bass.slots[0].broadcast_id == 0x123456u && bass.slots[1].broadcast_id == 0x1234AAu);

    /* Modify Source 1 with Metadata_Length = 0 preserves existing metadata */
    const uint8_t mod_keep_meta[] = {
        0x03u, 0x01u, 0x02u, 0xFFu, 0xFFu, 0x01u,
        0x03u, 0x00u, 0x00u, 0x00u, 0x00u,
    };
    assert(c3_le_audio_bass_handle_cp(&bass, mod_keep_meta, sizeof(mod_keep_meta), &act, &slot) == 0u);
    assert(slot == 0u && bass.slots[0].bis_sync_req == 3u && bass.slots[0].metadata_len == 4u);

    /* Set Broadcast_Code + Bad_Code 16-byte echo on slot 1 */
    uint8_t bcode[18] = {0x04u, 0x02u};
    for (unsigned i = 0u; i < 16u; ++i) {
        bcode[2u + i] = (uint8_t)(0xA0u + i);
    }
    assert(c3_le_audio_bass_handle_cp(&bass, bcode, sizeof(bcode), &act, &slot) == 0u);
    assert(slot == 1u && act == C3_LE_AUDIO_BASS_ACTION_BCODE_UPDATED);
    assert(c3_le_audio_bass_set_bad_code(&bass, 1u, bcode + 2));
    enc_len = c3_le_audio_bass_encode_recv_state(&bass, 1u, state, sizeof(state));
    assert(enc_len == 24u + 16u);
    assert(memcmp(state + 14, bcode + 2, 16u) == 0);

    /* Invalid src_id -> 0x81 */
    const uint8_t rem_bad[] = {0x05u, 0x09u};
    assert(c3_le_audio_bass_handle_cp(&bass, rem_bad, sizeof(rem_bad), &act, &slot) ==
           C3_LE_AUDIO_BASS_ERR_BAD_SRC_ID);

    /* Remove Source 1 -> slot 0 cleared while slot 1 stays occupied */
    const uint8_t rem1[] = {0x05u, 0x01u};
    assert(c3_le_audio_bass_handle_cp(&bass, rem1, sizeof(rem1), &act, &slot) == 0u);
    assert(slot == 0u && !bass.slots[0].occupied && bass.slots[1].occupied);
}

static void test_bis_bitfield_and_pacs_tmas(void)
{
    uint8_t num = 0u;
    assert(c3_le_audio_bass_resolve_bis_bitfield(C3_LE_AUDIO_BASS_NO_PREF, 2u, 2u, &num) == 0x03u && num == 2u);
    assert(c3_le_audio_bass_resolve_bis_bitfield(C3_LE_AUDIO_BASS_NO_PREF, 1u, 2u, &num) == 0x01u && num == 1u);
    assert(c3_le_audio_bass_resolve_bis_bitfield(0x02u, 2u, 2u, &num) == 0x02u && num == 1u);
    assert(c3_le_audio_bass_resolve_bis_bitfield(0x03u, 2u, 1u, &num) == 0x01u && num == 1u);
    assert(c3_le_audio_bass_resolve_bis_bitfield(0x04u, 2u, 2u, &num) == 0x00u && num == 0u);

    size_t len = 0u;
    const uint8_t *pac = c3_le_audio_pacs_sink_pac(&len);
    assert(pac && len == 31u);
    assert(pac[0] == 1u && pac[1] == 0x06u && pac[9] == 0xB4u && pac[10] == 0x00u);

    const uint8_t *loc = c3_le_audio_pacs_sink_locations(&len);
    assert(loc && len == 4u && loc[0] == 0x03u);

    const uint8_t *ctx = c3_le_audio_pacs_contexts(&len);
    assert(ctx && len == 4u && ctx[0] == 0x07u);

    const uint8_t *role = c3_le_audio_tmas_role_bytes(&len);
    assert(role && len == 2u && (uint16_t)(role[0] | (role[1] << 8)) == C3_LE_AUDIO_TMAP_ROLE_BMR);
}

int main(void)
{
    test_vcs();
    test_bass_two_slots_and_metadata();
    test_bis_bitfield_and_pacs_tmas();
    puts("LE Audio GATT core (VCS, 2-slot BASS+meta, BIS resolve, PACS, TMAS): PASS");
    return 0;
}
