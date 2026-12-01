#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <tinycrypt/aes.h>
#include <tinycrypt/ccm_mode.h>
#include <tinycrypt/constants.h>
#include "freertos/task.h"
#include "c3_native_concurrent_bis.h"
#include "c3_native_receiver_stats.h"

static int owner = 1, foreign = 2;
static TaskHandle_t cur_task = &owner;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return cur_task; }
int xPortInIsrContext(void) { return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
int64_t esp_timer_get_time(void) { return 1000; }

static esp_ble_iso_chan_t chans[2];
static esp_ble_iso_big_t *big;
static unsigned conn_cnt, disc_cnt, start_cnt, stop_cnt;
static unsigned rx_valid_cnt[2], rx_lost_cnt[2];
static esp_ble_iso_recv_info_t last_info[2];
static uint8_t last_byte0[2];

static unsigned idx_of(esp_ble_iso_chan_t *ch)
{
    assert(ch == &chans[0] || ch == &chans[1]);
    return (ch == &chans[1]) ? 1u : 0u;
}

static void on_connected(esp_ble_iso_chan_t *ch)
{
    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    ++conn_cnt;
    assert(esp_ble_iso_setup_data_path(ch, ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT, &path) == ESP_OK);
}

static void on_recv(esp_ble_iso_chan_t *ch,
                    const esp_ble_iso_recv_info_t *info,
                    const uint8_t *data,
                    uint16_t len)
{
    unsigned i = idx_of(ch);
    last_info[i] = *info;
    if (info->flags & BT_ISO_FLAGS_VALID) {
        assert(data && len == 120u);
        last_byte0[i] = data[0];
        ++rx_valid_cnt[i];
    } else {
        assert((info->flags & BT_ISO_FLAGS_LOST) != 0u);
        assert(!data && !len);
        ++rx_lost_cnt[i];
    }
}

static void on_disconnected(esp_ble_iso_chan_t *ch, uint8_t reason)
{
    (void)ch;
    assert(reason == 0x16u);
    ++disc_cnt;
}

static void on_big_started(esp_ble_iso_big_t *b)
{
    assert(b == big);
    ++start_cnt;
}

static void on_big_stopped(esp_ble_iso_big_t *b, uint8_t reason)
{
    assert(b == big && reason == 0x16u);
    ++stop_cnt;
}

static bool test_anchor_fn(uint64_t counter, uint64_t *out_anchor_hus, void *ctx)
{
    (void)ctx;
    /* Start right before 28-bit HUS wrap to test wrap continuity */
    *out_anchor_hus = (C3_BIS_SDU_CLOCK_WRAP - 20000u + counter * 20000u) %
                      C3_BIS_SDU_CLOCK_WRAP;
    return true;
}

static void encrypt_bis_pdu(const uint8_t key[16],
                            const uint8_t iv[8],
                            uint64_t counter,
                            uint8_t header,
                            const uint8_t *plain,
                            size_t plain_len,
                            uint8_t *cipher_out)
{
    uint8_t nonce[13];
    for (unsigned i = 0u; i < 5u; ++i) {
        nonce[i] = (uint8_t)(counter >> (8u * i));
    }
    nonce[4] |= 0x80u;
    memcpy(nonce + 5, iv, 8u);
    uint8_t aad = (uint8_t)(header & 0xc3u);

    struct tc_aes_key_sched_struct aes;
    struct tc_ccm_mode_struct ccm;
    assert(tc_aes128_set_encrypt_key(&aes, key) == TC_CRYPTO_SUCCESS);
    assert(tc_ccm_config(&ccm, &aes, nonce, 13u, 4u) == TC_CRYPTO_SUCCESS);
    assert(tc_ccm_generation_encryption(cipher_out, plain_len + 4u,
                                        &aad, 1u, plain, plain_len, &ccm) == TC_CRYPTO_SUCCESS);
}

static void test_encrypted_dual_bis(const c3_biginfo_t *info)
{
    conn_cnt = 0u;
    disc_cnt = 0u;
    start_cnt = 0u;
    stop_cnt = 0u;
    memset(rx_valid_cnt, 0, sizeof(rx_valid_cnt));
    memset(rx_lost_cnt, 0, sizeof(rx_lost_cnt));
    memset(last_byte0, 0, sizeof(last_byte0));

    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    assert(c3_native_iso_relay_bind(NULL) == ESP_OK);
    c3_native_iso_relay_publish_sync(2u);

    esp_ble_iso_chan_t *list[] = {&chans[0], &chans[1]};
    esp_ble_iso_big_sync_param_t param = {
        .bis_channels = list,
        .num_bis = 2u,
        .bis_bitfield = ESP_BLE_ISO_BIS_INDEX_BIT(1) | ESP_BLE_ISO_BIS_INDEX_BIT(2),
        .mse = 3u,
        .sync_timeout = 100u,
    };
    assert(esp_ble_iso_big_sync(2u, &param, &big) == ESP_OK && big);

    c3_native_concurrent_bis_t bridge;
    assert(c3_native_concurrent_bis_init(&bridge, info, 120u, test_anchor_fn, NULL) == ESP_OK);
    c3_bis_receiver_receiving();

    static const uint8_t bcode[16] = {
        0x42, 0xc3, 0xb8, 0x72, 0x6e, 0x65, 0x20, 0x48,
        0x6f, 0x75, 0x73, 0x65, 0x00, 0x00, 0x00, 0x00,
    };
    const c3_biginfo_security_t sec = {
        .encrypted = true,
        .giv = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u},
        .gskd = {0x2a, 0xe7, 0xd4, 0xee, 0xfb, 0xfc, 0x0a, 0x90,
                 0x9a, 0xbb, 0xf6, 0x32, 0x3d, 0x8b, 0x18, 0x55},
    };
    const uint32_t bis_aa[2] = {0x61f370e9u, 0x72a18304u};
    assert(c3_native_concurrent_bis_enable_crypto(&bridge, bcode, &sec, bis_aa) == ESP_OK);
    assert(bridge.crypto_enabled && bridge.crypto[0].ready && bridge.crypto[1].ready);

    uint8_t plain0[120], plain1[120], cipher0[124], cipher1[124], bad0[124];
    for (unsigned i = 0u; i < 120u; ++i) {
        plain0[i] = (uint8_t)(i + 0x10u);
        plain1[i] = (uint8_t)(i + 0x40u);
    }
    encrypt_bis_pdu(bridge.crypto[0].key, bridge.crypto[0].iv, 0u, 0x01u,
                    plain0, sizeof(plain0), cipher0);
    encrypt_bis_pdu(bridge.crypto[1].key, bridge.crypto[1].iv, 0u, 0x01u,
                    plain1, sizeof(plain1), cipher1);

    /* Corrupted MIC copy first, then valid retransmission of same counter 0 on BIS1 + BIS2 */
    memcpy(bad0, cipher0, sizeof(bad0));
    bad0[sizeof(bad0) - 1u] ^= 1u;
    assert(c3_native_concurrent_bis_on_rx_pdu(1u, 0u, 0x01u, bad0, sizeof(bad0), &bridge));
    assert(c3_native_concurrent_bis_on_rx_pdu(1u, 0u, 0x09u, cipher0, sizeof(cipher0), &bridge));
    assert(c3_native_concurrent_bis_on_rx_pdu(2u, 0u, 0x01u, cipher1, sizeof(cipher1), &bridge));

    assert(c3_native_concurrent_bis_drain(&bridge, 8u) == 2u);
    assert(bridge.crypto_failures == 1u);
    assert(rx_valid_cnt[0] == 1u && rx_valid_cnt[1] == 1u);
    assert(last_byte0[0] == 0x10u && last_byte0[1] == 0x40u);

    c3_native_concurrent_bis_finish(&bridge, 0x16u);
    assert(!bridge.crypto_enabled && !bridge.crypto[0].ready && !bridge.crypto[1].ready);
    assert(disc_cnt == 2u && stop_cnt == 1u);

    c3_native_iso_relay_unbind();
    c3_bis_receiver_finish(true);
}

