#include "c3_biginfo.h"
#include <string.h>
#if defined(ESP_PLATFORM) && defined(__riscv)
#include "esp_attr.h"
#define C3_BIGINFO_IRAM IRAM_ATTR
#else
#define C3_BIGINFO_IRAM
#endif

#define C3_BIGINFO_HS_MASK 0x0fffffffu
#define C3_BIGINFO_PCNT_MASK ((UINT64_C(1) << 39) - 1u)

bool C3_BIGINFO_IRAM c3_biginfo_radio_parameters(uint32_t seed, uint16_t base_crc, uint8_t number,
                                                 uint32_t *access_address, uint32_t *crc_init)
{
    if (number > 31u || access_address == NULL || crc_init == NULL) return false;
    /* Core Vol6 PartB2.1.2 diversifier, and3.1.1 CRC initialization. */
    uint32_t d = (35u * number + 42u) & 127u;
    uint32_t word = ((d & 1u) ? 0xfc000000u : 0u) |
                    ((d & 2u) ? 0x02800000u : 0u) |
                    ((d & 64u) ? 0x01000000u : 0u) |
                    ((d & 32u) ? 0x00200000u : 0u) |
                    ((d & 16u) ? 0x00100000u : 0u) |
                    ((d & 8u) ? 0x00040000u : 0u) |
                    ((d & 4u) ? 0x00020000u : 0u);
    *access_address = seed ^ word;
    *crc_init = ((uint32_t)base_crc << 8) | number;
    return true;
}

/* Core Vol6 PartB4.4.6.11; bit offsets cross-checked against Zephyr pdu_big_info.
 * Never casts a byte buffer to a packed/native struct. Task/configuration use. */
static uint32_t bits(const uint8_t *data, unsigned first, unsigned count)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i)
        value |= (uint32_t)((data[(first + i) / 8u] >> ((first + i) % 8u)) & 1u) << i;
    return value;
}
c3_biginfo_result_t c3_biginfo_decode(const uint8_t *data, size_t length,
                                    c3_biginfo_t *info)
{
    if (data == NULL || info == NULL) return C3_BIGINFO_BAD_ARGUMENT;
    if (length == 57u) return C3_BIGINFO_ENCRYPTED_UNSUPPORTED;
    if (length != 33u) return C3_BIGINFO_BAD_LENGTH;
    c3_biginfo_t decoded = {0};
    decoded.offset = bits(data, 0, 14);
    decoded.offset_units = bits(data, 14, 1);
    decoded.iso_interval = bits(data, 15, 12);
    decoded.num_bis = bits(data, 27, 5);
    decoded.nse = bits(data, 32, 5);
    decoded.bn = bits(data, 37, 3);
    decoded.sub_interval_us = bits(data, 40, 20);
    decoded.pto = bits(data, 60, 4);
    decoded.bis_spacing_us = bits(data, 64, 20);
    decoded.irc = bits(data, 84, 4);
    decoded.max_pdu = data[11];
    decoded.raw_octet12 = data[12]; /* Preserve; do not guess newer mode/RFU semantics. */
    decoded.seed_access_address = bits(data, 104, 32);
    decoded.sdu_interval_us = bits(data, 136, 20);
    decoded.max_sdu = bits(data, 156, 12);
    decoded.base_crc_init = bits(data, 168, 16);
    for (unsigned i = 0; i < 5u; ++i) decoded.channel_map[i] = data[23u + i];
    decoded.channel_map[4] &= 0x1fu;
    decoded.phy = data[27] >> 5; /* BIGInfo0=1M,1=2M,2=Coded; not HCI PHY numbering. */
    decoded.payload_count = (uint64_t)bits(data, 224, 32) |
                            ((uint64_t)bits(data, 256, 7) << 32);
    decoded.framed = data[32] >> 7;
    *info = decoded;
    return C3_BIGINFO_OK;
}

bool c3_biginfo_same_transport(const c3_biginfo_t *a,const c3_biginfo_t *b)
{
    return a && b && a->seed_access_address==b->seed_access_address &&
        a->base_crc_init==b->base_crc_init && a->iso_interval==b->iso_interval &&
        a->max_sdu==b->max_sdu && a->num_bis==b->num_bis && a->nse==b->nse &&
        a->bn==b->bn && a->pto==b->pto && a->irc==b->irc && a->max_pdu==b->max_pdu &&
        a->phy==b->phy && a->framed==b->framed && a->sub_interval_us==b->sub_interval_us &&
        a->bis_spacing_us==b->bis_spacing_us && a->sdu_interval_us==b->sdu_interval_us;
}
bool c3_biginfo_not_older(const c3_biginfo_t *previous,const c3_biginfo_t *next)
{
    const uint64_t mask=(UINT64_C(1)<<39)-1u;
    return c3_biginfo_same_transport(previous,next) &&
        previous->payload_count<=mask && next->payload_count<=mask &&
        ((next->payload_count-previous->payload_count)&mask)<(UINT64_C(1)<<38);
}

static void C3_BIGINFO_IRAM put_bits(uint8_t *data, unsigned first, unsigned count, uint32_t value)
{
    for (unsigned i = 0; i < count; ++i) {
        if ((value >> i) & 1u) {
            data[(first + i) / 8u] |= (uint8_t)(1u << ((first + i) % 8u));
        }
    }
}

