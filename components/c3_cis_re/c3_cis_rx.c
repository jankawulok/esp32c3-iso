#include "c3_cis_rx.h"

#include <string.h>

void c3_cis_rx_init(c3_cis_rx_t *rx)
{
    if (rx == NULL) {
        return;
    }
    memset(rx->slots, 0, sizeof(rx->slots));
    atomic_init(&rx->write_index, 0u);
    atomic_init(&rx->read_index, 0u);
    rx->next_expected_sn = 0u;
    rx->valid_data_pdus = 0u;
    rx->valid_null_pdus = 0u;
    rx->duplicates = 0u;
    rx->crc_failures = 0u;
    rx->mic_failures = 0u;
    rx->queue_drops = 0u;
    rx->unsupported_llid = 0u;
    rx->flush_losses = 0u;
}

c3_cis_rx_result_t c3_cis_rx_accept(c3_cis_rx_t *rx,
                                     const c3_cis_rx_decoded_pdu_t *pdu)
{
    unsigned int write_index;
    unsigned int read_index;
    c3_cis_rx_slot_t *slot;

    if (rx == NULL || pdu == NULL) {
        return C3_CIS_RX_BAD_ARGUMENT;
    }
    if (!pdu->crc_ok) {
        rx->crc_failures++;
        return C3_CIS_RX_BAD_CRC;
    }
    if (pdu->mic_present && !pdu->mic_ok) {
        rx->mic_failures++;
        return C3_CIS_RX_BAD_MIC;
    }
    if (pdu->is_null) {
        rx->valid_null_pdus++;
        return C3_CIS_RX_NULL_PDU;
    }
    if (pdu->llid > C3_CIS_RX_LLID_FRAMED) {
        rx->unsupported_llid++;
        return C3_CIS_RX_RESERVED_LLID;
    }
    if (pdu->payload_length > C3_CIS_RX_MAX_PAYLOAD ||
        (pdu->payload_length != 0u && pdu->payload == NULL)) {
        return C3_CIS_RX_BAD_LENGTH;
    }
    if (pdu->sn > 1u) {
        return C3_CIS_RX_BAD_ARGUMENT;
    }
    if (pdu->sn != rx->next_expected_sn) {
        rx->duplicates++;
        return C3_CIS_RX_DUPLICATE;
    }

    write_index = atomic_load_explicit(&rx->write_index, memory_order_relaxed);
    read_index = atomic_load_explicit(&rx->read_index, memory_order_acquire);
    if ((unsigned int)(write_index - read_index) >= C3_CIS_RX_QUEUE_CAPACITY) {
        rx->queue_drops++;
        return C3_CIS_RX_NO_BUFFER;
    }

    slot = &rx->slots[write_index % C3_CIS_RX_QUEUE_CAPACITY];
    slot->record.llid = pdu->llid;
    slot->record.payload_length = pdu->payload_length;
    slot->record.timestamp = pdu->timestamp;
    if (pdu->payload_length != 0u) {
        memcpy(slot->payload, pdu->payload, pdu->payload_length);
    }

    /* Publish the copied slot before advancing the expected receive SN. */
    atomic_store_explicit(&rx->write_index, write_index + 1u, memory_order_release);
    rx->next_expected_sn ^= 1u;
    rx->valid_data_pdus++;
    return C3_CIS_RX_QUEUED;
}

void c3_cis_rx_flush_missed_payload(c3_cis_rx_t *rx)
{
    if (rx != NULL) {
        rx->next_expected_sn ^= 1u;
        rx->flush_losses++;
    }
}

bool c3_cis_rx_pop(c3_cis_rx_t *rx, c3_cis_rx_record_t *record,
                   uint8_t *payload, size_t payload_capacity)
{
    unsigned int read_index;
    unsigned int write_index;
    const c3_cis_rx_slot_t *slot;

    if (rx == NULL || record == NULL) {
        return false;
    }
    read_index = atomic_load_explicit(&rx->read_index, memory_order_relaxed);
    write_index = atomic_load_explicit(&rx->write_index, memory_order_acquire);
    if (read_index == write_index) {
        return false;
    }

    slot = &rx->slots[read_index % C3_CIS_RX_QUEUE_CAPACITY];
    if (slot->record.payload_length > payload_capacity ||
        (slot->record.payload_length != 0u && payload == NULL)) {
        return false;
    }

    *record = slot->record;
    if (slot->record.payload_length != 0u) {
        memcpy(payload, slot->payload, slot->record.payload_length);
    }
    atomic_store_explicit(&rx->read_index, read_index + 1u, memory_order_release);
    return true;
}
