#include "c3_bap_scan_delegator_bridge.h"
#include "c3_le_audio_gatt_core.h"
#include "esp_ble_audio_bap_api.h"
#include "freertos/task.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int s_task_token = 1;
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &s_task_token; }
int xPortInIsrContext(void) { return 0; }

static unsigned s_recv_updated_cnt;
static unsigned s_add_cnt;
static unsigned s_mod_cnt;
static unsigned s_rem_cnt;
static unsigned s_pa_sync_cnt;
static unsigned s_pa_term_cnt;
static unsigned s_bcode_cnt;
static unsigned s_bis_sync_cnt;
static unsigned s_scan_cnt;
static bool s_last_scanning;
static uint32_t s_last_bis_sync_req;
static uint8_t s_last_pa_state;
static uint8_t s_last_src_id;
static uint32_t s_last_broadcast_id;
static uint8_t s_last_num_subgroups;
static int s_add_ret;
static int s_mod_ret;

static void cb_recv_updated(struct bt_conn *conn,
                            const esp_ble_audio_bap_scan_delegator_recv_state_t *st)
{
    (void)conn;
    ++s_recv_updated_cnt;
    s_last_pa_state = (uint8_t)st->pa_sync_state;
    s_last_src_id = st->src_id;
    s_last_broadcast_id = st->broadcast_id;
    s_last_num_subgroups = st->num_subgroups;
}

static int cb_pa_sync(struct bt_conn *conn,
                      const esp_ble_audio_bap_scan_delegator_recv_state_t *st,
                      bool past_avail,
                      uint16_t pa_interval)
{
    (void)conn;
    (void)st;
    (void)past_avail;
    (void)pa_interval;
    ++s_pa_sync_cnt;
    return 0;
}

static int cb_pa_term(struct bt_conn *conn,
                      const esp_ble_audio_bap_scan_delegator_recv_state_t *st)
{
    (void)conn;
    (void)st;
    ++s_pa_term_cnt;
    return 0;
}

static void cb_bcode(struct bt_conn *conn,
                     const esp_ble_audio_bap_scan_delegator_recv_state_t *st,
                     const uint8_t code[BT_ISO_BROADCAST_CODE_SIZE])
{
    (void)conn;
    (void)st;
    (void)code;
    ++s_bcode_cnt;
}

static int cb_bis_sync(struct bt_conn *conn,
                       const esp_ble_audio_bap_scan_delegator_recv_state_t *st,
                       const uint32_t bis_sync_req[CONFIG_BT_BAP_BASS_MAX_SUBGROUPS])
{
    (void)conn;
    (void)st;
    ++s_bis_sync_cnt;
    s_last_bis_sync_req = bis_sync_req[0];
    return 0;
}

static void cb_scan(struct bt_conn *conn, bool is_scanning)
{
    (void)conn;
    ++s_scan_cnt;
    s_last_scanning = is_scanning;
}

static int cb_add(struct bt_conn *conn,
                  const esp_ble_audio_bap_scan_delegator_recv_state_t *st)
{
    (void)conn;
    (void)st;
    ++s_add_cnt;
    return s_add_ret;
}

static int cb_mod(struct bt_conn *conn,
                  const esp_ble_audio_bap_scan_delegator_recv_state_t *st)
{
    (void)conn;
    (void)st;
    ++s_mod_cnt;
    return s_mod_ret;
}

static int cb_rem(struct bt_conn *conn, uint8_t src_id)
{
    (void)conn;
    (void)src_id;
    ++s_rem_cnt;
    return 0;
}

