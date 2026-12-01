#include "audio_output.h"
#include "ble_peripheral.h"
#include "le_audio_gatt.h"

#include "esp_ble_iso_common_api.h"
#include "c3_bis_owner_task.h"
#include "c3_bis_receiver.h"
#include "c3_native_receiver_owner.h"
#include "c3_native_receiver_stream.h"

#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "auracast_speaker";

#define BASS_DISCONNECT_GRACE_US    (300000LL)
#define AUTO_SCAN_IDLE_DELAY_US     (8000000LL)
#define STATUS_LOG_PERIOD_US        (5000000LL)

static c3_bis_acquisition_t s_acquisition;
static c3_native_receiver_owner_t s_owner;
static c3_native_receiver_stream_t s_stream;
static esp_ble_iso_big_t *s_big;
static esp_ble_iso_chan_t s_channels[AURACAST_SPEAKER_CHANNELS];
#if AURACAST_SPEAKER_CHANNELS == 2
static c3_bis_dual_t s_dual_storage;
#endif

static portMUX_TYPE s_ctrl_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_bass_pending = false;
static uint32_t s_pending_broadcast_id = 0u;
static c3_broadcast_source_t s_pending_source;
static uint32_t s_pending_bis_sync = 0u;
static int64_t s_bass_ready_us = 0;
static int64_t s_idle_since_us = 0;
static bool s_bass_session_active = false;
static uint32_t s_active_bis_sync = 0u;

static atomic_int s_path_status = ESP_OK;
static atomic_int s_api_error = ESP_OK;
static atomic_bool s_host_synced = false;

static StaticTask_t s_ctrl_tcb;
static StackType_t s_ctrl_stack[3072 / sizeof(StackType_t)];

static void iso_recv(esp_ble_iso_chan_t *channel,
                     const esp_ble_iso_recv_info_t *info,
                     const uint8_t *payload,
                     uint16_t length)
{
    /* Stream consumer decodes SDU frames with PLC in task context. */
    (void)channel;
    (void)info;
    (void)payload;
    (void)length;
}

static void iso_connected(esp_ble_iso_chan_t *channel)
{
    const esp_ble_iso_chan_path_t path = {
        .pid = ESP_BLE_ISO_DATA_PATH_HCI,
        .format = ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT,
    };
    esp_err_t rc = esp_ble_iso_setup_data_path(
        channel, ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT, &path);
    atomic_store(&s_path_status, rc);
    if (rc != ESP_OK) {
        atomic_store(&s_api_error, rc);
        (void)c3_bis_receiver_request_retire();
    }
}

static void iso_disconnected(esp_ble_iso_chan_t *channel, uint8_t reason)
{
    (void)channel;
    (void)reason;
}

static esp_ble_iso_chan_io_qos_t s_iso_rx_qos = {
    .sdu = 200u,
    .phy = ESP_BLE_ISO_PHY_2M,
};
static esp_ble_iso_chan_qos_t s_iso_qos = {
    .rx = &s_iso_rx_qos,
    .num_subevents = 3u,
};
static esp_ble_iso_chan_ops_t s_iso_ops = {
    .recv = iso_recv,
    .connected = iso_connected,
    .disconnected = iso_disconnected,
};

static void iso_gap_cb(esp_ble_iso_gap_app_event_t *event)
{
    if (!event || event->type != ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV || s_big) {
        return;
    }
    esp_ble_iso_chan_t *requested[AURACAST_SPEAKER_CHANNELS];
    for (unsigned i = 0u; i < AURACAST_SPEAKER_CHANNELS; ++i) {
        requested[i] = &s_channels[i];
    }
    esp_ble_iso_big_sync_param_t param = {
        .bis_channels = requested,
        .num_bis = AURACAST_SPEAKER_CHANNELS,
        .bis_bitfield = (AURACAST_SPEAKER_CHANNELS == 2)
                            ? 3u
                            : ESP_BLE_ISO_BIS_INDEX_BIT(1),
        .sync_timeout = 100u,
        .mse = event->biginfo_recv.nse,
        .encryption = event->biginfo_recv.encryption,
    };
    esp_err_t rc = esp_ble_iso_big_sync(event->biginfo_recv.sync_handle, &param, &s_big);
    if (rc != ESP_OK) {
        atomic_store(&s_api_error, rc);
    }
}

