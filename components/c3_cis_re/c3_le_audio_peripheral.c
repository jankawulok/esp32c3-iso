#include "c3_le_audio_peripheral.h"

#include "esp_log.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <stdatomic.h>
#include <string.h>

void ble_store_config_init(void);

static const char *TAG = "c3_le_audio_periph";

#define ADV_INSTANCE 0u

static c3_le_audio_peripheral_config_t s_cfg;
static char s_device_name[32] = "ESP32-C3 Auracast";
static atomic_bool s_adv_resume = true;
static atomic_uint_fast16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;

static int gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            uint16_t ch = event->connect.conn_handle;
            atomic_store(&s_conn_handle, ch);
            c3_le_audio_gatt_on_connect(ch);
            ESP_LOGI(TAG, "ACL connected handle=%u", (unsigned)ch);
            int sec_rc = ble_gap_security_initiate(ch);
            if (sec_rc != 0 && sec_rc != BLE_HS_EALREADY) {
                ESP_LOGW(TAG, "security_initiate rc=%d", sec_rc);
            }
            if (s_cfg.on_acl_connected) {
                s_cfg.on_acl_connected(ch);
            }
        } else {
            ESP_LOGW(TAG, "ACL connect failed status=%d", event->connect.status);
            if (atomic_load(&s_adv_resume)) {
                (void)c3_le_audio_peripheral_start_adv();
            }
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "ACL disconnected reason=0x%02x", event->disconnect.reason);
        c3_le_audio_gatt_on_disconnect(event->disconnect.conn.conn_handle);
        atomic_store(&s_conn_handle, BLE_HS_CONN_HANDLE_NONE);
        if (s_cfg.on_acl_disconnected) {
            s_cfg.on_acl_disconnected();
        }
        if (atomic_load(&s_adv_resume)) {
            (void)c3_le_audio_peripheral_start_adv();
        }
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "Encryption change status=%d", event->enc_change.status);
        return 0;

    case BLE_GAP_EVENT_CONN_UPDATE:
        if (s_cfg.on_acl_conn_update) {
            s_cfg.on_acl_conn_update(event->conn_update.conn_handle, event->conn_update.status);
        }
        return 0;

    case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
        if (s_cfg.on_acl_phy_update) {
            s_cfg.on_acl_phy_update(event->phy_updated.conn_handle,
                                    event->phy_updated.status,
                                    event->phy_updated.tx_phy,
                                    event->phy_updated.rx_phy);
        }
        return 0;

    case BLE_GAP_EVENT_DATA_LEN_CHG:
        if (s_cfg.on_acl_data_len_chg) {
            s_cfg.on_acl_data_len_chg(event->data_len_chg.conn_handle,
                                      event->data_len_chg.max_tx_octets,
                                      event->data_len_chg.max_tx_time,
                                      event->data_len_chg.max_rx_octets,
                                      event->data_len_chg.max_rx_time);
        }
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        c3_le_audio_gatt_on_subscribe(event);
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    default:
        return 0;
    }
}

static size_t build_ext_adv_payload(uint8_t *buf, size_t cap)
{
    static const uint8_t header[] = {
        /* Flags: General Discoverable + BR/EDR Not Supported */
        0x02, 0x01, 0x06,
        /* Appearance: Standalone Speaker (0x0841 LE) */
        0x03, 0x19, (uint8_t)(C3_LE_AUDIO_APPEARANCE_SPEAKER & 0xFFu),
        (uint8_t)(C3_LE_AUDIO_APPEARANCE_SPEAKER >> 8),
        /* Incomplete List of 16-bit Service UUIDs: CAS, BASS, PACS, VCS, TMAS */
        0x0B, 0x02,
        (uint8_t)(C3_LE_AUDIO_UUID_CAS & 0xFFu), (uint8_t)(C3_LE_AUDIO_UUID_CAS >> 8),
        (uint8_t)(C3_LE_AUDIO_UUID_BASS & 0xFFu), (uint8_t)(C3_LE_AUDIO_UUID_BASS >> 8),
        (uint8_t)(C3_LE_AUDIO_UUID_PACS & 0xFFu), (uint8_t)(C3_LE_AUDIO_UUID_PACS >> 8),
        (uint8_t)(C3_LE_AUDIO_UUID_VCS & 0xFFu), (uint8_t)(C3_LE_AUDIO_UUID_VCS >> 8),
        (uint8_t)(C3_LE_AUDIO_UUID_TMAS & 0xFFu), (uint8_t)(C3_LE_AUDIO_UUID_TMAS >> 8),
        /* Service Data 16-bit: CAP General Announcement (CAS 0x1853, 0x00) */
        0x04, 0x16, (uint8_t)(C3_LE_AUDIO_UUID_CAS & 0xFFu),
        (uint8_t)(C3_LE_AUDIO_UUID_CAS >> 8), 0x00,
        /* Service Data 16-bit: BAP Unicast/Scan Delegator (BASS 0x184F) */
        0x03, 0x16, (uint8_t)(C3_LE_AUDIO_UUID_BASS & 0xFFu),
        (uint8_t)(C3_LE_AUDIO_UUID_BASS >> 8),
    };
    if (cap < sizeof(header) + 2u) {
        return 0u;
    }
    memcpy(buf, header, sizeof(header));
    size_t pos = sizeof(header);

    size_t name_len = strlen(s_device_name);
    if (name_len > 29u) {
        name_len = 29u;
    }
    if (name_len > 0u && pos + 2u + name_len <= cap) {
        buf[pos++] = (uint8_t)(1u + name_len);
        buf[pos++] = 0x09u; /* Complete Local Name */
        memcpy(buf + pos, s_device_name, name_len);
        pos += name_len;
    }
    return pos;
}

