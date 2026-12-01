#include "le_audio_gatt_core.h"
#include <string.h>

static uint32_t get_le24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_le24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

void le_audio_vcs_init(le_audio_vcs_state_t *vcs, uint8_t initial_volume, uint8_t step)
{
    if (!vcs) {
        return;
    }
    *vcs = (le_audio_vcs_state_t){
        .volume = initial_volume,
        .mute = 0u,
        .change_counter = 0u,
        .step = step ? step : 16u,
        .flags = 0x01u,
    };
}

uint8_t le_audio_vcs_handle_cp(le_audio_vcs_state_t *vcs,
                               const uint8_t *data,
                               size_t len,
                               bool *out_changed)
{
    if (out_changed) {
        *out_changed = false;
    }
    if (!vcs || !data || len < 2u) {
        return LE_AUDIO_ATT_ERR_INVALID_LEN;
    }

    uint8_t op = data[0];
    uint8_t cnt = data[1];
    if (op > 0x06u) {
        return LE_AUDIO_VCS_ERR_BAD_OPCODE;
    }
    size_t expected = (op == 0x04u) ? 3u : 2u;
    if (len != expected) {
        return LE_AUDIO_ATT_ERR_INVALID_LEN;
    }
    if (cnt != vcs->change_counter) {
        return LE_AUDIO_VCS_ERR_INVALID_CNT;
    }

    uint8_t old_vol = vcs->volume;
    uint8_t old_mute = vcs->mute;
    uint8_t new_vol = old_vol;
    uint8_t new_mute = old_mute;

    switch (op) {
    case 0x00u: /* Relative Volume Down */
        new_vol = (old_vol > vcs->step) ? (uint8_t)(old_vol - vcs->step) : 0u;
        break;
    case 0x01u: /* Relative Volume Up */
        new_vol = ((unsigned)old_vol + vcs->step > 255u) ? 255u : (uint8_t)(old_vol + vcs->step);
        break;
    case 0x02u: /* Unmute / Relative Volume Down */
        new_mute = 0u;
        new_vol = (old_vol > vcs->step) ? (uint8_t)(old_vol - vcs->step) : 0u;
        break;
    case 0x03u: /* Unmute / Relative Volume Up */
        new_mute = 0u;
        new_vol = ((unsigned)old_vol + vcs->step > 255u) ? 255u : (uint8_t)(old_vol + vcs->step);
        break;
    case 0x04u: /* Set Absolute Volume */
        new_vol = data[2];
        break;
    case 0x05u: /* Unmute */
        new_mute = 0u;
        break;
    case 0x06u: /* Mute */
        new_mute = 1u;
        break;
    default:
        return LE_AUDIO_VCS_ERR_BAD_OPCODE;
    }

    if (new_vol != old_vol || new_mute != old_mute) {
        vcs->volume = new_vol;
        vcs->mute = new_mute;
        ++vcs->change_counter;
        if (out_changed) {
            *out_changed = true;
        }
    }
    return 0u;
}

void le_audio_vcs_encode_state(const le_audio_vcs_state_t *vcs, uint8_t out[3])
{
    if (!vcs || !out) {
        return;
    }
    out[0] = vcs->volume;
    out[1] = vcs->mute;
    out[2] = vcs->change_counter;
}

void le_audio_bass_init(le_audio_bass_state_t *bass)
{
    if (!bass) {
        return;
    }
    memset(bass, 0, sizeof(*bass));
}

static bool parse_subgroups(const uint8_t *p,
                            size_t avail,
                            uint8_t num_subgroups,
                            uint32_t *out_bis_sync)
{
    size_t pos = 0u;
    uint32_t first_sync = 0u;
    for (unsigned g = 0u; g < num_subgroups; ++g) {
        if (pos + 5u > avail) {
            return false;
        }
        uint32_t bis_sync = get_le32(p + pos);
        pos += 4u;
        uint8_t meta_len = p[pos++];
        if (pos + meta_len > avail) {
            return false;
        }
        pos += meta_len;
        if (g == 0u) {
            first_sync = bis_sync;
        }
    }
    if (pos != avail) {
        return false;
    }
    *out_bis_sync = first_sync;
    return true;
}

