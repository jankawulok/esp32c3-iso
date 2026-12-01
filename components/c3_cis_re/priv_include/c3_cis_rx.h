#ifndef C3_CIS_RX_H
#define C3_CIS_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>

/* Fixed memory budget: two full-size decoded CIS payload records. */
#define C3_CIS_RX_QUEUE_CAPACITY 2u
#define C3_CIS_RX_MAX_PAYLOAD 251u

typedef enum {
    C3_CIS_RX_QUEUED = 0,
    C3_CIS_RX_NULL_PDU,
    C3_CIS_RX_DUPLICATE,
    C3_CIS_RX_BAD_CRC,
    C3_CIS_RX_BAD_MIC,
    C3_CIS_RX_NO_BUFFER,
    C3_CIS_RX_BAD_ARGUMENT,
    C3_CIS_RX_BAD_LENGTH,
    C3_CIS_RX_RESERVED_LLID,
} c3_cis_rx_result_t;

/* Values are the decoded LLID field values from the CIS PDU header. */
typedef enum {
    C3_CIS_RX_LLID_UNFRAMED_END_OR_COMPLETE = 0,
    C3_CIS_RX_LLID_UNFRAMED_START_OR_CONTINUATION = 1,
    C3_CIS_RX_LLID_FRAMED = 2,
} c3_cis_rx_llid_t;

/*
 * Decoded fields supplied by a future controller adapter. This is not an
 * Espressif ABI or on-air byte layout. payload points to decrypted, validated
 * payload bytes with the CIS header and any MIC removed. timestamp is opaque
 * adapter time until its unit and epoch are established.
 */
typedef struct {
    bool crc_ok;
    bool mic_present;
    bool mic_ok;
    bool is_null;
    uint8_t llid;
    uint8_t sn;
    const uint8_t *payload;
    uint16_t payload_length;
    uint64_t timestamp;
} c3_cis_rx_decoded_pdu_t;

typedef struct {
    uint8_t llid;
    uint16_t payload_length;
    uint64_t timestamp;
} c3_cis_rx_record_t;

typedef struct {
    c3_cis_rx_record_t record;
    uint8_t payload[C3_CIS_RX_MAX_PAYLOAD];
} c3_cis_rx_slot_t;

/*
 * One serialized producer (controller side) and one task-side consumer.
 * The producer copies bytes before returning; no caller-owned pointer is kept.
 * Atomic monotonic indices publish slots between the producer and consumer.
 * The future adapter must confirm that the actual producer/consumer contexts
 * satisfy this SPSC contract before connection.
 */
typedef struct {
    c3_cis_rx_slot_t slots[C3_CIS_RX_QUEUE_CAPACITY];
    atomic_uint write_index;
    atomic_uint read_index;
    uint8_t next_expected_sn;
    uint32_t valid_data_pdus;
    uint32_t valid_null_pdus;
    uint32_t duplicates;
    uint32_t crc_failures;
    uint32_t mic_failures;
    uint32_t queue_drops;
    uint32_t unsupported_llid;
    uint32_t flush_losses;
} c3_cis_rx_t;

void c3_cis_rx_init(c3_cis_rx_t *rx);
c3_cis_rx_result_t c3_cis_rx_accept(c3_cis_rx_t *rx,
                                     const c3_cis_rx_decoded_pdu_t *pdu);

/* Call once at the defined flush point when the current expected payload was
 * neither accepted nor recovered. Advances SN state and records one loss. */
void c3_cis_rx_flush_missed_payload(c3_cis_rx_t *rx);

/* Copies and consumes the oldest queued payload; too-small capacity leaves it
 * queued. Metadata and payload outputs may be NULL only when no record exists. */
bool c3_cis_rx_pop(c3_cis_rx_t *rx, c3_cis_rx_record_t *record,
                   uint8_t *payload, size_t payload_capacity);

#endif