c3_biginfo_result_t C3_BIGINFO_IRAM c3_biginfo_encode(const c3_biginfo_t *info,
                                                      uint8_t out[33])
{
    if (info == NULL || out == NULL) return C3_BIGINFO_BAD_ARGUMENT;
    if (info->offset >= 16384u || info->offset_units > 1u ||
        info->iso_interval >= 4096u || info->num_bis > 31u ||
        info->nse > 31u || info->bn > 7u ||
        info->sub_interval_us >= (1u << 20) || info->pto > 15u ||
        info->bis_spacing_us >= (1u << 20) || info->irc > 15u ||
        info->sdu_interval_us >= (1u << 20) || info->max_sdu >= 4096u ||
        (info->channel_map[4] & 0xe0u) != 0u ||
        info->phy > 2u || info->framed > 1u ||
        info->payload_count > C3_BIGINFO_PCNT_MASK) {
        return C3_BIGINFO_BAD_ARGUMENT;
    }

    memset(out, 0, 33u);
    put_bits(out, 0, 14, info->offset);
    put_bits(out, 14, 1, info->offset_units);
    put_bits(out, 15, 12, info->iso_interval);
    put_bits(out, 27, 5, info->num_bis);
    put_bits(out, 32, 5, info->nse);
    put_bits(out, 37, 3, info->bn);
    put_bits(out, 40, 20, info->sub_interval_us);
    put_bits(out, 60, 4, info->pto);
    put_bits(out, 64, 20, info->bis_spacing_us);
    put_bits(out, 84, 4, info->irc);
    out[11] = info->max_pdu;
    out[12] = info->raw_octet12;
    put_bits(out, 104, 32, info->seed_access_address);
    put_bits(out, 136, 20, info->sdu_interval_us);
    put_bits(out, 156, 12, info->max_sdu);
    put_bits(out, 168, 16, info->base_crc_init);
    for (unsigned i = 0; i < 4u; ++i) {
        out[23u + i] = info->channel_map[i];
    }
    out[27] = (uint8_t)((info->channel_map[4] & 0x1fu) | ((info->phy & 0x07u) << 5));
    put_bits(out, 224, 32, (uint32_t)(info->payload_count & 0xffffffffu));
    put_bits(out, 256, 7, (uint32_t)((info->payload_count >> 32) & 0x7fu));
    out[32] |= (uint8_t)((info->framed & 1u) << 7);
    return C3_BIGINFO_OK;
}

c3_biginfo_result_t C3_BIGINFO_IRAM c3_biginfo_encode_ad(const c3_biginfo_t *info,
                                                         uint8_t out[35])
{
    if (info == NULL || out == NULL) return C3_BIGINFO_BAD_ARGUMENT;
    c3_biginfo_result_t rc = c3_biginfo_encode(info, out + 2);
    if (rc != C3_BIGINFO_OK) return rc;
    out[0] = 0x22u; /* Length: 1 byte AD Type + 33 bytes BIGInfo */
    out[1] = 0x2cu; /* AD Type: BIGInfo */
    return C3_BIGINFO_OK;
}

bool C3_BIGINFO_IRAM c3_biginfo_compute_offset(uint32_t pa_tx_hs,
                                               uint32_t *big_anchor_hs,
                                               uint64_t *payload_count,
                                               uint16_t iso_interval_units,
                                               uint16_t *out_offset,
                                               uint8_t *out_units)
{
    if (!big_anchor_hs || !payload_count || !out_offset || !out_units ||
        iso_interval_units == 0u || iso_interval_units >= 4096u) {
        return false;
    }
    const uint32_t pa = pa_tx_hs & C3_BIGINFO_HS_MASK;
    uint32_t anchor = *big_anchor_hs & C3_BIGINFO_HS_MASK;
    uint64_t pcnt = *payload_count & C3_BIGINFO_PCNT_MASK;
    const uint32_t iso_step_hs = (uint32_t)iso_interval_units * 4u;

    /* Advance past pa_tx_hs + 2 HS (625 us > 600 us Core Spec minimum offset). */
    uint32_t delta_hs = (anchor - pa) & C3_BIGINFO_HS_MASK;
    for (unsigned step = 0u; step < 1024u && (delta_hs >= 0x08000000u || delta_hs < 2u); ++step) {
        anchor = (anchor + iso_step_hs) & C3_BIGINFO_HS_MASK;
        pcnt = (pcnt + 1u) & C3_BIGINFO_PCNT_MASK;
        delta_hs = (anchor - pa) & C3_BIGINFO_HS_MASK;
    }
    if (delta_hs >= 0x08000000u || delta_hs < 2u) {
        return false;
    }

    uint64_t delta_us = ((uint64_t)delta_hs * 625u) / 2u;
    if (delta_us < 491460u) {
        *out_units = 0u;
        *out_offset = (uint16_t)(delta_us / 30u);
    } else if (delta_us < 4915200u) {
        *out_units = 1u;
        *out_offset = (uint16_t)(delta_us / 300u);
    } else {
        return false;
    }

    *big_anchor_hs = anchor;
    *payload_count = pcnt;
    return true;
}
