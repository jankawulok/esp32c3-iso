#include "le_audio_gatt_core.h"

#include <assert.h>
#include <string.h>

static void test_vcs(void)
{
    le_audio_vcs_state_t vcs;
    le_audio_vcs_init(&vcs, 192u, 16u);
    assert(vcs.volume == 192u);
    assert(vcs.mute == 0u);
    assert(vcs.change_counter == 0u);
    assert(vcs.flags == 0x01u);

    uint8_t enc[3] = {0};
    le_audio_vcs_encode_state(&vcs, enc);
    assert(enc[0] == 192u && enc[1] == 0u && enc[2] == 0u);

    /* Invalid opcode */
    bool changed = true;
    const uint8_t bad_op[] = {0x07u, 0x00u};
    assert(le_audio_vcs_handle_cp(&vcs, bad_op, sizeof(bad_op), &changed) ==
           LE_AUDIO_VCS_ERR_BAD_OPCODE);
    assert(!changed);

    /* Invalid length */
    const uint8_t bad_len[] = {0x04u, 0x00u};
    assert(le_audio_vcs_handle_cp(&vcs, bad_len, sizeof(bad_len), &changed) ==
           LE_AUDIO_ATT_ERR_INVALID_LEN);

    /* Set Absolute Volume (0x04) */
    const uint8_t set_abs[] = {0x04u, 0x00u, 250u};
    assert(le_audio_vcs_handle_cp(&vcs, set_abs, sizeof(set_abs), &changed) == 0u);
    assert(changed && vcs.volume == 250u && vcs.change_counter == 1u);

    /* Stale change counter -> 0x80 */
    assert(le_audio_vcs_handle_cp(&vcs, set_abs, sizeof(set_abs), &changed) ==
           LE_AUDIO_VCS_ERR_INVALID_CNT);
    assert(!changed);

    /* Relative Volume Up clamps at 255 */
    const uint8_t rel_up[] = {0x01u, 0x01u};
    assert(le_audio_vcs_handle_cp(&vcs, rel_up, sizeof(rel_up), &changed) == 0u);
    assert(changed && vcs.volume == 255u && vcs.change_counter == 2u);

    /* Relative Volume Down -> 239 */
    const uint8_t rel_down[] = {0x00u, 0x02u};
    assert(le_audio_vcs_handle_cp(&vcs, rel_down, sizeof(rel_down), &changed) == 0u);
    assert(changed && vcs.volume == 239u && vcs.change_counter == 3u);

    /* Mute -> unchange counter only changes on state delta */
    const uint8_t mute[] = {0x06u, 0x03u};
    assert(le_audio_vcs_handle_cp(&vcs, mute, sizeof(mute), &changed) == 0u);
    assert(changed && vcs.mute == 1u && vcs.change_counter == 4u);

    /* Unmute / Relative Volume Up (0x03) -> unmuted and clamps */
    const uint8_t unmute_up[] = {0x03u, 0x04u};
    assert(le_audio_vcs_handle_cp(&vcs, unmute_up, sizeof(unmute_up), &changed) == 0u);
    assert(changed && vcs.mute == 0u && vcs.volume == 255u && vcs.change_counter == 5u);

    /* Unmute / Relative Volume Down (0x02) -> volume 239 */
    const uint8_t unmute_down[] = {0x02u, 0x05u};
    assert(le_audio_vcs_handle_cp(&vcs, unmute_down, sizeof(unmute_down), &changed) == 0u);
    assert(changed && vcs.mute == 0u && vcs.volume == 239u && vcs.change_counter == 6u);

    /* Unmute when already unmuted -> no state change, counter stays 6 */
    const uint8_t unmute[] = {0x05u, 0x06u};
    assert(le_audio_vcs_handle_cp(&vcs, unmute, sizeof(unmute), &changed) == 0u);
    assert(!changed && vcs.change_counter == 6u);

    /* Set Absolute 5 then Relative Volume Down clamps to 0 */
    const uint8_t set_low[] = {0x04u, 0x06u, 5u};
    assert(le_audio_vcs_handle_cp(&vcs, set_low, sizeof(set_low), &changed) == 0u);
    assert(changed && vcs.volume == 5u && vcs.change_counter == 7u);
    const uint8_t rel_zero[] = {0x00u, 0x07u};
    assert(le_audio_vcs_handle_cp(&vcs, rel_zero, sizeof(rel_zero), &changed) == 0u);
    assert(changed && vcs.volume == 0u && vcs.change_counter == 8u);
}