uint8_t le_audio_bass_handle_cp(le_audio_bass_state_t *bass,
                                const uint8_t *data,
                                size_t len,
                                le_audio_bass_action_t *out_action)
{
    if (out_action) {
        *out_action = LE_AUDIO_BASS_ACTION_NONE;
    }
    if (!bass || !data || len < 1u) {
        return LE_AUDIO_ATT_ERR_INVALID_LEN;
    }

    uint8_t op = data[0];
    switch (op) {
    case 0x00u: /* Remote Scan Stopped */
    case 0x01u: /* Remote Scan Started */
        if (len != 1u) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        bass->scanning_remote = (op == 0x01u);
        return 0u;

    case 0x02u: { /* Add Source */
        if (len < 16u) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        uint8_t addr_type = data[1];
        uint8_t adv_sid = data[8];
        uint8_t pa_sync_req = data[12];
        uint8_t num_sg = data[15];
        uint32_t bis_sync = 0u;
        if (addr_type > 1u || adv_sid > 0x0Fu || pa_sync_req > 2u ||
            !parse_subgroups(data + 16, len - 16u, num_sg, &bis_sync)) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }

        bool scan_state = bass->scanning_remote;
        memset(bass, 0, sizeof(*bass));
        bass->scanning_remote = scan_state;
        bass->occupied = true;
        bass->src_id = 1u;
        bass->addr_type = addr_type;
        memcpy(bass->addr, data + 2, 6u);
        bass->adv_sid = adv_sid;
        bass->broadcast_id = get_le24(data + 9);
        bass->pa_sync_req = pa_sync_req;
        bass->num_subgroups = num_sg ? 1u : 0u;
        bass->bis_sync_req = bis_sync;
        bass->pa_sync_state = (pa_sync_req == 0u) ? LE_AUDIO_BASS_PA_NOT_SYNCED
                                                  : LE_AUDIO_BASS_PA_INFO_REQ;
        bass->big_enc_state = LE_AUDIO_BASS_ENC_NONE;
        if (out_action) {
            *out_action = (pa_sync_req != 0u || bis_sync != 0u)
                              ? LE_AUDIO_BASS_ACTION_SYNC_REQUESTED
                              : LE_AUDIO_BASS_ACTION_STOP_REQUESTED;
        }
        return 0u;
    }

    case 0x03u: { /* Modify Source */
        if (len < 6u) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        uint8_t src_id = data[1];
        if (!bass->occupied || src_id != bass->src_id) {
            return LE_AUDIO_BASS_ERR_BAD_SRC_ID;
        }
        uint8_t pa_sync_req = data[2];
        uint8_t num_sg = data[5];
        uint32_t bis_sync = 0u;
        if (pa_sync_req > 2u || !parse_subgroups(data + 6, len - 6u, num_sg, &bis_sync)) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        bass->pa_sync_req = pa_sync_req;
        bass->num_subgroups = num_sg ? 1u : 0u;
        bass->bis_sync_req = bis_sync;
        if (pa_sync_req == 0u && bis_sync == 0u) {
            bass->pa_sync_state = LE_AUDIO_BASS_PA_NOT_SYNCED;
            bass->bis_sync_state = 0u;
            if (out_action) {
                *out_action = LE_AUDIO_BASS_ACTION_STOP_REQUESTED;
            }
        } else {
            if (bass->pa_sync_state == LE_AUDIO_BASS_PA_NOT_SYNCED) {
                bass->pa_sync_state = LE_AUDIO_BASS_PA_INFO_REQ;
            }
            if (out_action) {
                *out_action = LE_AUDIO_BASS_ACTION_SYNC_REQUESTED;
            }
        }
        return 0u;
    }

    case 0x04u: { /* Set Broadcast_Code */
        if (len != 18u) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        uint8_t src_id = data[1];
        if (!bass->occupied || src_id != bass->src_id) {
            return LE_AUDIO_BASS_ERR_BAD_SRC_ID;
        }
        memcpy(bass->bcode, data + 2, 16u);
        bass->has_bcode = true;
        bass->big_enc_state = LE_AUDIO_BASS_ENC_DECRYPTING;
        if (out_action) {
            *out_action = LE_AUDIO_BASS_ACTION_BCODE_UPDATED;
        }
        return 0u;
    }

    case 0x05u: { /* Remove Source */
        if (len != 2u) {
            return LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        uint8_t src_id = data[1];
        if (!bass->occupied || src_id != bass->src_id) {
            return LE_AUDIO_BASS_ERR_BAD_SRC_ID;
        }
        bool scan_state = bass->scanning_remote;
        memset(bass, 0, sizeof(*bass));
        bass->scanning_remote = scan_state;
        if (out_action) {
            *out_action = LE_AUDIO_BASS_ACTION_SOURCE_REMOVED;
        }
        return 0u;
    }

    default:
        return LE_AUDIO_BASS_ERR_BAD_OPCODE;
    }
}

