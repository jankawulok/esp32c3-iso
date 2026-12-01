#include "c3_le_audio_gatt_core.h"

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

void c3_le_audio_vcs_init(c3_le_audio_vcs_state_t *vcs, uint8_t initial_volume, uint8_t step)
{
    if (!vcs) {
        return;
    }
    *vcs = (c3_le_audio_vcs_state_t){
        .volume = initial_volume,
        .mute = 0u,
        .change_counter = 0u,
        .step = step ? step : 16u,
        .flags = 0x01u,
    };
}

uint8_t c3_le_audio_vcs_handle_cp(c3_le_audio_vcs_state_t *vcs,
                                  const uint8_t *data,
                                  size_t len,
                                  bool *out_changed)
{
    if (out_changed) {
        *out_changed = false;
    }
    if (!vcs || !data || len < 2u) {
        return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
    }

    uint8_t op = data[0];
    uint8_t cnt = data[1];
    if (op > 0x06u) {
        return C3_LE_AUDIO_VCS_ERR_BAD_OPCODE;
    }
    size_t expected = (op == 0x04u) ? 3u : 2u;
    if (len != expected) {
        return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
    }
    if (cnt != vcs->change_counter) {
        return C3_LE_AUDIO_VCS_ERR_INVALID_CNT;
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
        return C3_LE_AUDIO_VCS_ERR_BAD_OPCODE;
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

void c3_le_audio_vcs_encode_state(const c3_le_audio_vcs_state_t *vcs, uint8_t out[3])
{
    if (!vcs || !out) {
        return;
    }
    out[0] = vcs->volume;
    out[1] = vcs->mute;
    out[2] = vcs->change_counter;
}

void c3_le_audio_bass_init(c3_le_audio_bass_t *bass)
{
    if (!bass) {
        return;
    }
    memset(bass, 0, sizeof(*bass));
}

static bool parse_subgroups(const uint8_t *p,
                            size_t avail,
                            uint8_t num_subgroups,
                            uint32_t *out_bis_sync,
                            const uint8_t **out_meta,
                            uint8_t *out_meta_len)
{
    size_t pos = 0u;
    uint32_t first_sync = 0u;
    const uint8_t *first_meta = NULL;
    uint8_t first_meta_len = 0u;

    for (unsigned g = 0u; g < num_subgroups; ++g) {
        if (pos + 5u > avail) {
            return false;
        }
        uint32_t bis_sync = get_le32(p + pos);
        pos += 4u;
        uint8_t meta_len = p[pos++];
        if (pos + meta_len > avail || meta_len > C3_LE_AUDIO_BASS_MAX_META) {
            return false;
        }
        if (g == 0u) {
            first_sync = bis_sync;
            first_meta = p + pos;
            first_meta_len = meta_len;
        }
        pos += meta_len;
    }
    if (pos != avail) {
        return false;
    }
    *out_bis_sync = first_sync;
    *out_meta = first_meta;
    *out_meta_len = first_meta_len;
    return true;
}

static int find_slot_by_id(const c3_le_audio_bass_t *bass, uint8_t src_id)
{
    for (unsigned i = 0u; i < C3_LE_AUDIO_BASS_MAX_SLOTS; ++i) {
        if (bass->slots[i].occupied && bass->slots[i].src_id == src_id) {
            return (int)i;
        }
    }
    return -1;
}

static uint8_t alloc_slot(const c3_le_audio_bass_t *bass)
{
    for (uint8_t i = 0u; i < C3_LE_AUDIO_BASS_MAX_SLOTS; ++i) {
        if (!bass->slots[i].occupied) {
            return i;
        }
    }
    return 0u;
}

uint8_t c3_le_audio_bass_handle_cp(c3_le_audio_bass_t *bass,
                                   const uint8_t *data,
                                   size_t len,
                                   c3_le_audio_bass_action_t *out_action,
                                   uint8_t *out_slot)
{
    if (out_action) {
        *out_action = C3_LE_AUDIO_BASS_ACTION_NONE;
    }
    if (out_slot) {
        *out_slot = 0u;
    }
    if (!bass || !data || len < 1u) {
        return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
    }

    uint8_t op = data[0];
    switch (op) {
    case 0x00u: /* Remote Scan Stopped */
    case 0x01u: /* Remote Scan Started */
        if (len != 1u) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        bass->scanning_remote = (op == 0x01u);
        return 0u;

    case 0x02u: { /* Add Source */
        if (len < 16u) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        uint8_t addr_type = data[1];
        uint8_t adv_sid = data[8];
        uint8_t pa_sync_req = data[12];
        uint8_t num_sg = data[15];
        uint32_t bis_sync = 0u;
        const uint8_t *meta = NULL;
        uint8_t meta_len = 0u;
        if (addr_type > 1u || adv_sid > 0x0Fu || pa_sync_req > 2u ||
            !parse_subgroups(data + 16, len - 16u, num_sg, &bis_sync, &meta, &meta_len)) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }

        uint8_t slot_idx = alloc_slot(bass);
        c3_le_audio_bass_slot_t *s = &bass->slots[slot_idx];
        memset(s, 0, sizeof(*s));
        s->occupied = true;
        s->src_id = (uint8_t)(slot_idx + 1u);
        s->addr_type = addr_type;
        memcpy(s->addr, data + 2, 6u);
        s->adv_sid = adv_sid;
        s->broadcast_id = get_le24(data + 9);
        s->pa_sync_req = pa_sync_req;
        s->num_subgroups = num_sg ? 1u : 0u;
        s->bis_sync_req = bis_sync;
        s->pa_sync_state = (pa_sync_req == 0u) ? C3_LE_AUDIO_BASS_PA_NOT_SYNCED
                                               : C3_LE_AUDIO_BASS_PA_INFO_REQ;
        s->big_enc_state = C3_LE_AUDIO_BASS_ENC_NONE;
        if (meta && meta_len > 0u) {
            s->metadata_len = meta_len;
            memcpy(s->metadata, meta, meta_len);
        }
        if (out_slot) {
            *out_slot = slot_idx;
        }
        if (out_action) {
            *out_action = (pa_sync_req != 0u || bis_sync != 0u)
                              ? C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED
                              : C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED;
        }
        return 0u;
    }

    case 0x03u: { /* Modify Source */
        if (len < 6u) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        int idx = find_slot_by_id(bass, data[1]);
        if (idx < 0) {
            return C3_LE_AUDIO_BASS_ERR_BAD_SRC_ID;
        }
        uint8_t pa_sync_req = data[2];
        uint8_t num_sg = data[5];
        uint32_t bis_sync = 0u;
        const uint8_t *meta = NULL;
        uint8_t meta_len = 0u;
        if (pa_sync_req > 2u ||
            !parse_subgroups(data + 6, len - 6u, num_sg, &bis_sync, &meta, &meta_len)) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        c3_le_audio_bass_slot_t *s = &bass->slots[idx];
        s->pa_sync_req = pa_sync_req;
        if (num_sg > 0u) {
            s->num_subgroups = 1u;
            s->bis_sync_req = bis_sync;
            /* BASS 1.0: preserve existing metadata when Modify passes Metadata_Length = 0. */
            if (meta && meta_len > 0u) {
                s->metadata_len = meta_len;
                memcpy(s->metadata, meta, meta_len);
            }
        } else {
            s->num_subgroups = 0u;
            s->bis_sync_req = 0u;
            s->metadata_len = 0u;
        }
        if (out_slot) {
            *out_slot = (uint8_t)idx;
        }
        if (pa_sync_req == 0u && bis_sync == 0u) {
            s->pa_sync_state = C3_LE_AUDIO_BASS_PA_NOT_SYNCED;
            s->bis_sync_state = 0u;
            if (out_action) {
                *out_action = C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED;
            }
        } else {
            if (s->pa_sync_state == C3_LE_AUDIO_BASS_PA_NOT_SYNCED) {
                s->pa_sync_state = C3_LE_AUDIO_BASS_PA_INFO_REQ;
            }
            if (out_action) {
                *out_action = C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED;
            }
        }
        return 0u;
    }

    case 0x04u: { /* Set Broadcast_Code */
        if (len != 18u) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        int idx = find_slot_by_id(bass, data[1]);
        if (idx < 0) {
            return C3_LE_AUDIO_BASS_ERR_BAD_SRC_ID;
        }
        c3_le_audio_bass_slot_t *s = &bass->slots[idx];
        memcpy(s->bcode, data + 2, 16u);
        s->has_bcode = true;
        s->big_enc_state = C3_LE_AUDIO_BASS_ENC_DECRYPTING;
        if (out_slot) {
            *out_slot = (uint8_t)idx;
        }
        if (out_action) {
            *out_action = C3_LE_AUDIO_BASS_ACTION_BCODE_UPDATED;
        }
        return 0u;
    }

    case 0x05u: { /* Remove Source */
        if (len != 2u) {
            return C3_LE_AUDIO_ATT_ERR_INVALID_LEN;
        }
        int idx = find_slot_by_id(bass, data[1]);
        if (idx < 0) {
            return C3_LE_AUDIO_BASS_ERR_BAD_SRC_ID;
        }
        memset(&bass->slots[idx], 0, sizeof(bass->slots[idx]));
        if (out_slot) {
            *out_slot = (uint8_t)idx;
        }
        if (out_action) {
            *out_action = C3_LE_AUDIO_BASS_ACTION_SOURCE_REMOVED;
        }
        return 0u;
    }

    default:
        return C3_LE_AUDIO_BASS_ERR_BAD_OPCODE;
    }
}

size_t c3_le_audio_bass_encode_recv_state(const c3_le_audio_bass_t *bass,
                                          uint8_t slot,
                                          uint8_t *out,
                                          size_t cap)
{
    if (!bass || slot >= C3_LE_AUDIO_BASS_MAX_SLOTS) {
        return 0u;
    }
    const c3_le_audio_bass_slot_t *s = &bass->slots[slot];
    if (!s->occupied) {
        return 0u;
    }
    size_t extra_bad_code = (s->big_enc_state == C3_LE_AUDIO_BASS_ENC_BAD_CODE) ? 16u : 0u;
    size_t meta_bytes = s->num_subgroups ? (size_t)s->metadata_len : 0u;
    size_t sg_bytes = (size_t)s->num_subgroups * 5u + meta_bytes;
    size_t needed = 15u + extra_bad_code + sg_bytes;
    if (!out || cap < needed) {
        return 0u;
    }

    size_t pos = 0u;
    out[pos++] = s->src_id;
    out[pos++] = s->addr_type;
    memcpy(out + pos, s->addr, 6u);
    pos += 6u;
    out[pos++] = s->adv_sid;
    put_le24(out + pos, s->broadcast_id);
    pos += 3u;
    out[pos++] = s->pa_sync_state;
    out[pos++] = s->big_enc_state;
    if (extra_bad_code) {
        memcpy(out + pos, s->bad_code, 16u);
        pos += 16u;
    }
    out[pos++] = s->num_subgroups;
    for (unsigned g = 0u; g < s->num_subgroups; ++g) {
        put_le32(out + pos, s->bis_sync_state);
        pos += 4u;
        if (g == 0u && s->metadata_len > 0u) {
            out[pos++] = s->metadata_len;
            memcpy(out + pos, s->metadata, s->metadata_len);
            pos += s->metadata_len;
        } else {
            out[pos++] = 0u;
        }
    }
    return pos;
}

bool c3_le_audio_bass_set_state(c3_le_audio_bass_t *bass,
                                uint8_t slot,
                                uint8_t pa_sync_state,
                                uint8_t big_enc_state,
                                uint32_t bis_sync_state)
{
    if (!bass || slot >= C3_LE_AUDIO_BASS_MAX_SLOTS || !bass->slots[slot].occupied) {
        return false;
    }
    bass->slots[slot].pa_sync_state = pa_sync_state;
    bass->slots[slot].big_enc_state = big_enc_state;
    bass->slots[slot].bis_sync_state = bis_sync_state;
    return true;
}

bool c3_le_audio_bass_set_bad_code(c3_le_audio_bass_t *bass,
                                   uint8_t slot,
                                   const uint8_t bad_code[16])
{
    if (!bass || slot >= C3_LE_AUDIO_BASS_MAX_SLOTS || !bass->slots[slot].occupied || !bad_code) {
        return false;
    }
    memcpy(bass->slots[slot].bad_code, bad_code, 16u);
    bass->slots[slot].big_enc_state = C3_LE_AUDIO_BASS_ENC_BAD_CODE;
    return true;
}

uint32_t c3_le_audio_bass_resolve_bis_bitfield(uint32_t bis_sync_req,
                                               uint8_t num_bis_avail,
                                               uint8_t max_channels,
                                               uint8_t *out_num_bis)
{
    if (out_num_bis) {
        *out_num_bis = 0u;
    }
    if (num_bis_avail == 0u || max_channels == 0u) {
        return 0u;
    }

    if (bis_sync_req == 0u || bis_sync_req == C3_LE_AUDIO_BASS_NO_PREF) {
        if (max_channels >= 2u && num_bis_avail >= 2u) {
            if (out_num_bis) {
                *out_num_bis = 2u;
            }
            return 0x03u;
        }
        if (out_num_bis) {
            *out_num_bis = 1u;
        }
        return 0x01u;
    }

    uint32_t avail_mask = (num_bis_avail == 1u) ? 0x01u : 0x03u;
    uint32_t masked = bis_sync_req & avail_mask;
    if (max_channels >= 2u && masked == 0x03u) {
        if (out_num_bis) {
            *out_num_bis = 2u;
        }
        return 0x03u;
    }
    if (masked & 0x01u) {
        if (out_num_bis) {
            *out_num_bis = 1u;
        }
        return 0x01u;
    }
    if (masked & 0x02u) {
        if (out_num_bis) {
            *out_num_bis = 1u;
        }
        return 0x02u;
    }
    return 0u;
}

const uint8_t *c3_le_audio_pacs_sink_pac(size_t *out_len)
{
    /* 1 LC3 PAC record: 16/24/32/48 kHz, 10 ms, 1..2 ch, 40..155 octets, max 1 frame/SDU */
    static const uint8_t pac[] = {
        0x01,                               /* Number of PAC records */
        0x06, 0x00, 0x00, 0x00, 0x00,       /* Codec ID: LC3 (0x06), CID=0, VID=0 */
        0x13,                               /* Codec Specific Capabilities len = 19 */
        0x03, 0x01, 0xB4, 0x00,             /* Sampling Freq: 16k | 24k | 32k | 48k */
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

const uint8_t *c3_le_audio_pacs_sink_locations(size_t *out_len)
{
    static const uint8_t loc[4] = {0x03u, 0x00u, 0x00u, 0x00u}; /* FL | FR */
    if (out_len) {
        *out_len = sizeof(loc);
    }
    return loc;
}

const uint8_t *c3_le_audio_pacs_contexts(size_t *out_len)
{
    static const uint8_t ctx[4] = {0x07u, 0x00u, 0x00u, 0x00u}; /* Sink: Unspec|Conv|Media */
    if (out_len) {
        *out_len = sizeof(ctx);
    }
    return ctx;
}

const uint8_t *c3_le_audio_tmas_role_bytes(size_t *out_len)
{
    static const uint8_t role[2] = {
        (uint8_t)(C3_LE_AUDIO_TMAP_ROLE_BMR & 0xFFu),
        (uint8_t)((C3_LE_AUDIO_TMAP_ROLE_BMR >> 8) & 0xFFu),
    };
    if (out_len) {
        *out_len = sizeof(role);
    }
    return role;
}
