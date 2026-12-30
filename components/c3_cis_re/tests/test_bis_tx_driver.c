#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_bis_tx_driver.h"
#include "c3_native_iso_broadcaster.h"

static int s_owner = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &s_owner; }
int xPortInIsrContext(void) { return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 2000; }

static c3_bis_tx_engine_t s_eng;
static esp_ble_iso_chan_t *s_chans[2];
static unsigned s_create_calls, s_term_calls, s_queue_calls;
static bool s_fail_create;

static esp_err_t mock_create(uint8_t adv_handle,
                             const esp_ble_iso_big_create_param_t *param,
                             esp_ble_iso_chan_t *const *chans,
                             uint8_t num_bis)
{
    (void)adv_handle;
    ++s_create_calls;
    if (s_fail_create) {
        return ESP_ERR_NO_MEM;
    }
    c3_bis_tx_config_t cfg = {
        .num_bis = num_bis,
        .nse = 3u,
        .irc = 3u,
        .phy = 1u,
        .max_pdu = 120u,
        .tx_pwr_idx = 5u,
        .iso_interval = param->iso_interval ? param->iso_interval : 8u,
        .sub_interval_us = 1200u,
        .bis_spacing_us = 3600u,
        .sdu_interval_us = 10000u,
        .seed_aa = 0x13579bdfu,
        .base_crc_init = 0x4321u,
        .chmap = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .act_id = 7u,
        .em_bufs = {{0x9c00u, 0xa000u}, {0xa400u, 0xa800u}},
    };
    assert(c3_bis_tx_engine_init(&s_eng, &cfg, 1000u, 5u));
    for (unsigned b = 0u; b < num_bis; ++b) {
        s_chans[b] = chans[b];
    }
    return ESP_OK;
}

static void mock_terminate(void)
{
    ++s_term_calls;
    s_eng.active = false;
    s_chans[0] = s_chans[1] = NULL;
}

static void mock_queued(uint8_t bis_idx)
{
    (void)bis_idx;
    ++s_queue_calls;
}