size_t le_audio_bass_encode_recv_state(const le_audio_bass_state_t *bass,
                                       uint8_t *out,
                                       size_t cap)
{
    if (!bass || !bass->occupied) {
        return 0u;
    }
    size_t extra_bad_code = (bass->big_enc_state == LE_AUDIO_BASS_ENC_BAD_CODE) ? 16u : 0u;
    size_t sg_bytes = (size_t)bass->num_subgroups * 5u;
    size_t needed = 15u + extra_bad_code + sg_bytes;
    if (!out || cap < needed) {
        return 0u;
    }
    size_t pos = 0u;
    out[pos++] = bass->src_id;
    out[pos++] = bass->addr_type;
    memcpy(out + pos, bass->addr, 6u);
    pos += 6u;
    out[pos++] = bass->adv_sid;
    put_le24(out + pos, bass->broadcast_id);
    pos += 3u;
    out[pos++] = bass->pa_sync_state;
    out[pos++] = bass->big_enc_state;
    if (extra_bad_code) {
        memset(out + pos, 0, 16u);
        pos += 16u;
    }
    out[pos++] = bass->num_subgroups;
    for (unsigned g = 0u; g < bass->num_subgroups; ++g) {
        put_le32(out + pos, bass->bis_sync_state);
        pos += 4u;
        out[pos++] = 0u; /* Metadata length */
    }
    return pos;
}

const uint8_t *le_audio_pacs_sink_pac(size_t *out_len)
{
    /* 1 LC3 PAC record: 16/24/48 kHz, 10 ms, 1..2 ch, 40..155 octets, max 1 frame/SDU */
    static const uint8_t pac[] = {
        0x01,                               /* Number of PAC records */
        0x06, 0x00, 0x00, 0x00, 0x00,       /* Codec ID: LC3 (0x06), CID=0, VID=0 */
        0x13,                               /* Codec Specific Capabilities len = 19 */
        0x03, 0x01, 0x94, 0x00,             /* Sampling Freq: 16k | 24k | 48k */
        0x02, 0x02, 0x02,                   /* Frame Duration: 10 ms */
        0x02, 0x03, 0x03,                   /* Audio Channel Counts: 1 | 2 */
        0x05, 0x04, 0x28, 0x00, 0x9B, 0x00, /* Octets per frame: 40..155 */
        0x02, 0x05, 0x01,                   /* Max frames per SDU: 1 */
        0x04,                               /* Metadata len = 4 */
        0x03, 0x01, 0x06, 0x00,             /* Preferred Audio Contexts: Conversational | Media */
    };
    if (out_len) {
        *out_len = sizeof(pac);
    }
    return pac;
}

const uint8_t *le_audio_pacs_sink_locations(size_t *out_len)
{
    static const uint8_t loc[4] = {0x03u, 0x00u, 0x00u, 0x00u}; /* FL | FR */
    if (out_len) {
        *out_len = sizeof(loc);
    }
    return loc;
}

const uint8_t *le_audio_pacs_contexts(size_t *out_len)
{
    static const uint8_t ctx[4] = {0x07u, 0x00u, 0x00u, 0x00u}; /* Sink: Unspec|Conv|Media, Source: 0 */
    if (out_len) {
        *out_len = sizeof(ctx);
    }
    return ctx;
}

const uint8_t *le_audio_tmas_role_bytes(size_t *out_len)
{
    static const uint8_t role[2] = {
        (uint8_t)(LE_AUDIO_TMAP_ROLE_BMR & 0xFFu),
        (uint8_t)((LE_AUDIO_TMAP_ROLE_BMR >> 8) & 0xFFu),
    };
    if (out_len) {
        *out_len = sizeof(role);
    }
    return role;
}
