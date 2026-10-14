#include "c3_cis_rx.h"

#include <assert.h>
#include <limits.h>
#include <string.h>

static c3_cis_rx_decoded_pdu_t make_pdu(uint8_t sn, uint8_t llid,
                                        const uint8_t *payload, uint16_t length,
                                        uint64_t timestamp)
{
    c3_cis_rx_decoded_pdu_t pdu;
    memset(&pdu, 0, sizeof(pdu));
    pdu.crc_ok = true;
    pdu.mic_ok = true;
    pdu.llid = llid;
    pdu.sn = sn;
    pdu.payload = payload;
    pdu.payload_length = length;
    pdu.timestamp = timestamp;
    return pdu;
}

int main(void)
{
    c3_cis_rx_t rx;
    c3_cis_rx_decoded_pdu_t pdu;
    c3_cis_rx_record_t record;
    uint8_t out[C3_CIS_RX_MAX_PAYLOAD];
    const uint8_t first_payload[] = { 0x11, 0x22, 0x33 };
    const uint8_t second_payload[] = { 0xa0, 0xb0 };

    c3_cis_rx_init(&rx);
    assert(rx.next_expected_sn == 0u);

    pdu = make_pdu(0, 0, first_payload, sizeof(first_payload), 1000);
    pdu.crc_ok = false;
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_BAD_CRC);
    assert(rx.next_expected_sn == 0u);

    pdu.crc_ok = true;
    pdu.mic_present = true;
    pdu.mic_ok = false;
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_BAD_MIC);
    assert(rx.next_expected_sn == 0u);

    pdu = make_pdu(0, 0, NULL, 0, 1100);
    pdu.is_null = true;
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_NULL_PDU);
    assert(rx.next_expected_sn == 0u);

    pdu = make_pdu(0, C3_CIS_RX_LLID_UNFRAMED_END_OR_COMPLETE,
                   first_payload, sizeof(first_payload), 1200);
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_QUEUED);
    assert(rx.next_expected_sn == 1u);

    /* A retransmission with the prior SN must not enqueue a second copy. */
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_DUPLICATE);
    assert(rx.duplicates == 1u);

    pdu = make_pdu(1, C3_CIS_RX_LLID_FRAMED, second_payload,
                   sizeof(second_payload), 1300);
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_QUEUED);
    assert(rx.next_expected_sn == 0u);

    /* Full queue withholds sequence advancement, permitting retry. */
    pdu = make_pdu(0, C3_CIS_RX_LLID_UNFRAMED_START_OR_CONTINUATION,
                   first_payload, sizeof(first_payload), 1400);
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_NO_BUFFER);
    assert(rx.next_expected_sn == 0u);
    assert(rx.queue_drops == 1u);

    assert(!c3_cis_rx_pop(&rx, &record, out, 1));
    assert(c3_cis_rx_pop(&rx, &record, out, sizeof(out)));
    assert(record.llid == C3_CIS_RX_LLID_UNFRAMED_END_OR_COMPLETE);
    assert(record.payload_length == sizeof(first_payload));
    assert(record.timestamp == 1200u);
    assert(memcmp(out, first_payload, sizeof(first_payload)) == 0);

    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_QUEUED);
    assert(rx.next_expected_sn == 1u);

    c3_cis_rx_flush_missed_payload(&rx);
    assert(rx.next_expected_sn == 0u);
    assert(rx.flush_losses == 1u);

    pdu = make_pdu(0, 3, first_payload, sizeof(first_payload), 1500);
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_RESERVED_LLID);
    assert(rx.unsupported_llid == 1u);

    assert(c3_cis_rx_pop(&rx, &record, out, sizeof(out)));
    assert(record.llid == C3_CIS_RX_LLID_FRAMED);
    assert(record.timestamp == 1300u);
    assert(memcmp(out, second_payload, sizeof(second_payload)) == 0);
    assert(c3_cis_rx_pop(&rx, &record, out, sizeof(out)));
    assert(record.llid == C3_CIS_RX_LLID_UNFRAMED_START_OR_CONTINUATION);
    assert(record.timestamp == 1400u);
    assert(!c3_cis_rx_pop(&rx, &record, out, sizeof(out)));

    assert(rx.valid_data_pdus == 3u);
    assert(rx.valid_null_pdus == 1u);
    assert(rx.crc_failures == 1u);
    assert(rx.mic_failures == 1u);

    /* Unsigned monotonic indices must remain correct when the counter wraps. */
    c3_cis_rx_init(&rx);
    atomic_store_explicit(&rx.read_index, UINT_MAX - 1u, memory_order_relaxed);
    atomic_store_explicit(&rx.write_index, UINT_MAX - 1u, memory_order_relaxed);
    pdu = make_pdu(0, C3_CIS_RX_LLID_UNFRAMED_END_OR_COMPLETE,
                   first_payload, sizeof(first_payload), 1600);
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_QUEUED);
    pdu.sn = 1u;
    pdu.timestamp = 1700u;
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_QUEUED);
    assert(atomic_load_explicit(&rx.write_index, memory_order_relaxed) == 0u);
    pdu.sn = 0u;
    assert(c3_cis_rx_accept(&rx, &pdu) == C3_CIS_RX_NO_BUFFER);
    assert(c3_cis_rx_pop(&rx, &record, out, sizeof(out)));
    assert(record.timestamp == 1600u);
    assert(c3_cis_rx_pop(&rx, &record, out, sizeof(out)));
    assert(record.timestamp == 1700u);
    assert(!c3_cis_rx_pop(&rx, &record, out, sizeof(out)));
    return 0;
}