int main(void)
{
    /* 1. Header byte 0 encoding (incl. Gate #2 test vectors 0x05, 0x21, 0x3D). */
    assert(c3_bis_tx_pdu_header(0x01u, 0x01u, 0x00u) == 0x05u);
    assert(c3_bis_tx_pdu_header(0x01u, 0x00u, 0x01u) == 0x21u);
    assert(c3_bis_tx_pdu_header(0x01u, 0x07u, 0x01u) == 0x3du);
    assert(c3_bis_tx_airtime_hus(120u, 1u) == (11u + 120u) * 8u);
    assert(c3_bis_tx_airtime_hus(120u, 0u) == (10u + 120u) * 16u);
    assert(c3_bis_tx_abort_budget_us(0u, 1u) == 44u + C3_BIS_TX_ABORT_MARGIN_US);
    assert(c3_bis_tx_abort_budget_us(16u, 1u) == 108u + C3_BIS_TX_ABORT_MARGIN_US);
    assert(c3_bis_tx_abort_budget_us(60u, 1u) == 284u + C3_BIS_TX_ABORT_MARGIN_US);
    assert(c3_bis_tx_abort_budget_us(100u, 1u) == 444u + C3_BIS_TX_ABORT_MARGIN_US);
    assert(c3_bis_tx_abort_budget_us(120u, 1u) == 524u + C3_BIS_TX_ABORT_MARGIN_US);
    assert(c3_bis_tx_abort_budget_us(16u, 0u) == 208u + C3_BIS_TX_ABORT_MARGIN_US);
    assert(c3_bis_tx_abort_budget_us(100u, 0u) == 880u + C3_BIS_TX_ABORT_MARGIN_US);

    /* 2. FORMAT=2 CS / TXDESC / sch_prog descriptor verification. */
    uint16_t cs[C3_BIS_TX_CS_WORDS];
    uint16_t td[C3_BIS_TX_TXDESC_WORDS];
    uint32_t prog[8];
    uint16_t td_off = c3_bis_tx_txdesc_em_offset(7u);
    assert(td_off == 0x1400u + 7u * 9u * 14u);
    assert(c3_bis_tx_cs_em_offset(7u) == 0x0400u + 7u * 90u);
    c3_bis_tx_build_cs(cs, 1u, 1u, 0u, 0x8e89bed6u, 0x5a3c01u, 22u, 3u, td_off);
    assert(cs[0] == (2u | (1u << 7)));
    assert(cs[2] == 0x0005u);
    assert(cs[6] == 0xbed6u && cs[7] == 0x8e89u);
    assert(cs[8] == 0x3c01u && cs[9] == 0x005au);
    assert(cs[11] == 22u && cs[12] == 3u && cs[13] == 0x0010u && cs[14] == td_off && cs[16] == 1u);
    c3_bis_tx_build_txdesc(td, 0x3du, 120u, 0x9c00u);
    assert((td[0] & C3_BIS_TX_TXDONE_BIT) == 0u);
    assert(td[1] == (0x3du | (120u << 8)));
    assert(td[2] == 0x9c00u);
    c3_bis_tx_build_prog_desc(prog, 0x40381234u, 1000u, 125u, 1448u, 0x541101u, 7u);
    assert(prog[0] == 0x40381234u && prog[1] == 1000u && prog[2] == 125u);
    assert(prog[3] == 1448u && prog[4] == 0x541101u);
    assert(((uint8_t *)prog)[20] == 5u && ((uint8_t *)prog)[23] == 15u);
    assert(((uint8_t *)prog)[24] == 7u && ((uint8_t *)prog)[26] == 1u);

    /* 3. Broadcaster RF ops rollback on create failure. */
    c3_native_iso_broadcaster_reset_all();
    c3_native_iso_broadcaster_rf_ops_t ops = {
        .on_big_create = mock_create,
        .on_big_terminate = mock_terminate,
        .on_sdu_queued = mock_queued,
    };
    c3_native_iso_broadcaster_set_rf_ops(&ops);

    esp_ble_iso_ext_adv_info_t adv = {.adv_handle = 0u};
    assert(esp_ble_iso_big_ext_adv_add(&adv) == ESP_OK);

    esp_ble_iso_chan_io_qos_t tx_qos = {
        .sdu = 120u, .phy = ESP_BLE_ISO_PHY_2M, .rtn = 2u, .max_pdu = 120u, .burst_number = 1u,
    };
    esp_ble_iso_chan_qos_t qos = {.tx = &tx_qos, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t chan_ops = {0};
    esp_ble_iso_chan_t chans[2] = {
        {.qos = &qos, .ops = &chan_ops},
        {.qos = &qos, .ops = &chan_ops},
    };
    esp_ble_iso_chan_t *list[] = {&chans[0], &chans[1]};
    esp_ble_iso_big_create_param_t param = {
        .bis_channels = list, .num_bis = 2u, .interval = 10000u, .latency = 10u,
        .packing = ESP_BLE_ISO_PACKING_SEQUENTIAL, .framing = ESP_BLE_ISO_FRAMING_UNFRAMED,
        .encryption = false, .irc = 3u, .pto = 0u, .iso_interval = 8u,
    };
    esp_ble_iso_big_t *big = NULL;
    s_fail_create = true;
    assert(esp_ble_iso_big_create(0u, &param, &big) == ESP_ERR_NO_MEM);
    assert(big == NULL && chans[0].state == BT_ISO_STATE_DISCONNECTED && chans[0].iso == NULL);

    /* 4. Live wired 2-BIS create -> SDU ring -> ping-pong -> empty fallback -> TXDONE -> get_tx_sync -> terminate. */
    s_fail_create = false;
    assert(esp_ble_iso_big_create(0u, &param, &big) == ESP_OK && big != NULL);
    assert(s_create_calls == 2u);
    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    assert(esp_ble_iso_setup_data_path(&chans[0], ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) == ESP_OK);
    assert(esp_ble_iso_setup_data_path(&chans[1], ESP_BLE_ISO_DATA_PATH_DIR_INPUT, &path) == ESP_OK);

    uint8_t sdu0[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    assert(esp_ble_iso_chan_send(&chans[0], sdu0, sizeof(sdu0), 77u) == ESP_OK);
    assert(s_queue_calls == 1u);

    /* Stage bank 0: BIS0 gets real SDU, BIS1 underruns -> empty PDU. */
    c3_native_iso_tx_sdu_t popped;
    assert(c3_native_iso_broadcaster_tx_pop(&chans[0], &popped));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 0u, s_eng.evt_counter, s_eng.payload_count,
                                      1000u, 0u, popped.data, (uint8_t)popped.length,
                                      popped.seq_num, true));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 1u, s_eng.evt_counter, s_eng.payload_count,
                                      1011u, 325u, NULL, 0u, 0u, false));
    assert(!s_eng.banks[0][0].is_empty_pdu && s_eng.banks[0][0].payload_len == 12u);
    assert(s_eng.banks[1][0].is_empty_pdu && s_eng.banks[1][0].payload_len == 0u);
    assert(s_eng.empty_pdus == 1u);
    assert(s_eng.banks[0][0].channels[0] < 37u &&
           s_eng.banks[0][0].channels[1] < 37u &&
           s_eng.banks[0][0].channels[2] < 37u);

    /* Stage bank 1 concurrently (ping-pong) without disturbing bank 0. */
    c3_bis_tx_engine_advance_event(&s_eng);
    assert(s_eng.next_anchor_hs == 1032u && s_eng.payload_count == 6u);
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 1u, 0u, s_eng.evt_counter, s_eng.payload_count,
                                      1032u, 0u, NULL, 0u, 78u, false));
    assert(s_eng.banks[0][0].payload_len == 12u);

    /* Complete bank 0 BIS0: clean end (0, false), skip, watchdog abort (0, true), skip status (4, false). */
    assert(c3_bis_tx_engine_on_end(&s_eng, 0u, 0u, 0u, 0u, false, false));
    c3_bis_tx_engine_on_skip(&s_eng, 0u, 0u, 1u);
    assert(!c3_bis_tx_engine_on_end(&s_eng, 0u, 0u, 2u, 0u, true, false));
    assert(!c3_bis_tx_engine_on_end(&s_eng, 0u, 0u, 2u, 4u, false, true));
    assert(s_eng.pkt_ok == 1u && s_eng.pkt_missing == 2u &&
           s_eng.pkt_overrun == 0u && s_eng.subevents_skipped == 1u);

    c3_bis_tx_completion_t comp;
    assert(c3_bis_tx_engine_pop_completion(&s_eng, &comp));
    assert(comp.bis_idx == 0u && comp.seq_num == 77u && comp.pkt_ok && !comp.empty_pdu);
    assert(comp.anchor_ts_us == (1000u * 625u) / 2u && comp.offset_us == 0u);
    assert(c3_native_iso_broadcaster_tx_complete(&chans[0], comp.seq_num,
                                                 comp.anchor_ts_us, comp.offset_us) == ESP_OK);

    esp_ble_iso_tx_info_t sync_info;
    assert(esp_ble_iso_chan_get_tx_sync(&chans[0], &sync_info) == ESP_OK);
    assert(sync_info.seq_num == 77u && sync_info.ts == comp.anchor_ts_us && sync_info.offset == 0u);

    /* BIGInfo snapshot matches engine config. */
    c3_biginfo_t bi;
    c3_bis_tx_engine_build_biginfo(&s_eng, &bi);
    assert(bi.num_bis == 2u && bi.nse == 3u && bi.irc == 3u && bi.bn == 1u && bi.phy == 1u);
    assert(bi.iso_interval == 8u && bi.payload_count == 6u);

    assert(esp_ble_iso_big_terminate(big) == ESP_OK);
    assert(s_term_calls == 1u && !s_eng.active);

    /* 5. Phase 3 subevent anchor math (incl. 28-bit HS wraparound). */
    uint32_t shs = 0u, sfine = 0u;
    c3_bis_tx_subevent_anchor(0x0ffffffeu, 0u, 0u, 1u, 1200u, 3600u, &shs, &sfine);
    /* 1200 us = 2400 hus = 3 HS + 525 hus -> wraps 0x0ffffffe + 3 = 0x00000001 */
    assert(shs == 1u && sfine == 525u);
    c3_bis_tx_subevent_anchor(1000u, 0u, 1u, 2u, 1200u, 3600u, &shs, &sfine);
    /* (3600 + 2400) us = 6000 us = 12000 hus = 19 HS + 125 hus */
    assert(shs == 1019u && sfine == 125u);

    /* 6. Phase 3 continuous 3-copy + ping-pong bank flip cursor & underrun stall/resume. */
    c3_bis_tx_config_t p3_cfg = {
        .num_bis = 2u, .nse = 3u, .irc = 3u, .phy = 1u, .max_pdu = 60u,
        .iso_interval = 8u, .sub_interval_us = 1200u, .bis_spacing_us = 3600u,
        .sdu_interval_us = 10000u, .seed_aa = 0x13579bdfu, .base_crc_init = 0x4321u,
        .chmap = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu}, .act_id = 7u,
        .em_bufs = {{0x9c00u, 0xa000u}, {0xa400u, 0xa800u}},
    };
    assert(c3_bis_tx_engine_init(&s_eng, &p3_cfg, 2000u, 10u));
    /* Stage both banks 0 and 1. */
    for (uint8_t bank = 0u; bank < 2u; ++bank) {
        uint32_t ev_hs = s_eng.next_anchor_hs;
        uint64_t ev_pcnt = s_eng.payload_count;
        uint16_t ev_cnt = s_eng.evt_counter;
        for (uint8_t b = 0u; b < 2u; ++b) {
            uint32_t b_hs = 0u, b_fine = 0u;
            c3_bis_tx_subevent_anchor(ev_hs, 0u, b, 0u, 1200u, 3600u, &b_hs, &b_fine);
            assert(c3_bis_tx_engine_stage_bis(&s_eng, bank, b, ev_cnt, ev_pcnt,
                                              b_hs, b_fine, NULL, 0u,
                                              (uint16_t)(100u + bank * 10u + b), false));
        }
        c3_bis_tx_engine_advance_event(&s_eng);
    }
    uint8_t nb = 0u, nbis = 0u, ncopy = 0u;
    uint32_t nhs = 0u, nfine = 0u;
    bool flipped = false;
    /* Expect bank 0: (0,1), (0,2), (1,0), (1,1), (1,2), then flip to bank 1 (0,0). */
    for (unsigned s = 1u; s < 6u; ++s) {
        assert(c3_bis_tx_engine_next_subevent(&s_eng, &nb, &nbis, &ncopy, &nhs, &nfine, &flipped));
        assert(nb == 0u && nbis == (s / 3u) && ncopy == (s % 3u) && !flipped);
    }
    assert(c3_bis_tx_engine_next_subevent(&s_eng, &nb, &nbis, &ncopy, &nhs, &nfine, &flipped));
    assert(nb == 1u && nbis == 0u && ncopy == 0u && flipped && !s_eng.banks[0][0].staged);
    assert(nhs == 2032u && nfine == 0u);
    /* Drain bank 1 with bank 0 unstaged -> underrun stall (returns false, flipped=true). */
    for (unsigned s = 1u; s < 6u; ++s) {
        assert(c3_bis_tx_engine_next_subevent(&s_eng, &nb, &nbis, &ncopy, &nhs, &nfine, &flipped));
        assert(nb == 1u && !flipped);
    }
    assert(!c3_bis_tx_engine_next_subevent(&s_eng, &nb, &nbis, &ncopy, &nhs, &nfine, &flipped));
    assert(flipped && s_eng.active_bank == 0u && s_eng.stage_bank == 1u);

    /* 7. Upfront multi-CS ET tight Max_PDU == SDU timing & batch planning. */
    uint32_t sub_us = 0u, bis_sp_us = 0u;
    assert(c3_bis_tx_compute_tight_timing(2u, 3u, 120u, 1u, C3_BIS_TX_PACKING_INTERLEAVED,
                                          &sub_us, &bis_sp_us));
    assert(bis_sp_us == 674u && sub_us == 1348u);
    assert(c3_bis_tx_compute_tight_timing(2u, 3u, 120u, 1u, C3_BIS_TX_PACKING_SEQUENTIAL,
                                          &sub_us, &bis_sp_us));
    assert(sub_us == 674u && bis_sp_us == 2022u);
    assert(c3_bis_tx_compute_tight_timing(2u, 3u, 100u, 1u, C3_BIS_TX_PACKING_INTERLEAVED,
                                          &sub_us, &bis_sp_us));
    assert(bis_sp_us == 594u && sub_us == 1188u);
    assert(c3_bis_tx_compute_tight_timing(2u, 3u, 80u, 1u, C3_BIS_TX_PACKING_INTERLEAVED,
                                          &sub_us, &bis_sp_us));
    assert(bis_sp_us == 514u && sub_us == 1028u);
    /* Tiny 16 B 2M packet clamps step to C3_BIS_TX_MIN_STEP_US (314 us > 312.5 us half-slot). */
    assert(c3_bis_tx_compute_tight_timing(2u, 3u, 16u, 1u, C3_BIS_TX_PACKING_INTERLEAVED,
                                          &sub_us, &bis_sp_us));
    assert(bis_sp_us == C3_BIS_TX_MIN_STEP_US && sub_us == 2u * C3_BIS_TX_MIN_STEP_US);
    assert(!c3_bis_tx_compute_tight_timing(0u, 3u, 120u, 1u, 0u, &sub_us, &bis_sp_us));
    assert(!c3_bis_tx_compute_tight_timing(2u, 3u, 120u, 1u, 2u, &sub_us, &bis_sp_us));

    /* Duplicate slot_ids rejected by engine init. */
    c3_bis_tx_config_t bad_slots = p3_cfg;
    bad_slots.slot_count = 6u;
    bad_slots.slot_ids[0] = 7u; bad_slots.slot_ids[1] = 7u;
    bad_slots.slot_ids[2] = 6u; bad_slots.slot_ids[3] = 5u;
    bad_slots.slot_ids[4] = 4u; bad_slots.slot_ids[5] = 3u;
    assert(!c3_bis_tx_engine_init(&s_eng, &bad_slots, 3000u, 0u));

    /* Interleaved 120 B 2-BIS x 3-copy upfront batch plan (Max_PDU == SDU). */
    c3_bis_tx_config_t ilv_cfg = p3_cfg;
    ilv_cfg.max_pdu = 120u;
    ilv_cfg.sub_interval_us = 1348u;
    ilv_cfg.bis_spacing_us = 674u;
    ilv_cfg.packing = C3_BIS_TX_PACKING_INTERLEAVED;
    ilv_cfg.slot_count = 6u;
    const uint8_t slots6[6] = {7u, 8u, 6u, 5u, 4u, 3u};
    memcpy(ilv_cfg.slot_ids, slots6, sizeof(slots6));
    assert(c3_bis_tx_engine_init(&s_eng, &ilv_cfg, 0x0ffffffeu, 20u));
    uint8_t frame120[120];
    memset(frame120, 0x5au, sizeof(frame120));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 0u, 20u, 20u, 0x0ffffffeu, 0u,
                                      frame120, 120u, 1u, true));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 1u, 20u, 20u, 0u, 98u,
                                      frame120, 120u, 2u, true));
    c3_bis_tx_batch_plan_t plan;
    assert(c3_bis_tx_build_batch_plan(&s_eng, 0u, 0x0ffffffeu, 0u, &plan));
    assert(plan.count == 6u && plan.tight_timgen && plan.min_step_us == 674u);
    assert(plan.event_dur_hus == 5u * 674u * 2u + c3_bis_tx_airtime_hus(120u, 1u) + 500u);
    for (unsigned i = 0u; i < 6u; ++i) {
        assert(plan.slots[i].bis_idx == (i & 1u));
        assert(plan.slots[i].copy_idx == (i >> 1));
        assert(plan.slots[i].act_id == slots6[i]);
        assert(plan.slots[i].txdesc_em_off == c3_bis_tx_txdesc_em_offset(slots6[i]));
        assert(plan.slots[i].payload_len == 120u);
        if (i > 0u) {
            assert(plan.slots[i].coarse_hs != plan.slots[i - 1u].coarse_hs);
        }
    }

    /* Sequential 100 B 2-BIS x 3-copy upfront batch plan (594 / 1782 us). */
    c3_bis_tx_config_t seq_cfg = ilv_cfg;
    seq_cfg.max_pdu = 100u;
    seq_cfg.sub_interval_us = 594u;
    seq_cfg.bis_spacing_us = 1782u;
    seq_cfg.packing = C3_BIS_TX_PACKING_SEQUENTIAL;
    assert(c3_bis_tx_engine_init(&s_eng, &seq_cfg, 4000u, 30u));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 1u, 0u, 30u, 30u, 4000u, 0u,
                                      frame120, 100u, 3u, true));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 1u, 1u, 30u, 30u, 4005u, 439u,
                                      frame120, 100u, 4u, true));
    assert(c3_bis_tx_build_batch_plan(&s_eng, 1u, 4000u, 0u, &plan));
    assert(plan.count == 6u && plan.tight_timgen && plan.min_step_us == 594u);
    for (unsigned i = 0u; i < 6u; ++i) {
        assert(plan.slots[i].bis_idx == (i / 3u));
        assert(plan.slots[i].copy_idx == (i % 3u));
    }

    /* Wide spacing (>= 950 us) with large dead air keeps TIMGENCNTL untouched. */
    c3_bis_tx_config_t wide_cfg = seq_cfg;
    wide_cfg.sub_interval_us = 1200u;
    wide_cfg.bis_spacing_us = 3600u;
    assert(c3_bis_tx_engine_init(&s_eng, &wide_cfg, 5000u, 40u));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 0u, 40u, 40u, 5000u, 0u,
                                      frame120, 100u, 5u, true));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 1u, 40u, 40u, 5011u, 325u,
                                      frame120, 100u, 6u, true));
    assert(c3_bis_tx_build_batch_plan(&s_eng, 0u, 5000u, 0u, &plan));
    assert(plan.count == 6u && !plan.tight_timgen && plan.min_step_us == 1200u &&
           plan.min_dead_air_us == 756u);

    /* Large Max_PDU == SDU (225 B, step=1094 us >= 950 us, dead_air=150 us) MUST set tight_timgen. */
    c3_bis_tx_config_t big_cfg = ilv_cfg;
    big_cfg.max_pdu = 225u;
    big_cfg.bis_spacing_us = 1094u;
    big_cfg.sub_interval_us = 2188u;
    uint8_t frame225[225];
    memset(frame225, 0x33u, sizeof(frame225));
    assert(c3_bis_tx_engine_init(&s_eng, &big_cfg, 6000u, 50u));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 0u, 50u, 50u, 6000u, 0u,
                                      frame225, 225u, 7u, true));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 1u, 50u, 50u, 6003u, 313u,
                                      frame225, 225u, 8u, true));
    assert(c3_bis_tx_build_batch_plan(&s_eng, 0u, 6000u, 0u, &plan));
    assert(plan.count == 6u && plan.tight_timgen && plan.min_step_us == 1094u &&
           plan.min_dead_air_us == 150u);

    /* Padded Max_PDU=225 B carrying 120 B payload has dead_air=570 us >= 220 us -> tight_timgen=false. */
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 1u, 0u, 51u, 51u, 6032u, 0u,
                                      frame120, 120u, 9u, true));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 1u, 1u, 51u, 51u, 6035u, 313u,
                                      frame120, 120u, 10u, true));
    assert(c3_bis_tx_build_batch_plan(&s_eng, 1u, 6032u, 0u, &plan));
    assert(plan.count == 6u && !plan.tight_timgen && plan.min_dead_air_us == 570u);

    /* Tight Max_PDU=120 B carrying 0 B empty PDUs has dead_air=630 us -> tight_timgen=false. */
    assert(c3_bis_tx_engine_init(&s_eng, &ilv_cfg, 7000u, 60u));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 0u, 60u, 60u, 7000u, 0u, NULL, 0u, 11u, false));
    assert(c3_bis_tx_engine_stage_bis(&s_eng, 0u, 1u, 60u, 60u, 7002u, 98u, NULL, 0u, 12u, false));
    assert(c3_bis_tx_build_batch_plan(&s_eng, 0u, 7000u, 0u, &plan));
    assert(plan.count == 6u && !plan.tight_timgen && plan.min_dead_air_us == 630u);

    c3_native_iso_broadcaster_reset_all();
    puts("bis_tx_driver: PASS");
    return 0;
}