static esp_ble_iso_init_info_t s_iso_init_info = {
    .gap_cb = iso_gap_cb,
};

static bool owner_initialize(void *context)
{
    (void)context;
    return esp_ble_iso_common_init(&s_iso_init_info) == ESP_OK;
}

static bool owner_prepare(uint32_t session, void *context)
{
    (void)session;
    (void)context;
    s_big = NULL;
    atomic_store(&s_path_status, ESP_OK);
    atomic_store(&s_api_error, ESP_OK);
    return true;
}

static bool acl_idle(void *context)
{
    (void)context;
    return !ble_gap_conn_active() && !ble_gap_ext_adv_active(0u);
}

static esp_err_t stream_prepare_output(const c3_bis_profile_t *profile,
                                       uint8_t channels,
                                       void *context)
{
    (void)context;
    return audio_output_prepare(profile, channels);
}

static bool stream_finish_output(bool radio_clean, void *context)
{
    (void)context;
    audio_output_finish();
    return radio_clean;
}

static bool stream_can_deliver(void *context)
{
    (void)context;
    return audio_output_can_deliver();
}

static void stream_frames(const c3_bis_receiver_frame_t *frames,
                          uint8_t channels,
                          void *context)
{
    (void)context;
    audio_output_deliver(frames, channels);
}

static bool owner_complete(uint32_t session, bool clean, void *context)
{
    (void)session;
    (void)context;

    portENTER_CRITICAL(&s_ctrl_lock);
    bool was_bass = s_bass_session_active;
    s_bass_session_active = false;
    s_active_bis_sync = 0u;
    s_idle_since_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_ctrl_lock);

    if (was_bass) {
        le_audio_gatt_set_bass_state(LE_AUDIO_BASS_PA_NOT_SYNCED, LE_AUDIO_BASS_ENC_NONE, 0u);
    }
    ble_peripheral_set_adv_resume(true);
    (void)ble_peripheral_start_adv();
    return clean;
}

static esp_err_t owner_path_status(void *context)
{
    (void)context;
    int err = atomic_load(&s_api_error);
    return (err != ESP_OK) ? err : atomic_load(&s_path_status);
}

static bool owner_entry(void *context)
{
    (void)context;
    const c3_native_owner_config_t config = {
        .startup = {
            .info = &s_iso_init_info,
            .acquisition = &s_acquisition,
            .own_addr_type = BLE_OWN_ADDR_PUBLIC,
            .duplicates = true,
            .host_wait_ms = 3000u,
        },
        .recover_lost_sync = true,
        .mode = C3_BIS_OWNER_CONTROLLED,
        .max_sessions = 0u,
        .acl_idle = acl_idle,
        .initialize = owner_initialize,
        .prepare = owner_prepare,
        .complete = owner_complete,
        .stream = &s_stream,
        .stream_config = {
            .big = &s_big,
            .lead_hus = 40000u,
            .drain_period_ms = 1u,
            .selection_timeout_ms = 0u,
            .run_seconds = 0u,
            .prepare_output = stream_prepare_output,
            .finish_output = stream_finish_output,
            .can_deliver = stream_can_deliver,
            .frames = stream_frames,
#if AURACAST_SPEAKER_CHANNELS == 2
            .dual_storage = &s_dual_storage,
#endif
        },
        .path_status = owner_path_status,
    };
    c3_bis_receiver_start_stage_t stage;
    bool clean = c3_native_receiver_owner_start(&s_owner, &config, &stage);
    ESP_LOGI(TAG, "owner stopped clean=%u stage=%u startup=%d stream=%d path=%d retire=%d",
             (unsigned)clean, (unsigned)stage, s_owner.startup_rc, s_owner.stream_rc,
             s_owner.path_rc, s_owner.retire_rc);
    return clean;
}

static void on_vcs_changed(uint8_t volume, bool muted)
{
    audio_output_set_volume(volume, muted);
    ESP_LOGI(TAG, "VCS volume=%u muted=%u", (unsigned)volume, (unsigned)muted);
}

