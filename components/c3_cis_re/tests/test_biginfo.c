#include <assert.h>
#include "c3_biginfo.h"
int main(void)
{
    /* Hand-authored wire vector:30ms offset,10ms ISO,one BIS,2M,37byte SDU. */
    const uint8_t vector[33] = {
        0xe8,0x03,0x04,0x08,0x21,0,0,0,0,0,0x10,37,0,
        0x36,0x3e,0xda,0x57,0x10,0x27,0x50,0x02,0xc0,0x64,
        0xff,0xff,0xff,0xff,0x3f,0x89,0x67,0x45,0x23,0x01
    };
    c3_biginfo_t info;
    assert(c3_biginfo_decode(vector, sizeof vector, &info) == C3_BIGINFO_OK);
    assert(info.offset == 1000 && info.offset_units == 0 && info.iso_interval == 8);
    assert(info.num_bis == 1 && info.nse == 1 && info.bn == 1 && info.irc == 1);
    assert(info.pto == 0 && info.sub_interval_us == 0 && info.bis_spacing_us == 0);
    assert(info.seed_access_address == 0x57da3e36 && info.base_crc_init == 0x64c0);
    assert(info.sdu_interval_us == 10000 && info.max_sdu == 37 && info.max_pdu == 37);
    assert(info.phy == 1 && info.channel_map[4] == 0x1f && info.framed == 0);
    assert(info.payload_count == UINT64_C(0x123456789));
    /* Real MT7925 BIGInfo captured by C3 periodic RX, 2026-09-30.
     * HCI independently reports ISO=8, NSE=3, BN=1, IRC=3, MaxPDU=40. */
    const uint8_t live[33] = {
        0x53,0x00,0x04,0x08,0x23,0x62,0x01,0x00,0x26,0x04,0x30,
        0x28,0x00,0x8c,0x21,0xc5,0x68,0x10,0x27,0x80,0x02,0x79,
        0xff,0xff,0xff,0xff,0xff,0x3f,0x39,0x0c,0x00,0x00,0x00
    };
    assert(c3_biginfo_decode(live, sizeof live, &info) == C3_BIGINFO_OK);
    assert(info.offset == 83 && info.offset_units == 0);
    assert(info.iso_interval == 8 && info.num_bis == 1 && info.nse == 3);
    assert(info.bn == 1 && info.irc == 3 && info.max_pdu == 40);
    assert(info.max_sdu == 40 && info.phy == 1 && info.sdu_interval_us == 10000);
    uint8_t maximum[33];
    for (unsigned i = 0; i < sizeof maximum; ++i) maximum[i] = 0xff;
    assert(c3_biginfo_decode(maximum, sizeof maximum, &info) == C3_BIGINFO_OK);
    assert(info.payload_count == UINT64_C(0x7fffffffff) && info.framed == 1);
    assert(info.sub_interval_us == 0xfffff && info.max_sdu == 0xfff);
    assert(c3_biginfo_decode(vector, 32, &info) == C3_BIGINFO_BAD_LENGTH);
    uint8_t encrypted[57] = {0};
    assert(c3_biginfo_decode(encrypted, sizeof encrypted, &info) == C3_BIGINFO_ENCRYPTED_UNSUPPORTED);
    assert(c3_biginfo_decode(NULL, 0, &info) == C3_BIGINFO_BAD_ARGUMENT);
    uint32_t aa, crc;
    /* Core's published BIS1 diversifier example is0xFD060000. */
    assert(c3_biginfo_radio_parameters(0x12345678, 0x9c64, 1, &aa, &crc));
    assert(aa == (0x12345678u ^ 0xfd060000u) && crc == 0x9c6401);
    assert(c3_biginfo_radio_parameters(0x12345678, 0x9c64, 0, &aa, &crc));
    assert(aa == (0x12345678u ^ 0x02a40000u) && crc == 0x9c6400);
    assert(!c3_biginfo_radio_parameters(0, 0, 32, &aa, &crc));
    return 0;
}
