#include "c3_cis_pdu.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

int main(void)
{
    c3_cis_pdu_view_t view = { 0 };
    const uint8_t data_pdu[] = { 0x1c, 0x03, 0x12, 0x34, 0x56 };
    const uint8_t encrypted_data_pdu[] = { 0x00, 0x04, 0xa1, 0xa2, 0xa3, 0xa4 };
    const uint8_t null_pdu[] = { 0x40, 0x00 };
    const uint8_t null_with_rfu[] = { 0x7d, 0x00 };
    const uint8_t bad_null[] = { 0x40, 0x01, 0x55 };
    const uint8_t bad_llid[] = { 0x03, 0x00 };
    const uint8_t short_pdu[] = { 0x00 };

    assert(c3_cis_pdu_decode(data_pdu, sizeof(data_pdu), &view) == C3_CIS_PDU_OK);
    assert(view.llid == 0u && view.nesn == 1u && view.sn == 1u);
    assert(view.cie == 1u && view.npi == 0u && view.rfu == 0u);
    assert(view.length == 3u && view.payload == &data_pdu[2]);
    assert(view.payload[0] == 0x12u && view.payload[2] == 0x56u);

    /* Parser leaves MIC bytes in the borrowed wire payload for a later crypto layer. */
    assert(c3_cis_pdu_decode(encrypted_data_pdu, sizeof(encrypted_data_pdu), &view) ==
           C3_CIS_PDU_OK);
    assert(view.length == 4u && view.payload == &encrypted_data_pdu[2]);

    assert(c3_cis_pdu_decode(null_pdu, sizeof(null_pdu), &view) == C3_CIS_PDU_OK);
    assert(view.npi == 1u && view.length == 0u && view.payload == &null_pdu[2]);
    /* LLID/SN are RFU for Null PDUs; preserve rather than reinterpret them. */
    assert(c3_cis_pdu_decode(null_with_rfu, sizeof(null_with_rfu), &view) == C3_CIS_PDU_OK);
    assert(view.npi == 1u && view.length == 0u);

    assert(c3_cis_pdu_decode(bad_null, sizeof(bad_null), &view) == C3_CIS_PDU_BAD_NULL_LENGTH);
    assert(c3_cis_pdu_decode(bad_llid, sizeof(bad_llid), &view) == C3_CIS_PDU_RESERVED_LLID);
    assert(c3_cis_pdu_decode(short_pdu, sizeof(short_pdu), &view) == C3_CIS_PDU_SHORT_HEADER);
    assert(c3_cis_pdu_decode(data_pdu, sizeof(data_pdu) - 1u, &view) ==
           C3_CIS_PDU_LENGTH_MISMATCH);
    assert(c3_cis_pdu_decode(NULL, 0u, &view) == C3_CIS_PDU_BAD_ARGUMENT);
    assert(c3_cis_pdu_decode(data_pdu, sizeof(data_pdu), NULL) == C3_CIS_PDU_BAD_ARGUMENT);
    return 0;
}
