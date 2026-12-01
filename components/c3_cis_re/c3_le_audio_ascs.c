#include "c3_le_audio_ascs.h"

#include <string.h>

static uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t get_le24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_le24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
}

void c3_ascs_init(c3_ascs_server_t *srv)
{
    if (!srv) {
        return;
    }
    memset(srv, 0, sizeof(*srv));
    for (uint8_t i = 0u; i < C3_ASCS_MAX_ASES; ++i) {
        srv->ases[i].ase_id = (uint8_t)(i + 1u);
        srv->ases[i].state = C3_ASCS_STATE_IDLE;
    }
}

static int find_ase(const c3_ascs_server_t *srv, uint8_t ase_id)
{
    for (uint8_t i = 0u; i < C3_ASCS_MAX_ASES; ++i) {
        if (srv->ases[i].ase_id == ase_id) {
            return (int)i;
        }
    }
    return -1;
}

static size_t write_single_rsp(uint8_t *rsp_out,
                               size_t rsp_cap,
                               uint8_t op,
                               uint8_t ase_id,
                               uint8_t rsp_code,
                               uint8_t reason)
{
    if (!rsp_out || rsp_cap < 5u) {
        return 0u;
    }
    rsp_out[0] = op;
    rsp_out[1] = 1u;
    rsp_out[2] = ase_id;
    rsp_out[3] = rsp_code;
    rsp_out[4] = reason;
    return 5u;
}