static void on_bass_action(le_audio_bass_action_t action,
                           const le_audio_bass_state_t *snapshot)
{
    if (!snapshot) {
        return;
    }
    if (action == LE_AUDIO_BASS_ACTION_SYNC_REQUESTED) {
        portENTER_CRITICAL(&s_ctrl_lock);
        s_pending_broadcast_id = snapshot->broadcast_id;
        memcpy(s_pending_source.address, snapshot->addr, sizeof(s_pending_source.address));
        s_pending_source.address_type = snapshot->addr_type;
        s_pending_source.sid = snapshot->adv_sid;
        s_pending_bis_sync = snapshot->bis_sync_req
                                 ? snapshot->bis_sync_req
                                 : (AURACAST_SPEAKER_CHANNELS == 2 ? 0x03u : 0x01u);
        s_bass_ready_us = esp_timer_get_time() + BASS_DISCONNECT_GRACE_US;
        s_bass_pending = true;
        portEXIT_CRITICAL(&s_ctrl_lock);

        ESP_LOGI(TAG, "BASS sync requested bcast_id=0x%06" PRIx32 " sid=%u",
                 snapshot->broadcast_id, (unsigned)snapshot->adv_sid);
        (void)c3_bis_receiver_request_stop();
    } else if (action == LE_AUDIO_BASS_ACTION_STOP_REQUESTED ||
               action == LE_AUDIO_BASS_ACTION_SOURCE_REMOVED) {
        portENTER_CRITICAL(&s_ctrl_lock);
        s_bass_pending = false;
        s_bass_session_active = false;
        s_idle_since_us = esp_timer_get_time();
        portEXIT_CRITICAL(&s_ctrl_lock);

        (void)c3_bis_receiver_request_stop();
        ble_peripheral_set_adv_resume(true);
        ESP_LOGI(TAG, "BASS stop/remove action=%u", (unsigned)action);
    } else if (action == LE_AUDIO_BASS_ACTION_BCODE_UPDATED) {
        ESP_LOGI(TAG, "BASS Broadcast_Code updated");
    }
}

static void on_acl_connected(uint16_t conn_handle)
{
    (void)conn_handle;
    portENTER_CRITICAL(&s_ctrl_lock);
    s_idle_since_us = 0;
    portEXIT_CRITICAL(&s_ctrl_lock);
    (void)c3_bis_receiver_request_stop();
}

static void on_acl_disconnected(void)
{
    portENTER_CRITICAL(&s_ctrl_lock);
    s_idle_since_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_ctrl_lock);
}

static const ble_peripheral_cb_t s_periph_cb = {
    .on_acl_connected = on_acl_connected,
    .on_acl_disconnected = on_acl_disconnected,
    .gatt = {
        .on_bass_action = on_bass_action,
        .on_vcs_changed = on_vcs_changed,
    },
};

static void on_nimble_sync(void)
{
    atomic_store(&s_host_synced, true);
    ble_peripheral_on_host_sync();
    portENTER_CRITICAL(&s_ctrl_lock);
    s_idle_since_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_ctrl_lock);
}

static void nimble_host_task(void *context)
{
    (void)context;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void start_bis_session(bool bass_targeted,
                              uint32_t broadcast_id,
                              const c3_broadcast_source_t *source,
                              uint32_t bis_sync)
{
    ble_peripheral_set_adv_resume(false);
    ble_peripheral_stop_adv();

    for (unsigned wait = 0u; wait < 20u; ++wait) {
        if (acl_idle(NULL)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10u));
    }
    if (!acl_idle(NULL)) {
        ble_peripheral_set_adv_resume(true);
        (void)ble_peripheral_start_adv();
        return;
    }

    bool selected = bass_targeted
                        ? c3_bis_receiver_select(broadcast_id, source)
                        : c3_bis_receiver_select_first();
    if (!selected || !c3_bis_receiver_request_start()) {
        ble_peripheral_set_adv_resume(true);
        (void)ble_peripheral_start_adv();
        return;
    }

    if (bass_targeted) {
        portENTER_CRITICAL(&s_ctrl_lock);
        s_bass_session_active = true;
        s_active_bis_sync = bis_sync;
        portEXIT_CRITICAL(&s_ctrl_lock);
        le_audio_gatt_set_bass_state(LE_AUDIO_BASS_PA_SYNCED,
                                     LE_AUDIO_BASS_ENC_NONE,
                                     s_active_bis_sync);
    }
}

