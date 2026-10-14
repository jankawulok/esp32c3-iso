#ifndef C3_BIS_PDU_H
#define C3_BIS_PDU_H
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* Public wire format, not an Espressif controller descriptor layout.
 * RFU is reported, not interpreted. CRC/MIC and BIG context are not checked. */
typedef struct {
    uint8_t llid, cssn, cstf, rfu, length;
} c3_bis_header_t;
typedef struct {
    c3_bis_header_t header;
    const uint8_t *payload; /* Borrowed, includes MIC if present. */
} c3_bis_pdu_view_t;
typedef enum {
    C3_BIS_PDU_OK, C3_BIS_PDU_BAD_ARGUMENT,
    C3_BIS_PDU_SHORT_HEADER, C3_BIS_PDU_LENGTH_MISMATCH
} c3_bis_pdu_result_t;
void c3_bis_header_decode(uint16_t raw, c3_bis_header_t *header);
/* Header admission only for our unframed BIS audio path. CSSN/CSTF are legal
 * control-procedure indications; neither makes audio a control PDU. Does not
 * certify CRC, payload length, negotiated BIG parameters or timing. */
bool c3_bis_header_is_unframed_audio(const c3_bis_header_t *header);
c3_bis_pdu_result_t c3_bis_pdu_decode(const uint8_t *pdu, size_t length,
                                    c3_bis_pdu_view_t *view);
#endif
