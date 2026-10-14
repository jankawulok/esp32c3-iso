#include "c3_cis_isoal_rx.h"
#include "c3_cis_rx.h"

#include <assert.h>
#include <string.h>

static c3_cis_isoal_rx_config_t unframed_config(void)
{
    c3_cis_isoal_rx_config_t config;
    memset(&config, 0, sizeof(config));
    config.framed = false;
    config.bn_c_to_p = 1;
    config.iso_interval = 8;
    config.sdu_interval_c_to_p_us = 10000;
    config.max_sdu_c_to_p = 120;
    config.max_pdu_c_to_p = 120;
    return config;
}

int main(void)
{
    c3_cis_isoal_rx_t rx;
    c3_cis_isoal_rx_config_t config = unframed_config();
    c3_cis_isoal_rx_sdu_t sdu;
    uint8_t sdu_buffer[120];
    const uint8_t payload[] = { 0xaa, 0xbb, 0xcc };

    /* Exercise the controller-independent handoff from decoded PDU copy to SDU. */
    {
        c3_cis_rx_t pdu_rx;
        c3_cis_rx_decoded_pdu_t pdu;
        c3_cis_rx_record_t record;
        c3_cis_isoal_rx_t pipeline_isoal;
        uint8_t pdu_payload[C3_CIS_RX_MAX_PAYLOAD];
        c3_cis_isoal_rx_sdu_t pipeline_sdu;

        c3_cis_rx_init(&pdu_rx);
        c3_cis_isoal_rx_init(&pipeline_isoal);
        memset(&pdu, 0, sizeof(pdu));
        pdu.crc_ok = true;
        pdu.mic_ok = true;
        pdu.llid = C3_CIS_RX_LLID_UNFRAMED_END_OR_COMPLETE;
        pdu.sn = 0;
        pdu.payload = payload;
        pdu.payload_length = sizeof(payload);
        pdu.timestamp = 0x12345678u;
        assert(c3_cis_rx_accept(&pdu_rx, &pdu) == C3_CIS_RX_QUEUED);
        assert(c3_cis_rx_pop(&pdu_rx, &record, pdu_payload,
                             sizeof(pdu_payload)));
        assert(record.llid == pdu.llid);
        assert(c3_cis_isoal_rx_process(&pipeline_isoal, &config, true,
                                       record.llid, pdu_payload,
                                       record.payload_length, record.timestamp,
                                       sdu_buffer, sizeof(sdu_buffer),
                                       &pipeline_sdu) == C3_CIS_ISOAL_RX_VALID);
        assert(pipeline_sdu.valid && pipeline_sdu.packet_sequence_number == 0u);
        assert(pipeline_sdu.rx_event_timestamp == pdu.timestamp);
        assert(pipeline_sdu.sdu_length == sizeof(payload));
        assert(memcmp(sdu_buffer, payload, sizeof(payload)) == 0);
    }

    c3_cis_isoal_rx_init(&rx);

    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 0x12345678u, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_VALID);
    assert(sdu.valid && sdu.packet_sequence_number == 0u);
    assert(sdu.sdu_length == sizeof(payload));
    assert(sdu.rx_event_timestamp == 0x12345678u);
    assert(memcmp(sdu_buffer, payload, sizeof(payload)) == 0);

    /* Empty LLID-0 payload is a valid zero-length SDU. */
    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, NULL, 0, 10,
                                   sdu_buffer, sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_VALID);
    assert(sdu.valid && sdu.packet_sequence_number == 1u && sdu.sdu_length == 0u);

    /* LLID 1 means start/continuation and needs reassembly, currently unsupported. */
    assert(c3_cis_isoal_rx_process(&rx, &config, true, 1, payload,
                                   sizeof(payload), 20, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_BAD_FORMAT);
    assert(!sdu.valid && sdu.packet_sequence_number == 2u);

    assert(c3_cis_isoal_rx_process(&rx, &config, false, 0, NULL, 0, 30,
                                   sdu_buffer, sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_LOST);
    assert(!sdu.valid && sdu.packet_sequence_number == 3u);

    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 40, sdu_buffer, 2, &sdu) ==
           C3_CIS_ISOAL_RX_TOO_LARGE);
    assert(!sdu.valid && sdu.packet_sequence_number == 4u);

    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 50, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_VALID);
    assert(sdu.packet_sequence_number == 5u);

    config.framed = true;
    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 60, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_UNSUPPORTED_CONFIG);
    assert(rx.next_sdu_sequence_number == 6u);

    config = unframed_config();
    config.sdu_interval_c_to_p_us = 5000;
    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 70, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_UNSUPPORTED_CONFIG);

    config = unframed_config();
    config.max_pdu_c_to_p = 119;
    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 80, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_UNSUPPORTED_CONFIG);

    config = unframed_config();
    config.max_sdu_c_to_p = 121;
    assert(c3_cis_isoal_rx_process(&rx, &config, true, 0, payload,
                                   sizeof(payload), 90, sdu_buffer,
                                   sizeof(sdu_buffer), &sdu) ==
           C3_CIS_ISOAL_RX_UNSUPPORTED_CONFIG);

    assert(rx.valid_sdus == 3u);
    assert(rx.lost_sdus == 3u);
    assert(rx.next_sdu_sequence_number == 6u);
    return 0;
}