int main(void)
{
    esp_ble_iso_chan_io_qos_t rx = {.sdu = 120u, .phy = ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_qos_t qos = {.rx = &rx, .num_subevents = 3u};
    esp_ble_iso_chan_ops_t ops = {
        .connected = on_connected,
        .disconnected = on_disconnected,
        .recv = on_recv,
    };
    chans[0] = (esp_ble_iso_chan_t){.qos = &qos, .ops = &ops};
    chans[1] = (esp_ble_iso_chan_t){.qos = &qos, .ops = &ops};

    static esp_ble_iso_big_cb_t big_cb = {.started = on_big_started, .stopped = on_big_stopped};
    assert(esp_ble_iso_big_register_cb(&big_cb) == ESP_OK);

    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    assert(c3_native_iso_relay_bind(NULL) == ESP_OK);
    c3_native_iso_relay_publish_sync(1u);

    esp_ble_iso_chan_t *list[] = {&chans[0], &chans[1]};
    esp_ble_iso_big_sync_param_t param = {
        .bis_channels = list,
        .num_bis = 2u,
        .bis_bitfield = ESP_BLE_ISO_BIS_INDEX_BIT(1) | ESP_BLE_ISO_BIS_INDEX_BIT(2),
        .mse = 3u,
        .sync_timeout = 100u,
    };
    assert(esp_ble_iso_big_sync(1u, &param, &big) == ESP_OK && big);

    c3_biginfo_t info = {
        .num_bis = 2u,
        .phy = 1u,
        .bn = 1u,
        .irc = 3u,
        .nse = 3u,
        .iso_interval = 8u,
        .sdu_interval_us = 10000u,
        .max_pdu = 120u,
        .max_sdu = 120u,
        .sub_interval_us = 1200u,
        .bis_spacing_us = 3600u,
    };
    c3_native_concurrent_bis_t bridge;
    assert(c3_native_concurrent_bis_init(&bridge, &info, 120u, test_anchor_fn, NULL) == ESP_OK);
    c3_bis_receiver_receiving();

    uint8_t buf0[120], buf1[120];
    for (unsigned k = 0u; k < 120u; ++k) {
        buf0[k] = (uint8_t)(k + 1u);
        buf1[k] = (uint8_t)(k + 101u);
    }

    /* Push counter 0 for BIS1 & BIS2 */
    assert(c3_native_concurrent_bis_on_rx(1u, 0u, buf0, 120u, &bridge));
    assert(c3_native_concurrent_bis_on_rx(2u, 0u, buf1, 120u, &bridge));
    assert(c3_native_concurrent_bis_drain(&bridge, 8u) == 2u);
    assert(conn_cnt == 2u && start_cnt == 1u);
    assert(rx_valid_cnt[0] == 1u && rx_valid_cnt[1] == 1u);
    assert(last_byte0[0] == 1u && last_byte0[1] == 101u);
    uint32_t ts0 = last_info[0].ts;
    assert((last_info[0].flags & ESP_BLE_ISO_FLAGS_TS) != 0u);
    assert(last_info[0].ts == last_info[1].ts);

    /* Counter gap on BIS1 (0 -> 2 skips counter 1); BIS2 delivers counter 1 first in real time */
    buf0[0] = 2u;
    buf1[0] = 2u;
    assert(c3_native_concurrent_bis_on_rx(2u, 1u, buf1, 120u, &bridge));
    assert(c3_native_concurrent_bis_on_rx(1u, 2u, buf0, 120u, &bridge));

    /* Non-owner task drain must refuse cleanly */
    cur_task = &foreign;
    assert(c3_native_concurrent_bis_drain(&bridge, 8u) == 0u);
    cur_task = &owner;

    assert(c3_native_concurrent_bis_drain(&bridge, 8u) == 2u);
    assert(rx_valid_cnt[1] == 2u && rx_lost_cnt[1] == 0u && last_info[1].seq_num == 1u);
    assert((uint32_t)(last_info[1].ts - ts0) == 10000u);
    assert(rx_lost_cnt[0] == 1u && rx_valid_cnt[0] == 2u && last_info[0].seq_num == 2u);
    assert((uint32_t)(last_info[0].ts - ts0) == 20000u);

    /* Fill ring to capacity to verify drop counter without overflow */
    for (unsigned i = 0u; i < C3_NATIVE_CONCURRENT_RING_CAP; ++i) {
        assert(c3_native_concurrent_bis_on_rx(1u, 3u + i, buf0, 120u, &bridge));
    }
    assert(!c3_native_concurrent_bis_on_rx(1u, 99u, buf0, 120u, &bridge));
    assert(bridge.ring_drops == 1u);

    c3_native_concurrent_bis_finish(&bridge, 0x16u);
    assert(disc_cnt == 2u && stop_cnt == 1u);
    assert(!c3_native_concurrent_bis_on_rx(1u, 100u, buf0, 120u, &bridge));

    c3_native_iso_relay_unbind();
    c3_bis_receiver_finish(true);
    test_encrypted_dual_bis(&info);
    puts("Native concurrent BIS bridge: PASS");
    return 0;
}