int main(void)
{
    esp_ble_audio_bap_scan_delegator_cb_t cb = {
        .recv_state_updated = cb_recv_updated,
        .pa_sync_req = cb_pa_sync,
        .pa_sync_term_req = cb_pa_term,
        .broadcast_code = cb_bcode,
        .bis_sync_req = cb_bis_sync,
        .scanning_state = cb_scan,
        .add_source = cb_add,
        .modify_source = cb_mod,
        .remove_source = cb_rem,
    };

    assert(esp_ble_audio_bap_scan_delegator_rem_src(1u) == ESP_ERR_INVALID_STATE);
    assert(esp_ble_audio_bap_scan_delegator_register(NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_scan_delegator_register(&cb) == ESP_OK);

    uint8_t meta[3] = {0x02u, 0x01u, 0x04u};
    esp_ble_audio_bap_bass_subgroup_t sg = {.bis_sync = 0x01u, .metadata_len = 3u, .metadata = meta};
    esp_ble_audio_bap_scan_delegator_add_src_param_t add_p = {
        .addr = {.type = 1u, .a = {.val = {1u, 2u, 3u, 4u, 5u, 6u}}},
        .sid = 2u,
        .pa_state = BT_BAP_PA_STATE_INFO_REQ,
        .encrypt_state = BT_BAP_BIG_ENC_STATE_NO_ENC,
        .broadcast_id = 0x112233u,
        .num_subgroups = 1u,
        .subgroups = &sg,
    };
    uint8_t src_id = 0u;
    assert(esp_ble_audio_bap_scan_delegator_add_src(&add_p, &src_id) == ESP_OK);
    assert(src_id == 1u && s_recv_updated_cnt == 1u);

    assert(esp_ble_audio_bap_scan_delegator_set_pa_state(src_id, BT_BAP_PA_STATE_SYNCED) == ESP_OK);
    assert(s_last_pa_state == BT_BAP_PA_STATE_SYNCED);

    uint32_t synced[CONFIG_BT_BAP_BASS_MAX_SUBGROUPS] = {0x03u};
    assert(esp_ble_audio_bap_scan_delegator_set_bis_sync_state(src_id, synced) == ESP_OK);

    esp_ble_audio_bap_bass_subgroup_t mod_sg = {.bis_sync = 0x02u, .metadata_len = 0u, .metadata = NULL};
    esp_ble_audio_bap_scan_delegator_mod_src_param_t mod_p = {
        .src_id = src_id,
        .encrypt_state = BT_BAP_BIG_ENC_STATE_DEC,
        .broadcast_id = 0x112233u,
        .num_subgroups = 1u,
        .subgroups = &mod_sg,
    };
    assert(esp_ble_audio_bap_scan_delegator_mod_src(&mod_p) == ESP_OK);

    /* CP injection via bridge exercises full assistant callbacks */
    const uint8_t scan_on[] = {0x01u};
    assert(c3_bap_scan_delegator_feed_cp(scan_on, sizeof(scan_on)) == 0u);
    assert(s_scan_cnt == 1u && s_last_scanning);

    const uint8_t cp_add[] = {
        0x02u, 0x00u, 9u, 8u, 7u, 6u, 5u, 4u, 0x01u, 0x33u, 0x22u, 0x11u,
        0x02u, 0x00u, 0x01u, 0x01u, 0x02u, 0x00u, 0x00u, 0x00u, 0x00u,
    };
    /* Callback refusal must roll back slot state and suppress notification. */
    uint8_t before_buf[64], after_buf[64];
    unsigned upd_before = s_recv_updated_cnt;
    s_add_ret = -1;
    assert(c3_bap_scan_delegator_encode_slot(1u, before_buf, sizeof(before_buf)) == 0u);
    assert(c3_bap_scan_delegator_feed_cp(cp_add, sizeof(cp_add)) == C3_LE_AUDIO_BASS_ERR_BAD_OPCODE);
    assert(c3_bap_scan_delegator_encode_slot(1u, after_buf, sizeof(after_buf)) == 0u);
    assert(s_recv_updated_cnt == upd_before);
    s_add_ret = 0;

    assert(c3_bap_scan_delegator_feed_cp(cp_add, sizeof(cp_add)) == 0u);
    assert(s_add_cnt == 2u && s_pa_sync_cnt == 1u && s_bis_sync_cnt == 1u && s_last_bis_sync_req == 2u);

    uint8_t cp_bcode[18] = {0x04u, 0x02u};
    assert(c3_bap_scan_delegator_feed_cp(cp_bcode, sizeof(cp_bcode)) == 0u);
    assert(s_bcode_cnt == 1u);

    const uint8_t cp_stop[] = {0x03u, 0x02u, 0x00u, 0xFFu, 0xFFu, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    size_t len_before = c3_bap_scan_delegator_encode_slot(1u, before_buf, sizeof(before_buf));
    assert(len_before > 0u);
    upd_before = s_recv_updated_cnt;
    s_mod_ret = -1;
    assert(c3_bap_scan_delegator_feed_cp(cp_stop, sizeof(cp_stop)) == C3_LE_AUDIO_BASS_ERR_BAD_OPCODE);
    size_t len_after = c3_bap_scan_delegator_encode_slot(1u, after_buf, sizeof(after_buf));
    assert(len_after == len_before && memcmp(before_buf, after_buf, len_before) == 0);
    assert(s_recv_updated_cnt == upd_before);
    s_mod_ret = 0;

    assert(c3_bap_scan_delegator_feed_cp(cp_stop, sizeof(cp_stop)) == 0u);
    assert(s_mod_cnt == 2u && s_pa_term_cnt == 1u);

    /* Remote Remove Source must notify cleared state consistently with rem_src(). */
    upd_before = s_recv_updated_cnt;
    const uint8_t cp_rem[] = {0x05u, 0x02u};
    assert(c3_bap_scan_delegator_feed_cp(cp_rem, sizeof(cp_rem)) == 0u);
    assert(s_rem_cnt == 1u && s_recv_updated_cnt == upd_before + 1u);
    assert(s_last_src_id == 2u && s_last_pa_state == BT_BAP_PA_STATE_NOT_SYNCED &&
           s_last_broadcast_id == 0u && s_last_num_subgroups == 0u);

    upd_before = s_recv_updated_cnt;
    assert(esp_ble_audio_bap_scan_delegator_rem_src(src_id) == ESP_OK);
    assert(s_recv_updated_cnt == upd_before + 1u &&
           s_last_src_id == src_id && s_last_pa_state == BT_BAP_PA_STATE_NOT_SYNCED &&
           s_last_broadcast_id == 0u && s_last_num_subgroups == 0u);
    assert(esp_ble_audio_bap_scan_delegator_unregister() == ESP_OK);

    puts("BAP Scan Delegator API (7 official APIs + CP callbacks): PASS");
    return 0;
}
