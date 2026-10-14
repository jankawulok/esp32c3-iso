#ifndef C3_CIS_PDU_H
#define C3_CIS_PDU_H

#include <stddef.h>
#include <stdint.h>

/*
 * Decodes the 16-bit CIS PDU header from a dewhitened LL PDU byte span.
 * The span starts at the header, omits preamble/access address/CRC, and
 * includes the payload and MIC (when present). The returned payload pointer
 * borrows the caller's memory and must not outlive it.
 *
 * This is a wire-format parser only. It does not check CRC/MIC, decrypt data,
 * identify an Espressif RX descriptor, or feed the CIS receive queue.
 */
typedef enum {
    C3_CIS_PDU_OK = 0,
    C3_CIS_PDU_BAD_ARGUMENT,
    C3_CIS_PDU_SHORT_HEADER,
    C3_CIS_PDU_LENGTH_MISMATCH,
    C3_CIS_PDU_RESERVED_LLID,
    C3_CIS_PDU_BAD_NULL_LENGTH,
} c3_cis_pdu_result_t;

typedef struct {
    uint8_t llid;
    uint8_t nesn;
    uint8_t sn;
    uint8_t cie;
    uint8_t npi;
    uint8_t rfu;
    uint8_t length; /* Payload plus MIC, if present. */
    const uint8_t *payload; /* Borrowed; includes MIC when present. */
} c3_cis_pdu_view_t;

c3_cis_pdu_result_t c3_cis_pdu_decode(const uint8_t *pdu, size_t pdu_length,
                                      c3_cis_pdu_view_t *view);

#endif