static void test_bass(void)
{
    le_audio_bass_state_t bass;
    le_audio_bass_init(&bass);
    assert(!bass.occupied);

    uint8_t state[48];
    assert(le_audio_bass_encode_recv_state(&bass, state, sizeof(state)) == 0u);

    /* Remote Scan Started / Stopped */
    le_audio_bass_action_t act = LE_AUDIO_BASS_ACTION_SYNC_REQUESTED;
    const uint8_t scan_start[] = {0x01u};
    const uint8_t scan_stop[] = {0x00u};
    assert(le_audio_bass_handle_cp(&bass, scan_start, sizeof(scan_start), &act) == 0u);
    assert(bass.scanning_remote && act == LE_AUDIO_BASS_ACTION_NONE);
    assert(le_audio_bass_handle_cp(&bass, scan_stop, sizeof(scan_stop), &act) == 0u);
    assert(!bass.scanning_remote && act == LE_AUDIO_BASS_ACTION_NONE);

    /* Bad opcode / bad source id */
    const uint8_t bad_op[] = {0x06u};
    assert(le_audio_bass_handle_cp(&bass, bad_op, sizeof(bad_op), &act) ==
           LE_AUDIO_BASS_ERR_BAD_OPCODE);
    const uint8_t bad_mod[] = {0x03u, 0x01u, 0x01u, 0xFFu, 0xFFu, 0x00u};
    assert(le_audio_bass_handle_cp(&bass, bad_mod, sizeof(bad_mod), &act) ==
           LE_AUDIO_BASS_ERR_BAD_SRC_ID);

    /* Add Source (1 subgroup, bis_sync=0x00000001, Broadcast_ID=0x123456) */
    const uint8_t add_src[] = {
        0x02u,
        0x01u,                         /* Random addr */
        0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u,
        0x03u,                         /* SID = 3 */
        0x56u, 0x34u, 0x12u,           /* Broadcast_ID = 0x123456 LE */
        0x02u,                         /* PA_Sync = Synchronize without PAST */
        0xE8u, 0x03u,                  /* PA_Interval */
        0x01u,                         /* Num_Subgroups = 1 */
        0x01u, 0x00u, 0x00u, 0x00u,    /* BIS_Sync = bit 0 */
        0x00u,                         /* Metadata_Length = 0 */
    };
    assert(le_audio_bass_handle_cp(&bass, add_src, sizeof(add_src), &act) == 0u);
    assert(bass.occupied && bass.src_id == 1u);
    assert(bass.broadcast_id == 0x123456u);
    assert(bass.adv_sid == 3u && bass.bis_sync_req == 1u);
    assert(act == LE_AUDIO_BASS_ACTION_SYNC_REQUESTED);

    size_t enc_len = le_audio_bass_encode_recv_state(&bass, state, sizeof(state));
    assert(enc_len == 20u);
    assert(state[0] == 1u && state[1] == 1u && state[8] == 3u);
    assert(state[9] == 0x56u && state[10] == 0x34u && state[11] == 0x12u);
    assert(state[12] == LE_AUDIO_BASS_PA_INFO_REQ);
    assert(state[14] == 1u && state[15] == 0x00u && state[19] == 0x00u);

    /* Set Broadcast_Code (0x04) */
    uint8_t set_bcode[18] = {0x04u, 0x01u};
    for (unsigned i = 0u; i < 16u; ++i) {
        set_bcode[2u + i] = (uint8_t)(i + 1u);
    }
    assert(le_audio_bass_handle_cp(&bass, set_bcode, sizeof(set_bcode), &act) == 0u);
    assert(bass.has_bcode && bass.big_enc_state == LE_AUDIO_BASS_ENC_DECRYPTING);
    assert(act == LE_AUDIO_BASS_ACTION_BCODE_UPDATED);

    /* Bad_Code encoding adds 16 bytes */
    bass.big_enc_state = LE_AUDIO_BASS_ENC_BAD_CODE;
    assert(le_audio_bass_encode_recv_state(&bass, state, sizeof(state)) == 36u);

    /* Modify Source to stop (pa_sync=0, bis_sync=0) */
    const uint8_t mod_stop[] = {
        0x03u, 0x01u, 0x00u, 0xFFu, 0xFFu, 0x01u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    };
    assert(le_audio_bass_handle_cp(&bass, mod_stop, sizeof(mod_stop), &act) == 0u);
    assert(act == LE_AUDIO_BASS_ACTION_STOP_REQUESTED);
    assert(bass.pa_sync_state == LE_AUDIO_BASS_PA_NOT_SYNCED);

    /* Truncated Modify Source -> invalid len */
    const uint8_t bad_mod_len[] = {0x03u, 0x01u, 0x01u};
    assert(le_audio_bass_handle_cp(&bass, bad_mod_len, sizeof(bad_mod_len), &act) ==
           LE_AUDIO_ATT_ERR_INVALID_LEN);

    /* Remove Source */
    const uint8_t rem[] = {0x05u, 0x01u};
    assert(le_audio_bass_handle_cp(&bass, rem, sizeof(rem), &act) == 0u);
    assert(!bass.occupied && act == LE_AUDIO_BASS_ACTION_SOURCE_REMOVED);
    assert(le_audio_bass_encode_recv_state(&bass, state, sizeof(state)) == 0u);
}

static void test_pacs_and_tmas(void)
{
    size_t len = 0u;
    const uint8_t *pac = le_audio_pacs_sink_pac(&len);
    assert(pac && len == 31u);
    assert(pac[0] == 1u);       /* 1 PAC record */
    assert(pac[1] == 0x06u);    /* LC3 coding format */
    assert(pac[6] == 0x13u);    /* 19 bytes codec caps */
    assert(pac[26] == 0x04u);   /* 4 bytes metadata */

    const uint8_t *loc = le_audio_pacs_sink_locations(&len);
    assert(loc && len == 4u && loc[0] == 0x03u);

    const uint8_t *ctx = le_audio_pacs_contexts(&len);
    assert(ctx && len == 4u && ctx[0] == 0x07u);

    const uint8_t *role = le_audio_tmas_role_bytes(&len);
    assert(role && len == 2u);
    assert((uint16_t)(role[0] | (role[1] << 8)) == LE_AUDIO_TMAP_ROLE_BMR);
}

int main(void)
{
    test_vcs();
    test_bass();
    test_pacs_and_tmas();
    return 0;
}