size_t c3_ascs_handle_cp(c3_ascs_server_t *srv,
                         const uint8_t *data,
                         size_t len,
                         uint8_t *rsp_out,
                         size_t rsp_cap,
                         uint8_t *out_changed_mask)
{
    if (out_changed_mask) {
        *out_changed_mask = 0u;
    }
    if (!srv || !data || len < 2u || !rsp_out || rsp_cap < 5u) {
        return write_single_rsp(rsp_out, rsp_cap, data && len ? data[0] : 0u,
                                0u, C3_ASCS_RSP_INVALID_LENGTH, 0u);
    }

    uint8_t op = data[0];
    uint8_t num_ases = data[1];
    if (op < C3_ASCS_OP_CONFIG_CODEC || op > C3_ASCS_OP_RELEASE) {
        return write_single_rsp(rsp_out, rsp_cap, op, 0u,
                                C3_ASCS_RSP_UNSUPPORTED_OPCODE, 0u);
    }
    if (num_ases == 0u || num_ases > C3_ASCS_MAX_ASES || rsp_cap < (size_t)(2u + 3u * num_ases)) {
        return write_single_rsp(rsp_out, rsp_cap, op, 0u,
                                C3_ASCS_RSP_INVALID_LENGTH, 0u);
    }

    rsp_out[0] = op;
    rsp_out[1] = num_ases;
    size_t pos = 2u;
    size_t rpos = 2u;

    for (uint8_t entry = 0u; entry < num_ases; ++entry) {
        if (pos >= len) {
            return write_single_rsp(rsp_out, rsp_cap, op, 0u,
                                    C3_ASCS_RSP_INVALID_LENGTH, 0u);
        }
        uint8_t ase_id = data[pos++];
        int idx = find_ase(srv, ase_id);
        uint8_t code = C3_ASCS_RSP_SUCCESS;
        uint8_t reason = 0u;

        switch (op) {
        case C3_ASCS_OP_CONFIG_CODEC: {
            if (pos + 8u > len) {
                return write_single_rsp(rsp_out, rsp_cap, op, ase_id,
                                        C3_ASCS_RSP_INVALID_LENGTH, 0u);
            }
            uint8_t target_latency = data[pos++];
            uint8_t target_phy = data[pos++];
            const uint8_t *codec_id = data + pos;
            pos += 5u;
            uint8_t cfg_len = data[pos++];
            if (pos + cfg_len > len || cfg_len > C3_ASCS_MAX_CODEC_CFG) {
                return write_single_rsp(rsp_out, rsp_cap, op, ase_id,
                                        C3_ASCS_RSP_INVALID_LENGTH, 0u);
            }
            const uint8_t *cfg = data + pos;
            pos += cfg_len;
            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else if (target_latency < 1u || target_latency > 3u ||
                       target_phy < 1u || target_phy > 3u) {
                code = C3_ASCS_RSP_INVALID_CFG_PARAM_VALUE;
            } else {
                c3_ascs_ase_t *a = &srv->ases[idx];
                if (a->state != C3_ASCS_STATE_IDLE &&
                    a->state != C3_ASCS_STATE_CODEC_CONFIGURED &&
                    a->state != C3_ASCS_STATE_QOS_CONFIGURED) {
                    code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
                } else {
                    a->target_latency = target_latency;
                    a->target_phy = target_phy;
                    memcpy(a->codec_id, codec_id, 5u);
                    a->codec_cfg_len = cfg_len;
                    if (cfg_len > 0u) {
                        memcpy(a->codec_cfg, cfg, cfg_len);
                    }
                    a->state = C3_ASCS_STATE_CODEC_CONFIGURED;
                }
            }
            break;
        }

        case C3_ASCS_OP_CONFIG_QOS: {
            if (pos + 15u > len) {
                return write_single_rsp(rsp_out, rsp_cap, op, ase_id,
                                        C3_ASCS_RSP_INVALID_LENGTH, 0u);
            }
            uint8_t cig_id = data[pos++];
            uint8_t cis_id = data[pos++];
            uint32_t sdu_itvl = get_le24(data + pos);
            pos += 3u;
            uint8_t framing = data[pos++];
            uint8_t phy = data[pos++];
            uint16_t max_sdu = get_le16(data + pos);
            pos += 2u;
            uint8_t rtn = data[pos++];
            uint16_t max_lat = get_le16(data + pos);
            pos += 2u;
            uint32_t pres_delay = get_le24(data + pos);
            pos += 3u;

            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else if (framing > 1u || phy == 0u || max_sdu == 0u) {
                code = C3_ASCS_RSP_INVALID_CFG_PARAM_VALUE;
            } else {
                c3_ascs_ase_t *a = &srv->ases[idx];
                if (a->state != C3_ASCS_STATE_CODEC_CONFIGURED &&
                    a->state != C3_ASCS_STATE_QOS_CONFIGURED) {
                    code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
                } else {
                    a->cig_id = cig_id;
                    a->cis_id = cis_id;
                    a->sdu_interval_us = sdu_itvl;
                    a->framing = framing;
                    a->phy = phy;
                    a->max_sdu = max_sdu;
                    a->rtn = rtn;
                    a->max_latency_ms = max_lat;
                    a->pres_delay_us = pres_delay;
                    a->state = C3_ASCS_STATE_QOS_CONFIGURED;
                }
            }
            break;
        }

        case C3_ASCS_OP_ENABLE:
        case C3_ASCS_OP_UPDATE_METADATA: {
            if (pos >= len) {
                return write_single_rsp(rsp_out, rsp_cap, op, ase_id,
                                        C3_ASCS_RSP_INVALID_LENGTH, 0u);
            }
            uint8_t meta_len = data[pos++];
            if (pos + meta_len > len || meta_len > C3_ASCS_MAX_META) {
                return write_single_rsp(rsp_out, rsp_cap, op, ase_id,
                                        C3_ASCS_RSP_INVALID_LENGTH, 0u);
            }
            const uint8_t *meta = data + pos;
            pos += meta_len;
            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else {
                c3_ascs_ase_t *a = &srv->ases[idx];
                bool valid = (op == C3_ASCS_OP_ENABLE)
                                 ? (a->state == C3_ASCS_STATE_QOS_CONFIGURED)
                                 : (a->state == C3_ASCS_STATE_ENABLING ||
                                    a->state == C3_ASCS_STATE_STREAMING);
                if (!valid) {
                    code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
                } else {
                    a->metadata_len = meta_len;
                    if (meta_len > 0u) {
                        memcpy(a->metadata, meta, meta_len);
                    }
                    if (op == C3_ASCS_OP_ENABLE) {
                        a->state = C3_ASCS_STATE_ENABLING;
                    }
                }
            }
            break;
        }

        case C3_ASCS_OP_RECEIVER_START_READY:
            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else if (srv->ases[idx].state != C3_ASCS_STATE_ENABLING) {
                code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
            } else {
                srv->ases[idx].state = C3_ASCS_STATE_STREAMING;
            }
            break;

        case C3_ASCS_OP_DISABLE:
            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else if (srv->ases[idx].state != C3_ASCS_STATE_ENABLING &&
                       srv->ases[idx].state != C3_ASCS_STATE_STREAMING) {
                code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
            } else {
                /* Sink transitions directly from Streaming/Enabling to QoS Configured on Disable. */
                srv->ases[idx].state = C3_ASCS_STATE_QOS_CONFIGURED;
            }
            break;

        case C3_ASCS_OP_RECEIVER_STOP_READY:
            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else if (srv->ases[idx].state != C3_ASCS_STATE_DISABLING) {
                code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
            } else {
                srv->ases[idx].state = C3_ASCS_STATE_QOS_CONFIGURED;
            }
            break;

        case C3_ASCS_OP_RELEASE:
            if (idx < 0) {
                code = C3_ASCS_RSP_INVALID_ASE_ID;
            } else if (srv->ases[idx].state == C3_ASCS_STATE_IDLE) {
                code = C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION;
            } else {
                uint8_t saved_id = srv->ases[idx].ase_id;
                memset(&srv->ases[idx], 0, sizeof(srv->ases[idx]));
                srv->ases[idx].ase_id = saved_id;
                srv->ases[idx].state = C3_ASCS_STATE_IDLE;
            }
            break;

        default:
            code = C3_ASCS_RSP_UNSUPPORTED_OPCODE;
            break;
        }

        if (code == C3_ASCS_RSP_SUCCESS && idx >= 0 && out_changed_mask) {
            *out_changed_mask |= (uint8_t)(1u << (unsigned)idx);
        }
        rsp_out[rpos++] = ase_id;
        rsp_out[rpos++] = code;
        rsp_out[rpos++] = reason;
    }

    if (pos != len) {
        return write_single_rsp(rsp_out, rsp_cap, op, 0u,
                                C3_ASCS_RSP_INVALID_LENGTH, 0u);
    }
    return rpos;
}