int c3_le_audio_peripheral_init(const c3_le_audio_peripheral_config_t *config)
{
    s_cfg = config ? *config : (c3_le_audio_peripheral_config_t){0};
    if (s_cfg.device_name && s_cfg.device_name[0] != '\0') {
        size_t len = strlen(s_cfg.device_name);
        if (len >= sizeof(s_device_name)) {
            len = sizeof(s_device_name) - 1u;
        }
        memcpy(s_device_name, s_cfg.device_name, len);
        s_device_name[len] = '\0';
    }

    ble_svc_gap_init();
    ble_svc_gatt_init();
    (void)ble_svc_gap_device_name_set(s_device_name);
    (void)ble_svc_gap_device_appearance_set(C3_LE_AUDIO_APPEARANCE_SPEAKER);

    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    int rc = c3_le_audio_gatt_init(&s_cfg.gatt, s_cfg.initial_volume, s_cfg.initial_muted);
    if (rc != 0) {
        ESP_LOGE(TAG, "gatt_init failed rc=%d", rc);
        return rc;
    }
    ble_store_config_init();
    return 0;
}

void c3_le_audio_peripheral_on_host_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    if (rc != 0) {
        s_own_addr_type = BLE_OWN_ADDR_PUBLIC;
    }
    if (atomic_load(&s_adv_resume)) {
        (void)c3_le_audio_peripheral_start_adv();
    }
}

int c3_le_audio_peripheral_start_adv(void)
{
    if (c3_le_audio_peripheral_is_connected()) {
        return 0;
    }
    if (ble_gap_ext_adv_active(ADV_INSTANCE)) {
        return 0;
    }

    struct ble_gap_ext_adv_params params = {
        .connectable = 1,
        .scannable = 0,
        .legacy_pdu = 0,
        .own_addr_type = s_own_addr_type,
        .primary_phy = BLE_HCI_LE_PHY_1M,
        .secondary_phy = BLE_HCI_LE_PHY_2M,
        .tx_power = 0,
        .sid = 1u,
        .itvl_min = BLE_GAP_ADV_ITVL_MS(150),
        .itvl_max = BLE_GAP_ADV_ITVL_MS(200),
    };
    int rc = ble_gap_ext_adv_configure(ADV_INSTANCE, &params, NULL, gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ext_adv_configure rc=%d", rc);
        return rc;
    }

    uint8_t payload[112];
    size_t len = build_ext_adv_payload(payload, sizeof(payload));
    struct os_mbuf *om = os_msys_get_pkthdr((uint16_t)len, 0);
    if (!om) {
        return BLE_HS_ENOMEM;
    }
    if (os_mbuf_append(om, payload, (uint16_t)len) != 0) {
        os_mbuf_free_chain(om);
        return BLE_HS_ENOMEM;
    }
    rc = ble_gap_ext_adv_set_data(ADV_INSTANCE, om);
    if (rc != 0) {
        ESP_LOGE(TAG, "ext_adv_set_data rc=%d", rc);
        return rc;
    }
    rc = ble_gap_ext_adv_start(ADV_INSTANCE, 0, 0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ext_adv_start rc=%d", rc);
        return rc;
    }
    ESP_LOGI(TAG, "LE Audio extended advertising started (%s)", s_device_name);
    return 0;
}

void c3_le_audio_peripheral_stop_adv(void)
{
    if (ble_gap_ext_adv_active(ADV_INSTANCE)) {
        (void)ble_gap_ext_adv_stop(ADV_INSTANCE);
    }
    (void)ble_gap_ext_adv_remove(ADV_INSTANCE);
}

void c3_le_audio_peripheral_set_adv_resume(bool enabled)
{
    atomic_store(&s_adv_resume, enabled);
}

bool c3_le_audio_peripheral_is_connected(void)
{
    return atomic_load(&s_conn_handle) != BLE_HS_CONN_HANDLE_NONE;
}

int c3_le_audio_peripheral_request_disconnect(void)
{
    uint16_t ch = (uint16_t)atomic_load(&s_conn_handle);
    if (ch == BLE_HS_CONN_HANDLE_NONE) {
        return 0;
    }
    return ble_gap_terminate(ch, BLE_ERR_REM_USER_CONN_TERM);
}
