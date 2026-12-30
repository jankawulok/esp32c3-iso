#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_cis.h"
#include "c3_cis_central_driver.h"
#include "c3_cis_crypto.h"
#include "c3_cis_llcp_central.h"
#include "c3_native_iso_cig.h"

static int s_owner = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &s_owner; }
int xPortInIsrContext(void) { return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 5000; }

/* Track A.2 silicon + Python cryptography.AESCCM cross-checked test vectors
 * (docs/reverse_engineering/cis_feasibility_audit.md §8.2). */
static void test_cis_crypto_vectors(void)
{
    static const uint8_t sk_msb[16] = {
        0x24, 0x8b, 0x7f, 0x39, 0x11, 0xe2, 0x82, 0x18,
        0xfb, 0xb3, 0xd4, 0xf7, 0xb5, 0x96, 0x7f, 0x6e
    };
    static const uint8_t iv_acl_le[8] = {
        0x24, 0xab, 0xdc, 0xba, 0xbe, 0xba, 0xaf, 0xde
    };
    static const uint8_t exp_cp_ct[40] = {
        0xd6, 0xb4, 0x56, 0x67, 0xbe, 0x5b, 0x3d, 0xda,
        0x89, 0x69, 0x4f, 0x6c, 0x28, 0x7c, 0x0d, 0x68,
        0xfa, 0x52, 0x96, 0x3d, 0x64, 0x67, 0xe9, 0x31,
        0xde, 0x8e, 0xe5, 0xea, 0xdd, 0x03, 0xc5, 0x7e,
        0x02, 0x67, 0x08, 0xb4, 0x9d, 0xf5, 0x85, 0x11
    };
    static const uint8_t exp_cp_mic[4] = {0x39, 0x9d, 0x2c, 0x7a};
    static const uint8_t exp_pc_ct[40] = {
        0x03, 0xcd, 0x26, 0x90, 0x3c, 0xeb, 0x3f, 0x2b,
        0xac, 0x5f, 0x6b, 0x62, 0xa0, 0x53, 0x70, 0x79,
        0xe0, 0xeb, 0x33, 0xad, 0x22, 0xbc, 0x9e, 0x7c,
        0x9c, 0x22, 0x35, 0x20, 0x8e, 0x8c, 0xa8, 0xe6,
        0xf5, 0x08, 0x0a, 0x6e, 0x39, 0x8b, 0xd4, 0x5c
    };
    static const uint8_t exp_pc_mic[4] = {0xb8, 0x6e, 0xa0, 0xbf};

    uint8_t plain[40];
    for (unsigned i = 0u; i < 40u; ++i) {
        plain[i] = (uint8_t)((3u * i + 1u) & 0xffu);
    }

    c3_cis_crypto_t ctx;
    assert(c3_cis_crypto_init(&ctx, sk_msb, iv_acl_le, 0x5a3cc3a5u));
    /* IV_CIS[0..3] = 24abdcb0 ^ a5c33c5a = 8168e0e0 */
    assert(ctx.iv[0] == 0x81u && ctx.iv[1] == 0x68u &&
           ctx.iv[2] == 0xe0u && ctx.iv[3] == 0xe0u);

    uint8_t wire[64], dec[64];
    size_t wlen = 0u, dlen = 0u;

    /* C->P vector (directionBit=1, hdr0=0x5E -> AAD=0x02). */
    assert(c3_cis_crypto_encrypt(&ctx, UINT64_C(0x0123456789), true, 0x5eu,
                                 plain, sizeof(plain), wire, sizeof(wire), &wlen));
    assert(wlen == 44u);
    assert(memcmp(wire, exp_cp_ct, 40u) == 0);
    assert(memcmp(wire + 40u, exp_cp_mic, 4u) == 0);

    /* AAD=hdr0&0xA3 invariance: changing SN/NESN/CIE/NPI bits must still verify. */
    assert(c3_cis_crypto_decrypt(&ctx, UINT64_C(0x0123456789), true, 0x02u,
                                 wire, wlen, dec, sizeof(dec), &dlen));
    assert(dlen == 40u && memcmp(dec, plain, 40u) == 0);

    /* Wrong direction bit or tampered MIC must fail cleanly without touching out. */
    assert(!c3_cis_crypto_decrypt(&ctx, UINT64_C(0x0123456789), false, 0x02u,
                                  wire, wlen, dec, sizeof(dec), &dlen));
    wire[43] ^= 0x01u;
    assert(!c3_cis_crypto_decrypt(&ctx, UINT64_C(0x0123456789), true, 0x02u,
                                  wire, wlen, dec, sizeof(dec), &dlen));

    /* P->C vector (directionBit=0). */
    assert(c3_cis_crypto_encrypt(&ctx, UINT64_C(0x0123456789), false, 0x5eu,
                                 plain, sizeof(plain), wire, sizeof(wire), &wlen));
    assert(wlen == 44u);
    assert(memcmp(wire, exp_pc_ct, 40u) == 0);
    assert(memcmp(wire + 40u, exp_pc_mic, 4u) == 0);
    assert(c3_cis_crypto_decrypt(&ctx, UINT64_C(0x0123456789), false, 0x02u,
                                 wire, wlen, dec, sizeof(dec), &dlen));
    assert(dlen == 40u && memcmp(dec, plain, 40u) == 0);

    /* 0 B empty/Null PDU passes unencrypted with 0 B wire length. */
    assert(c3_cis_crypto_encrypt(&ctx, 0u, true, 0x40u, NULL, 0u, wire, sizeof(wire), &wlen));
    assert(wlen == 0u);
    assert(c3_cis_crypto_decrypt(&ctx, 0u, false, 0x40u, NULL, 0u, dec, sizeof(dec), &dlen));
    assert(dlen == 0u);

    c3_cis_crypto_clear(&ctx);
    assert(!ctx.ready);
}

