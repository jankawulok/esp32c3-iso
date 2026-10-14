#include "c3_biginfo.h"

bool c3_biginfo_radio_parameters(uint32_t seed, uint16_t base_crc, uint8_t number,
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
