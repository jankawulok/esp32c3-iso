#include "c3_cis_pdu.h"

enum {
    CIS_PDU_HEADER_SIZE = 2,
    CIS_PDU_LLID_MASK = 0x03,
    CIS_PDU_NESN_MASK = 0x04,
    CIS_PDU_SN_MASK = 0x08,
    CIS_PDU_CIE_MASK = 0x10,
    CIS_PDU_RFU_MASK = 0xa0,
    CIS_PDU_NPI_MASK = 0x40,
    CIS_PDU_NPI_SHIFT = 6,
};

c3_cis_pdu_result_t c3_cis_pdu_decode(const uint8_t *pdu, size_t pdu_length,
                                      c3_cis_pdu_view_t *view)
{
    c3_cis_pdu_view_t decoded;
    uint8_t header;

    if (pdu == NULL || view == NULL) {
        return C3_CIS_PDU_BAD_ARGUMENT;
    }
    if (pdu_length < CIS_PDU_HEADER_SIZE) {
        return C3_CIS_PDU_SHORT_HEADER;
    }

    header = pdu[0];
    decoded.llid = header & CIS_PDU_LLID_MASK;
    decoded.nesn = (header & CIS_PDU_NESN_MASK) != 0u;
    decoded.sn = (header & CIS_PDU_SN_MASK) != 0u;
    decoded.cie = (header & CIS_PDU_CIE_MASK) != 0u;
    decoded.npi = (header & CIS_PDU_NPI_MASK) >> CIS_PDU_NPI_SHIFT;
    decoded.rfu = header & CIS_PDU_RFU_MASK;
    decoded.length = pdu[1];
    decoded.payload = pdu + CIS_PDU_HEADER_SIZE;

    if ((size_t)decoded.length != pdu_length - CIS_PDU_HEADER_SIZE) {
        return C3_CIS_PDU_LENGTH_MISMATCH;
    }
    if (decoded.npi != 0u) {
        if (decoded.length != 0u) {
            return C3_CIS_PDU_BAD_NULL_LENGTH;
        }
    } else if (decoded.llid == 3u) {
        return C3_CIS_PDU_RESERVED_LLID;
    }

    *view = decoded;
    return C3_CIS_PDU_OK;
}