static void test_cis_llcp_codecs_and_anchor(void)
{
    c3_cis_llcp_req_t req = {
        .cig_id = 1u, .cis_id = 2u,
        .phy_c_to_p = C3_CIS_LLCP_PHY_2M_BIT, .phy_p_to_c = C3_CIS_LLCP_PHY_2M_BIT,
        .max_sdu_c_to_p = 120u, .max_sdu_p_to_c = 80u,
        .framed = 0u, .framing_mode = 0u,
        .sdu_interval_c_to_p = 10000u, .sdu_interval_p_to_c = 10000u,
        .max_pdu_c_to_p = 120u, .max_pdu_p_to_c = 80u,
        .nse = 3u, .sub_interval_us = 1600u,
        .bn_c_to_p = 1u, .bn_p_to_c = 1u,
        .ft_c_to_p = 2u, .ft_p_to_c = 2u,
        .iso_interval = 8u,
        .cis_offset_min_us = 1000u, .cis_offset_max_us = 8500u,
        .conn_event_count = 42u,
    };
    uint8_t req_pdu[C3_CIS_LLCP_REQ_LEN];
    assert(c3_cis_llcp_encode_req(&req, req_pdu));
    assert(req_pdu[0] == C3_CIS_LLCP_OP_REQ);

    /* Cross-check byte-for-byte against existing c3_cis_parse_request(). */
    c3_cis_req_params_t parsed_req;
    assert(c3_cis_parse_request(req_pdu + 1u, C3_CIS_LLCP_REQ_LEN - 1u, &parsed_req) == C3_CIS_OK);
    assert(parsed_req.cig_id == 1u && parsed_req.cis_id == 2u);
    assert(parsed_req.max_sdu_c_to_p == 120u && parsed_req.max_sdu_p_to_c == 80u);
    assert(parsed_req.max_pdu_c_to_p == 120u && parsed_req.max_pdu_p_to_c == 80u);
    assert(parsed_req.nse == 3u && parsed_req.sub_interval_us == 1600u);
    assert(parsed_req.bn_c_to_p == 1u && parsed_req.bn_p_to_c == 1u);
    assert(parsed_req.ft_c_to_p == 2u && parsed_req.ft_p_to_c == 2u);
    assert(parsed_req.iso_interval == 8u && parsed_req.conn_event_count == 42u);

    /* Decode LL_CIS_RSP. */
    uint8_t rsp_pdu[C3_CIS_LLCP_RSP_LEN] = {
        C3_CIS_LLCP_OP_RSP,
        0xe8, 0x03, 0x00, /* min=1000 us */
        0x88, 0x13, 0x00, /* max=5000 us */
        0x2e, 0x00,       /* conn_event_count=46 */
    };
    c3_cis_llcp_rsp_t rsp;
    assert(c3_cis_llcp_decode_rsp(rsp_pdu, sizeof(rsp_pdu), &rsp));
    assert(rsp.cis_offset_min_us == 1000u && rsp.cis_offset_max_us == 5000u &&
           rsp.conn_event_count == 46u);

    /* Encode LL_CIS_IND and round-trip via c3_cis_parse_indication(). */
    c3_cis_llcp_ind_t ind = {
        .access_address = 0x5a3cc3a5u,
        .cis_offset_us = 2500u,
        .cig_sync_delay_us = 4200u,
        .cis_sync_delay_us = 4200u,
        .conn_event_count = 46u,
    };
    uint8_t ind_pdu[C3_CIS_LLCP_IND_LEN];
    assert(c3_cis_llcp_encode_ind(&ind, ind_pdu));
    assert(ind_pdu[0] == C3_CIS_LLCP_OP_IND);
    c3_cis_ind_params_t parsed_ind;
    assert(c3_cis_parse_indication(&parsed_req, ind_pdu + 1u, C3_CIS_LLCP_IND_LEN - 1u,
                                   &parsed_ind) == C3_CIS_OK);
    assert(parsed_ind.access_address == 0x5a3cc3a5u &&
           parsed_ind.cis_offset_us == 2500u &&
           parsed_ind.cig_sync_delay_us == 4200u &&
           parsed_ind.conn_event_count == 46u);

    /* Encode LL_CIS_TERMINATE_IND and round-trip. */
    uint8_t term_pdu[C3_CIS_LLCP_TERMINATE_IND_LEN];
    assert(c3_cis_llcp_encode_terminate_ind(1u, 2u, 0x13u, term_pdu));
    c3_cis_terminate_params_t parsed_term;
    assert(c3_cis_parse_terminate_indication(term_pdu + 1u, 3u, &parsed_term) == C3_CIS_OK);
    assert(parsed_term.cig_id == 1u && parsed_term.cis_id == 2u && parsed_term.error_code == 0x13u);

    /* CIS anchor calculation with 28-bit HS wraparound + 16-bit evt wraparound. */
    uint32_t out_hs = 0u, out_fine = 0u;
    /* acl_anchor = 0x0ffffff0, fine = 100, acl_evt = 0xfffe, ref_evt = 0x0000 (+2 evts),
     * acl_itvl = 32 HS (10 ms), cis_offset = 1250 us (2500 hus = 4 HS).
     * Expected: (0x0ffffff0 + 64 + 4) & 0x0fffffff = 0x34, fine = 100. */
    assert(c3_cis_llcp_compute_cis_anchor(0x0ffffff0u, 100u, 0xfffeu, 32u, 0x0000u,
                                          1250u, &out_hs, &out_fine));
    assert(out_hs == 0x34u && out_fine == 100u);

    /* RX LLCP intercept classifier: CIS opcodes + CIS-targeted REJECT_EXT/UNKNOWN_RSP only. */
    uint8_t rej_cis[3] = {C3_CIS_LLCP_OP_REJECT_EXT_IND, C3_CIS_LLCP_OP_REQ, 0x1au};
    uint8_t rej_feat[3] = {C3_CIS_LLCP_OP_REJECT_EXT_IND, 0x08u, 0x1au};
    uint8_t unk_cis[2] = {C3_CIS_LLCP_OP_UNKNOWN_RSP, C3_CIS_LLCP_OP_REQ};
    uint8_t unk_dle[2] = {C3_CIS_LLCP_OP_UNKNOWN_RSP, 0x14u};
    assert(c3_cis_llcp_is_cis_rx_pdu(req_pdu, sizeof(req_pdu)));
    assert(c3_cis_llcp_is_cis_rx_pdu(rsp_pdu, sizeof(rsp_pdu)));
    assert(c3_cis_llcp_is_cis_rx_pdu(ind_pdu, sizeof(ind_pdu)));
    assert(c3_cis_llcp_is_cis_rx_pdu(term_pdu, sizeof(term_pdu)));
    assert(c3_cis_llcp_is_cis_rx_pdu(rej_cis, sizeof(rej_cis)));
    assert(!c3_cis_llcp_is_cis_rx_pdu(rej_feat, sizeof(rej_feat)));
    assert(c3_cis_llcp_is_cis_rx_pdu(unk_cis, sizeof(unk_cis)));
    assert(!c3_cis_llcp_is_cis_rx_pdu(unk_dle, sizeof(unk_dle)));

    /* Host RX ring push/pop + notify callback. */
    assert(c3_cis_llcp_central_install(NULL));
    assert(c3_cis_llcp_central_test_push_rx(1u, 46u, rsp_pdu, sizeof(rsp_pdu)));
    c3_cis_llcp_rx_msg_t rx;
    assert(c3_cis_llcp_central_pop_rx(&rx));
    assert(rx.link_id == 1u && rx.conn_event_count == 46u && rx.length == sizeof(rsp_pdu));
    assert(c3_cis_llcp_central_tx(1u, req_pdu, sizeof(req_pdu)));
    assert(c3_cis_llcp_central_uninstall());
}

