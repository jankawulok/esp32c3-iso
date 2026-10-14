#include "c3_bis_pdu.h"

/* Core Vol6 PartB 2.6.2; independently matched to Zephyr pdu_bis. */
void c3_bis_header_decode(uint16_t raw, c3_bis_header_t *header)
{
    if (header == NULL) return;
    header->llid = raw & 3u;
    header->cssn = (raw >> 2) & 7u;
    header->cstf = (raw >> 5) & 1u;
    header->rfu = (raw >> 6) & 3u;
    header->length = raw >> 8;
}
c3_bis_pdu_result_t c3_bis_pdu_decode(const uint8_t *pdu, size_t length,
                                    c3_bis_pdu_view_t *view)
{
    if (pdu == NULL || view == NULL) return C3_BIS_PDU_BAD_ARGUMENT;
    if (length < 2u) return C3_BIS_PDU_SHORT_HEADER;
    if ((size_t)pdu[1] != length - 2u) return C3_BIS_PDU_LENGTH_MISMATCH;
    c3_bis_header_decode((uint16_t)pdu[0] | ((uint16_t)pdu[1] << 8), &view->header);
    view->payload = pdu + 2u;
    return C3_BIS_PDU_OK;
}

bool c3_bis_header_is_unframed_audio(const c3_bis_header_t *header)
{
    return header && header->llid==0u && header->rfu==0u;
}