size_t c3_ascs_encode_ase_state(const c3_ascs_server_t *srv,
                                uint8_t ase_index,
                                uint8_t *out,
                                size_t cap)
{
    if (!srv || ase_index >= C3_ASCS_MAX_ASES || !out || cap < 2u) {
        return 0u;
    }
    const c3_ascs_ase_t *a = &srv->ases[ase_index];
    size_t pos = 0u;
    out[pos++] = a->ase_id;
    out[pos++] = (uint8_t)a->state;

    if (a->state == C3_ASCS_STATE_CODEC_CONFIGURED) {
        size_t need = 2u + 23u + (size_t)a->codec_cfg_len;
        if (cap < need) {
            return 0u;
        }
        out[pos++] = 0x03u; /* Supported_Framing: unframed */
        out[pos++] = 0x02u; /* Preferred_PHY: 2M */
        out[pos++] = a->rtn ? a->rtn : 2u;
        put_le16(out + pos, a->max_latency_ms ? a->max_latency_ms : 20u);
        pos += 2u;
        put_le24(out + pos, 10000u); /* Pres_Delay_Min */
        pos += 3u;
        put_le24(out + pos, 40000u); /* Pres_Delay_Max */
        pos += 3u;
        put_le24(out + pos, 10000u); /* Preferred_Pres_Delay_Min */
        pos += 3u;
        put_le24(out + pos, 40000u); /* Preferred_Pres_Delay_Max */
        pos += 3u;
        memcpy(out + pos, a->codec_id, 5u);
        pos += 5u;
        out[pos++] = a->codec_cfg_len;
        if (a->codec_cfg_len > 0u) {
            memcpy(out + pos, a->codec_cfg, a->codec_cfg_len);
            pos += a->codec_cfg_len;
        }
    } else if (a->state == C3_ASCS_STATE_QOS_CONFIGURED) {
        if (cap < 17u) {
            return 0u;
        }
        out[pos++] = a->cig_id;
        out[pos++] = a->cis_id;
        put_le24(out + pos, a->sdu_interval_us);
        pos += 3u;
        out[pos++] = a->framing;
        out[pos++] = a->phy;
        put_le16(out + pos, a->max_sdu);
        pos += 2u;
        out[pos++] = a->rtn;
        put_le16(out + pos, a->max_latency_ms);
        pos += 2u;
        put_le24(out + pos, a->pres_delay_us);
        pos += 3u;
    } else if (a->state == C3_ASCS_STATE_ENABLING ||
               a->state == C3_ASCS_STATE_STREAMING ||
               a->state == C3_ASCS_STATE_DISABLING) {
        if (cap < 5u + (size_t)a->metadata_len) {
            return 0u;
        }
        out[pos++] = a->cig_id;
        out[pos++] = a->cis_id;
        out[pos++] = a->metadata_len;
        if (a->metadata_len > 0u) {
            memcpy(out + pos, a->metadata, a->metadata_len);
            pos += a->metadata_len;
        }
    }
    return pos;
}