static unsigned s_conn_cbs, s_disc_cbs, s_sent_cbs, s_recv_cbs;
static uint8_t s_last_rx[128];
static uint16_t s_last_rx_len;

static void on_iso_connected(esp_ble_iso_chan_t *chan) { (void)chan; ++s_conn_cbs; }
static void on_iso_disconnected(esp_ble_iso_chan_t *chan, uint8_t reason) { (void)chan; (void)reason; ++s_disc_cbs; }
static void on_iso_sent(esp_ble_iso_chan_t *chan, void *buf) { (void)chan; (void)buf; ++s_sent_cbs; }
static void on_iso_recv(esp_ble_iso_chan_t *chan, const esp_ble_iso_recv_info_t *info,
                        const uint8_t *data, uint16_t len)
{
    (void)chan;
    assert(info != NULL && (info->flags & BT_ISO_FLAGS_VALID) != 0u);
    ++s_recv_cbs;
    s_last_rx_len = len;
    if (len <= sizeof(s_last_rx) && data) {
        memcpy(s_last_rx, data, len);
    }
}

static unsigned s_rf_connect_calls, s_rf_disc_calls, s_rf_queue_calls;
static esp_err_t mock_cig_connect(esp_ble_iso_chan_t *const *chans,
                                  const uint16_t *acl_handles,
                                  size_t count)
{
    (void)chans; (void)acl_handles; (void)count;
    ++s_rf_connect_calls;
    return ESP_OK;
}
static void mock_cig_disc(esp_ble_iso_chan_t *chan) { (void)chan; ++s_rf_disc_calls; }
static void mock_cig_queued(esp_ble_iso_chan_t *chan) { (void)chan; ++s_rf_queue_calls; }