static void control_task(void *context)
{
    (void)context;
    int64_t next_log_us = 0;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100u));
        if (!atomic_load(&s_host_synced)) {
            continue;
        }

        int64_t now = esp_timer_get_time();
        c3_bis_receiver_status_t status;
        c3_bis_receiver_get_status(&status);

        bool do_bass = false;
        uint32_t bcast_id = 0u;
        c3_broadcast_source_t src = {0};
        uint32_t bis_sync = 0u;
        int64_t ready_us = 0;
        int64_t idle_since = 0;

        portENTER_CRITICAL(&s_ctrl_lock);
        do_bass = s_bass_pending;
        bcast_id = s_pending_broadcast_id;
        src = s_pending_source;
        bis_sync = s_pending_bis_sync;
        ready_us = s_bass_ready_us;
        idle_since = s_idle_since_us;
        portEXIT_CRITICAL(&s_ctrl_lock);

        if (do_bass && now >= ready_us) {
#if CONFIG_AURACAST_SPEAKER_AUTO_DISCONNECT_FOR_BIS
            if (ble_peripheral_is_connected()) {
                ble_peripheral_set_adv_resume(false);
                (void)ble_peripheral_request_disconnect();
            }
#endif
            if (!ble_peripheral_is_connected() && status.state == C3_BIS_RECEIVER_IDLE) {
                portENTER_CRITICAL(&s_ctrl_lock);
                s_bass_pending = false;
                portEXIT_CRITICAL(&s_ctrl_lock);
                ESP_LOGI(TAG, "Starting BASS-targeted BIS bcast_id=0x%06" PRIx32, bcast_id);
                start_bis_session(true, bcast_id, &src, bis_sync);
            }
        }
#if CONFIG_AURACAST_SPEAKER_AUTO_SCAN
        else if (!do_bass &&
                 status.state == C3_BIS_RECEIVER_IDLE &&
                 !ble_peripheral_is_connected() &&
                 idle_since > 0 &&
                 (now - idle_since) >= AUTO_SCAN_IDLE_DELAY_US) {
            ESP_LOGI(TAG, "Idle auto-scan starting first compatible broadcast");
            start_bis_session(false, 0u, NULL, 0u);
        }
#endif

        if (now >= next_log_us) {
            next_log_us = now + STATUS_LOG_PERIOD_US;
            uint32_t valid = 0u, plc = 0u, errs = 0u;
            uint8_t vol = 0u;
            bool muted = false;
            audio_output_get_stats(&valid, &plc, &errs);
            le_audio_gatt_get_volume(&vol, &muted);
            ESP_LOGI(TAG,
                     "acl=%u bis_state=%u frames_ok=%" PRIu32 " plc=%" PRIu32 " dec_err=%" PRIu32 " vol=%u mute=%u",
                     (unsigned)ble_peripheral_is_connected(),
                     (unsigned)status.state,
                     valid, plc, errs,
                     (unsigned)vol, (unsigned)muted);
        }
    }
}

void app_main(void)
{
    esp_err_t rc = nvs_flash_init();
    if (rc == ESP_ERR_NVS_NO_FREE_PAGES || rc == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        rc = nvs_flash_init();
    }
    ESP_ERROR_CHECK(rc);

    if (!c3_bis_acquisition_init(&s_acquisition) || !c3_bis_receiver_select_first()) {
        ESP_LOGE(TAG, "Failed to initialize BIS acquisition");
        return;
    }
    for (unsigned i = 0u; i < AURACAST_SPEAKER_CHANNELS; ++i) {
        s_channels[i] = (esp_ble_iso_chan_t){
            .qos = &s_iso_qos,
            .ops = &s_iso_ops,
        };
    }

    ESP_ERROR_CHECK(nimble_port_init());
    ESP_ERROR_CHECK(ble_peripheral_init(&s_periph_cb,
                                        (uint8_t)CONFIG_AURACAST_SPEAKER_INITIAL_VOLUME));
    audio_output_set_volume((uint8_t)CONFIG_AURACAST_SPEAKER_INITIAL_VOLUME, false);

    ble_hs_cfg.sync_cb = on_nimble_sync;
    nimble_port_freertos_init(nimble_host_task);

    if (!xTaskCreateStatic(control_task, "auracast_ctrl",
                           sizeof(s_ctrl_stack) / sizeof(StackType_t),
                           NULL, 2, s_ctrl_stack, &s_ctrl_tcb)) {
        ESP_LOGE(TAG, "Failed to create control task");
        return;
    }
    if (!c3_bis_owner_task_start(owner_entry, NULL, 5)) {
        ESP_LOGE(TAG, "Owner launch refused");
    }
}