static void test_cis_central_arq_ft_and_encrypted_loopback(void)
{
    static const uint8_t sk[16] = {
        0x24, 0x8b, 0x7f, 0x39, 0x11, 0xe2, 0x82, 0x18,
        0xfb, 0xb3, 0xd4, 0xf7, 0xb5, 0x96, 0x7f, 0x6e
    };
    static const uint8_t iv[8] = {
        0x24, 0xab, 0xdc, 0xba, 0xbe, 0xba, 0xaf, 0xde
    };

    /* 1. 1-way encrypted C->P with NACK, RXCRCERR(0x08), ACK+NPI+CIE, and FT=2 flush. */
    c3_cis_central_cfg_t cfg = {
        .cig_id = 0u, .cis_id = 0u, .acl_link_id = 1u, .act_id = 7u,
        .phy = 1u, .tx_pwr_idx = 8u, .nse = 3u,
        .bn_c_to_p = 1u, .bn_p_to_c = 0u, .ft_c_to_p = 2u, .ft_p_to_c = 1u,
        .max_pdu_c_to_p = 120u, .max_pdu_p_to_c = 0u,
        .iso_interval = 8u, .sub_interval_us = 1600u, .cis_offset_us = 1000u,
        .access_address = 0x5a3cc3a5u, .crc_init = 0x555555u,
        .chmap = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .encrypted = true, .em_tx_buf = 0x9c00u,
        .first_anchor_hs = 1000u, .first_anchor_fine_hus = 0u,
        .supervision_events = 10u,
    };
    memcpy(cfg.sk_msb, sk, 16u);
    memcpy(cfg.iv_acl_le, iv, 8u);

    c3_cis_central_chan_t ch;
    assert(c3_cis_central_chan_init(&ch, &cfg));

    uint8_t sdu_cp[120];
    for (unsigned i = 0u; i < sizeof(sdu_cp); ++i) sdu_cp[i] = (uint8_t)(i ^ 0xa5u);
    assert(c3_cis_central_chan_begin_event(&ch, sdu_cp, 120u, 10u, true));
    assert(ch.tx_pending && ch.tx_wire_len == 124u);

    /* Subevent 0: C->P sends 124B (SN=0, NESN=0, CIE=0); peer NACKs (NPI=1, NESN=0). */
    c3_cis_subevent_tx_t sub;
    assert(c3_cis_central_chan_prepare_subevent(&ch, &sub));
    assert(!sub.is_null_pdu && sub.wire_len == 124u && sub.tx_sn == 0u && !sub.local_cie);
    assert(sub.cs_image[0] == 2u && sub.cs_image[2] == 0x0005u && sub.cs_image[16] == 1u);
    /* Peer replies CIS Null with NESN=0 (NACK), SN=1 (RFU), d1=0x0020 (RXLLIDERR allowed!). */
    c3_cis_central_chan_on_subevent_rx(&ch, sub.is_null_pdu, true, 0x0020u, 0x0048u, NULL, 0u);
    assert(ch.phase == C3_CIS_LINK_ESTABLISHED);
    assert(ch.tx_pending && ch.tx_sn == 0u && ch.rx_nesn == 0u && !ch.event_closed);
    assert(ch.rx_null_cnt == 1u);

    /* Subevent 1: RXDESC has RXCRCERR (0x0008) -> MUST be ignored before ARQ! */
    assert(c3_cis_central_chan_prepare_subevent(&ch, &sub));
    assert(sub.subevent_idx == 1u && sub.tx_sn == 0u);
    c3_cis_central_chan_on_subevent_rx(&ch, sub.is_null_pdu, true, 0x0008u, 0x0054u, NULL, 0u);
    assert(ch.rx_crc_err_cnt == 1u && ch.tx_pending && ch.tx_sn == 0u && !ch.event_closed);

    /* Subevent 2: Peer ACKs (NESN=1, NPI=1, CIE=1) -> tx_sn flips, rx_nesn stays 0, event closes! */
    assert(c3_cis_central_chan_prepare_subevent(&ch, &sub));
    assert(sub.subevent_idx == 2u && sub.local_cie);
    c3_cis_central_chan_on_subevent_rx(&ch, sub.is_null_pdu, true, 0x0020u, 0x0054u, NULL, 0u);
    assert(!ch.tx_pending && ch.tx_sn == 1u && ch.rx_nesn == 0u && ch.event_closed);
    assert(ch.tx_acked_cnt == 1u && ch.tx_payload_count == 1u);
    c3_cis_tx_comp_t comp;
    assert(c3_cis_central_chan_pop_tx_comp(&ch, &comp) && !comp.flushed && comp.seq_num == 10u);
    assert(c3_cis_central_chan_end_event(&ch));
    assert(ch.cis_event_counter == 1u && ch.anchor_hs == 1032u);

    /* Event 1 & 2: FT=2 flush when peer never ACKs. */
    assert(c3_cis_central_chan_begin_event(&ch, sdu_cp, 120u, 11u, true));
    assert(c3_cis_central_chan_end_event(&ch)); /* age=1 < FT(2) -> retained */
    assert(ch.tx_pending && ch.tx_flushed_cnt == 0u && ch.tx_sn == 1u);
    assert(c3_cis_central_chan_begin_event(&ch, sdu_cp, 120u, 12u, true));
    assert(c3_cis_central_chan_end_event(&ch)); /* age=2 == FT(2) -> flushed! */
    assert(!ch.tx_pending && ch.tx_flushed_cnt == 1u && ch.tx_sn == 0u && ch.tx_payload_count == 2u);
    assert(c3_cis_central_chan_pop_tx_comp(&ch, &comp) && comp.flushed && comp.seq_num == 11u);

    /* 2. 2-way encrypted bidirectional voice + official esp_ble_iso_cig_* API integration. */
    c3_native_iso_cig_reset_all();
    c3_native_iso_cig_rf_ops_t rf_ops = {
        .on_cis_connect = mock_cig_connect,
        .on_cis_disconnect = mock_cig_disc,
        .on_sdu_queued = mock_cig_queued,
    };
    c3_native_iso_cig_set_rf_ops(&rf_ops);

    esp_ble_iso_chan_io_qos_t dir_qos = {
        .sdu = 80u, .phy = ESP_BLE_ISO_PHY_2M, .rtn = 2u, .max_pdu = 80u, .burst_number = 1u,
    };
    esp_ble_iso_chan_qos_t qos = {.tx = &dir_qos, .rx = &dir_qos, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t ops = {
        .connected = on_iso_connected,
        .disconnected = on_iso_disconnected,
        .sent = on_iso_sent,
        .recv = on_iso_recv,
    };
    esp_ble_iso_chan_t iso_ch = {.qos = &qos, .ops = &ops};
    esp_ble_iso_chan_t *list[] = {&iso_ch};
    esp_ble_iso_cig_param_t cig_param = {
        .cis_channels = list, .num_cis = 1u,
        .c_to_p_interval = 10000u, .p_to_c_interval = 10000u,
        .c_to_p_latency = 10u, .p_to_c_latency = 10u,
        .packing = ESP_BLE_ISO_PACKING_SEQUENTIAL,
        .framing = ESP_BLE_ISO_FRAMING_UNFRAMED,
        .c_to_p_ft = 2u, .p_to_c_ft = 2u, .iso_interval = 8u,
    };
    esp_ble_iso_cig_t *cig = NULL;
    assert(esp_ble_iso_cig_create(&cig_param, &cig) == ESP_OK);
    esp_ble_iso_connect_param_t conn_p = {.iso_chan = &iso_ch};
    assert(esp_ble_iso_chan_connect(&conn_p, 1u, 1u) == ESP_OK);
    assert(s_rf_connect_calls == 1u);
    assert(c3_native_iso_cig_established(&iso_ch) == ESP_OK && s_conn_cbs == 1u);

    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    assert(esp_ble_iso_setup_data_path(&iso_ch, ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) == ESP_OK);
    assert(esp_ble_iso_setup_data_path(&iso_ch, ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT, &path) == ESP_OK);

    uint8_t tx_voice[80], rx_voice[80];
    for (unsigned i = 0u; i < 80u; ++i) {
        tx_voice[i] = (uint8_t)(0x10u + i);
        rx_voice[i] = (uint8_t)(0x80u + i);
    }
    assert(esp_ble_iso_chan_send(&iso_ch, tx_voice, 80u, 55u) == ESP_OK);
    assert(s_rf_queue_calls == 1u);

    cfg.bn_p_to_c = 1u;
    cfg.max_pdu_c_to_p = 80u;
    cfg.max_pdu_p_to_c = 80u;
    assert(c3_cis_central_chan_init(&ch, &cfg));

    c3_native_iso_tx_sdu_t popped;
    assert(c3_native_iso_cig_tx_pop(&iso_ch, &popped) && popped.length == 80u && popped.seq_num == 55u);
    /* Subevent 0 (0 B non-Null P->C empty Data PDU, NPI=0, len=0): MUST flip rx_nesn
     * without incrementing rx_payload_count (Core Spec Vol 6 Part E §2.1). */
    c3_cis_central_chan_on_subevent_rx(&ch, true, true, 0x0020u, 0x0000u, NULL, 0u);
    assert(ch.rx_nesn == 1u && ch.rx_payload_count == 0u);
    c3_cis_rx_raw_t empty_raw;
    assert(c3_cis_central_chan_pop_rx(&ch, &empty_raw) && empty_raw.wire_len == 0u);
    /* Reset for encrypted 80B bidirectional check at pcnt=0. */
    assert(c3_cis_central_chan_init(&ch, &cfg));
    assert(c3_cis_central_chan_begin_event(&ch, popped.data, (uint8_t)popped.length, popped.seq_num, true));
    assert(c3_cis_central_chan_prepare_subevent(&ch, &sub));
    assert(sub.wire_len == 84u && !sub.local_cie);

    /* Peer encrypts 80B P->C voice (directionBit=0, pcnt=0) and ACKs Central (NESN=1, SN=0, NPI=0). */
    c3_cis_crypto_t peer_crypto;
    assert(c3_cis_crypto_init(&peer_crypto, sk, iv, cfg.access_address));
    uint8_t peer_wire[96];
    size_t peer_wlen = 0u;
    assert(c3_cis_crypto_encrypt(&peer_crypto, 0u, false, 0x04u, rx_voice, 80u,
                                 peer_wire, sizeof(peer_wire), &peer_wlen));
    assert(peer_wlen == 84u);

    /* Deliver encrypted P->C reply + ACK to Central. */
    c3_cis_central_chan_on_subevent_rx(&ch, false, true, 0x0020u,
                                       (uint16_t)(0x04u | (peer_wlen << 8)),
                                       peer_wire, (uint8_t)peer_wlen);
    assert(ch.tx_sn == 1u && ch.rx_nesn == 1u && ch.event_closed);

    /* Task-context decrypt & deliver via official API. */
    c3_cis_rx_raw_t raw;
    assert(c3_cis_central_chan_pop_rx(&ch, &raw) && raw.wire_len == 84u);
    uint8_t plain_out[96];
    size_t plain_len = 0u;
    assert(c3_cis_crypto_decrypt(&ch.crypto, raw.payload_count, false, raw.header_byte0,
                                 raw.wire, raw.wire_len, plain_out, sizeof(plain_out), &plain_len));
    assert(plain_len == 80u && memcmp(plain_out, rx_voice, 80u) == 0);
    assert(c3_native_iso_cig_deliver_rx(&iso_ch, raw.seq_num, raw.anchor_ts_us, true, true,
                                        plain_out, (uint16_t)plain_len) == ESP_OK);
    assert(s_recv_cbs == 1u && s_last_rx_len == 80u && memcmp(s_last_rx, rx_voice, 80u) == 0);

    assert(c3_cis_central_chan_pop_tx_comp(&ch, &comp) && comp.seq_num == 55u);
    assert(c3_native_iso_cig_tx_complete(&iso_ch, comp.seq_num, comp.anchor_ts_us, comp.offset_us) == ESP_OK);
    assert(s_sent_cbs == 1u);

    assert(esp_ble_iso_chan_disconnect(&iso_ch) == ESP_OK);
    assert(s_rf_disc_calls == 1u && s_disc_cbs == 1u);
    assert(esp_ble_iso_cig_terminate(cig) == ESP_OK);
    c3_cis_crypto_clear(&peer_crypto);
    c3_cis_central_chan_reset(&ch);
}

int main(void)
{
    test_cis_crypto_vectors();
    test_cis_llcp_codecs_and_anchor();
    test_cis_central_arq_ft_and_encrypted_loopback();
    puts("cis_central: PASS");
    return 0;
}
