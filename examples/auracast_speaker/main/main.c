#include "audio_output.h"
#include "speaker_control.h"
#include "speaker_sched.h"

#include "c3_bis_owner_task.h"
#include "c3_bis_receiver.h"
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_bt_probe.h"
#include "c3_rt_sched.h"
#endif
#include "c3_le_audio_gatt.h"
#include "c3_le_audio_peripheral.h"
#if !AURACAST_SPEAKER_REPLACEMENT_SCHED
#include "c3_native_receiver_owner.h"
#include "c3_native_receiver_stream.h"
#include "esp_ble_iso_common_api.h"
#endif

#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "auracast_speaker";

#define STATUS_LOG_PERIOD_US        (5000000LL)
#define NVS_VOLUME_NAMESPACE        "auracast"

static c3_bis_acquisition_t s_acquisition;
#if !AURACAST_SPEAKER_REPLACEMENT_SCHED
static c3_native_receiver_owner_t s_owner;
static c3_native_receiver_stream_t s_stream;
static esp_ble_iso_big_t *s_big;
static esp_ble_iso_chan_t s_channels[AURACAST_SPEAKER_CHANNELS];
#if AURACAST_SPEAKER_CHANNELS == 2
static c3_bis_dual_t s_dual_storage;
#endif
#else
static atomic_uint_fast16_t s_acl_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static atomic_int_fast64_t s_acl_conn_since_us = 0;
static atomic_bool s_acl_dle_retry_needed = false;
static atomic_uint s_acl_tx_octets = 27u, s_acl_tx_time = 328u;
static atomic_uint s_acl_rx_octets = 27u, s_acl_rx_time = 328u;
static atomic_uint s_acl_tx_phy = 1u, s_acl_rx_phy = 1u;

static void update_rt_acl_defer_for_interval(uint16_t conn_itvl, uint16_t sup_to)
{
    if (conn_itvl == 0u) {
        c3_rt_sched_set_acl_defer_max(5u);
    } else if (conn_itvl <= 16u) {
        c3_rt_sched_set_acl_defer_max(6u);
    } else {
        c3_rt_sched_set_acl_defer_max(sup_to >= 400u ? 8u : 4u);
    }
    /* Bound each ACL event to <= 2 slots (1.25 ms) so MD=1 bursts cannot overrun BIS. */
    c3_rt_sched_set_acl_max_evt_slots(2u);
}
#endif

static portMUX_TYPE s_ctrl_lock = portMUX_INITIALIZER_UNLOCKED;
static speaker_control_t s_ctrl;

static atomic_bool s_host_synced = false;
#if !AURACAST_SPEAKER_REPLACEMENT_SCHED
static atomic_int s_path_status = ESP_OK;
static atomic_int s_api_error = ESP_OK;
static atomic_bool s_bcode_notify_pending = false;
#endif
static atomic_bool s_vol_dirty = false;
static uint8_t s_saved_vol = CONFIG_AURACAST_SPEAKER_INITIAL_VOLUME;
static bool s_saved_muted = false;

static StaticTask_t s_ctrl_tcb;
static StackType_t s_ctrl_stack[2560 / sizeof(StackType_t)];

static void nvs_load_volume(uint8_t *out_vol, bool *out_muted)
{
    uint8_t vol = (uint8_t)CONFIG_AURACAST_SPEAKER_INITIAL_VOLUME;
    uint8_t mute = 0u;
    nvs_handle_t h = 0;
    if (nvs_open(NVS_VOLUME_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        (void)nvs_get_u8(h, "vol", &vol);
        (void)nvs_get_u8(h, "mute", &mute);
        nvs_close(h);
    }
    *out_vol = vol;
    *out_muted = (mute != 0u);
}

static bool nvs_save_volume(uint8_t vol, bool muted)
{
    nvs_handle_t h = 0;
    if (nvs_open(NVS_VOLUME_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    esp_err_t rc1 = nvs_set_u8(h, "vol", vol);
    esp_err_t rc2 = nvs_set_u8(h, "mute", muted ? 1u : 0u);
    bool saved = rc1 == ESP_OK && rc2 == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return saved;
}

#if !AURACAST_SPEAKER_REPLACEMENT_SCHED
static void iso_recv(esp_ble_iso_chan_t *channel,
                     const esp_ble_iso_recv_info_t *info,
                     const uint8_t *payload,
                     uint16_t length)
{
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

    speaker_big_decision_t dec;
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_resolve_biginfo(&s_ctrl,
                                    event->biginfo_recv.num_bis,
                                    event->biginfo_recv.encryption != 0u,
                                    &dec);
    portEXIT_CRITICAL(&s_ctrl_lock);

    if (dec.action == SPEAKER_BIG_NEED_BCODE) {
        atomic_store(&s_bcode_notify_pending, true);
        (void)c3_bis_receiver_request_retire();
        return;
    }
    if (dec.action != SPEAKER_BIG_SYNC || dec.num_bis == 0u ||
        dec.num_bis > AURACAST_SPEAKER_CHANNELS) {
        (void)c3_bis_receiver_request_retire();
        return;
    }

    esp_ble_iso_chan_t *requested[AURACAST_SPEAKER_CHANNELS];
    for (unsigned i = 0u; i < dec.num_bis; ++i) {
        requested[i] = &s_channels[i];
    }
    esp_ble_iso_big_sync_param_t param = {
        .bis_channels = requested,
        .num_bis = dec.num_bis,
        .bis_bitfield = dec.bis_bitfield,
        .sync_timeout = 100u,
        .mse = event->biginfo_recv.nse,
        .encryption = dec.encrypted,
    };
    if (dec.encrypted) {
        memcpy(param.bcode, dec.bcode, sizeof(param.bcode));
    }
    esp_err_t rc = esp_ble_iso_big_sync(event->biginfo_recv.sync_handle, &param, &s_big);
    if (rc != ESP_OK) {
        atomic_store(&s_api_error, rc);
        (void)c3_bis_receiver_request_retire();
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

    bool clear_bass = false;
    uint8_t slot = 0u;
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_on_session_complete(&s_ctrl, esp_timer_get_time(), &clear_bass, &slot);
    portEXIT_CRITICAL(&s_ctrl_lock);

    if (atomic_exchange(&s_bcode_notify_pending, false)) {
        c3_le_audio_gatt_set_bass_state(slot,
                                        C3_LE_AUDIO_BASS_PA_SYNCED,
                                        C3_LE_AUDIO_BASS_ENC_BCODE_REQ,
                                        0u);
    } else if (clear_bass) {
        c3_le_audio_gatt_set_bass_state(slot,
                                        C3_LE_AUDIO_BASS_PA_NOT_SYNCED,
                                        C3_LE_AUDIO_BASS_ENC_NONE,
                                        0u);
    }

    c3_le_audio_peripheral_set_adv_resume(true);
    (void)c3_le_audio_peripheral_start_adv();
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
#endif /* !AURACAST_SPEAKER_REPLACEMENT_SCHED */

static void on_vcs_changed(uint8_t volume, bool muted)
{
    audio_output_set_volume(volume, muted);
    atomic_store(&s_vol_dirty, true);
    ESP_LOGI(TAG, "VCS volume=%u muted=%u", (unsigned)volume, (unsigned)muted);
}

static void on_bass_action(c3_le_audio_bass_action_t action,
                           uint8_t slot,
                           const c3_le_audio_bass_slot_t *snapshot)
{
    bool req_stop = false;
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_on_bass_action(&s_ctrl, action, slot, snapshot, esp_timer_get_time(), &req_stop);
    portEXIT_CRITICAL(&s_ctrl_lock);

    if (req_stop) {
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
        speaker_sched_bis_request_stop();
#else
        (void)c3_bis_receiver_request_stop();
#endif
    }
    if (action == C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED ||
        action == C3_LE_AUDIO_BASS_ACTION_SOURCE_REMOVED) {
        c3_le_audio_peripheral_set_adv_resume(true);
    }
    ESP_LOGI(TAG, "BASS action=%u slot=%u bcast=0x%06" PRIx32 " bis_req=0x%" PRIx32,
             (unsigned)action, (unsigned)slot,
             snapshot ? snapshot->broadcast_id : 0u,
             snapshot ? snapshot->bis_sync_req : 0u);
}

static void on_acl_connected(uint16_t conn_handle)
{
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_on_acl_connected(&s_ctrl);
    portEXIT_CRITICAL(&s_ctrl_lock);
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
    atomic_store_explicit(&s_acl_dle_retry_needed, false, memory_order_release);
    atomic_store_explicit(&s_acl_tx_octets, 27u, memory_order_relaxed);
    atomic_store_explicit(&s_acl_tx_time, 328u, memory_order_relaxed);
    atomic_store_explicit(&s_acl_rx_octets, 27u, memory_order_relaxed);
    atomic_store_explicit(&s_acl_rx_time, 328u, memory_order_relaxed);
    atomic_store_explicit(&s_acl_tx_phy, BLE_GAP_LE_PHY_1M, memory_order_relaxed);
    atomic_store_explicit(&s_acl_rx_phy, BLE_GAP_LE_PHY_1M, memory_order_relaxed);
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) == 0) {
        update_rt_acl_defer_for_interval(desc.conn_itvl, desc.supervision_timeout);
    } else {
        update_rt_acl_defer_for_interval(0u, 0u);
    }
    atomic_store(&s_acl_conn_since_us, esp_timer_get_time());
    atomic_store(&s_acl_conn_handle, conn_handle);
    c3_bt_probe_link_up(conn_handle);
#else
    (void)conn_handle;
    (void)c3_bis_receiver_request_stop();
#endif
}

static void on_acl_disconnected(void)
{
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
    atomic_store(&s_acl_conn_handle, BLE_HS_CONN_HANDLE_NONE);
    atomic_store(&s_acl_conn_since_us, 0);
    atomic_store_explicit(&s_acl_dle_retry_needed, false, memory_order_release);
    update_rt_acl_defer_for_interval(0u, 0u);
    c3_bt_probe_link_down();
#endif
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_on_acl_disconnected(&s_ctrl, esp_timer_get_time());
    portEXIT_CRITICAL(&s_ctrl_lock);
}

#if AURACAST_SPEAKER_REPLACEMENT_SCHED
static void on_acl_conn_update(uint16_t conn_handle, int status)
{
    if (status != 0) {
        return;
    }
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) == 0) {
        update_rt_acl_defer_for_interval(desc.conn_itvl, desc.supervision_timeout);
    }
}

static void on_acl_phy_update(uint16_t conn_handle, int status, uint8_t tx_phy, uint8_t rx_phy)
{
    (void)conn_handle;
    if (status == 0) {
        atomic_store_explicit(&s_acl_tx_phy, tx_phy, memory_order_relaxed);
        atomic_store_explicit(&s_acl_rx_phy, rx_phy, memory_order_relaxed);
        atomic_store_explicit(&s_acl_dle_retry_needed, true, memory_order_release);
    }
}

static void on_acl_data_len_chg(uint16_t conn_handle,
                                uint16_t max_tx_octets,
                                uint16_t max_tx_time,
                                uint16_t max_rx_octets,
                                uint16_t max_rx_time)
{
    (void)conn_handle;
    atomic_store_explicit(&s_acl_tx_octets, max_tx_octets, memory_order_relaxed);
    atomic_store_explicit(&s_acl_tx_time, max_tx_time, memory_order_relaxed);
    atomic_store_explicit(&s_acl_rx_octets, max_rx_octets, memory_order_relaxed);
    atomic_store_explicit(&s_acl_rx_time, max_rx_time, memory_order_relaxed);
    if (max_tx_octets > 80u || max_tx_time > 680u) {
        atomic_store_explicit(&s_acl_dle_retry_needed, true, memory_order_release);
    }
}
#endif

static void on_nimble_sync(void)
{
    atomic_store(&s_host_synced, true);
#if !AURACAST_SPEAKER_REPLACEMENT_SCHED
    c3_le_audio_peripheral_on_host_sync();
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_on_acl_disconnected(&s_ctrl, esp_timer_get_time());
    portEXIT_CRITICAL(&s_ctrl_lock);
#endif
}

static void nimble_host_task(void *context)
{
    (void)context;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void start_bis_session(bool bass_targeted,
                              uint8_t slot,
                              uint32_t broadcast_id,
                              const c3_broadcast_source_t *source,
                              uint32_t bis_sync,
                              bool has_bcode)
{
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
    const c3_broadcast_source_t *target_src =
        (bass_targeted && source) ? source : NULL;
    if (!speaker_sched_bis_start(&s_acquisition, &s_ctrl_lock, &s_ctrl,
                                 bass_targeted, slot, broadcast_id,
                                 target_src, bis_sync, has_bcode)) {
        ESP_LOGW(TAG, "Mode B BIS start deferred or unavailable (state=%u)",
                 (unsigned)speaker_sched_bis_state_code());
    }
#else
    c3_le_audio_peripheral_set_adv_resume(false);
    c3_le_audio_peripheral_stop_adv();

    for (unsigned wait = 0u; wait < 20u; ++wait) {
        if (acl_idle(NULL)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10u));
    }
    if (!acl_idle(NULL)) {
        c3_le_audio_peripheral_set_adv_resume(true);
        (void)c3_le_audio_peripheral_start_adv();
        return;
    }

    bool selected = bass_targeted
                        ? c3_bis_receiver_select(broadcast_id, source)
                        : c3_bis_receiver_select_first();
    bool started = false;
    if (selected) {
        c3_bis_owner_task_state_t task_state = c3_bis_owner_task_state();
        if (task_state == C3_BIS_OWNER_TASK_IDLE) {
            started = c3_bis_owner_task_start(owner_entry, NULL, 5);
        } else if (task_state == C3_BIS_OWNER_TASK_RUNNING) {
            started = c3_bis_receiver_request_start();
        }
    }
    if (!started) {
        c3_le_audio_peripheral_set_adv_resume(true);
        (void)c3_le_audio_peripheral_start_adv();
        return;
    }

    if (bass_targeted) {
        uint8_t resolved_cnt = 0u;
        uint32_t effective_bis = c3_le_audio_bass_resolve_bis_bitfield(
            bis_sync, AURACAST_SPEAKER_CHANNELS, AURACAST_SPEAKER_CHANNELS, &resolved_cnt);
        portENTER_CRITICAL(&s_ctrl_lock);
        speaker_control_mark_bass_started(&s_ctrl, effective_bis);
        portEXIT_CRITICAL(&s_ctrl_lock);
        c3_le_audio_gatt_set_bass_state(
            slot,
            C3_LE_AUDIO_BASS_PA_SYNCED,
            has_bcode ? C3_LE_AUDIO_BASS_ENC_DECRYPTING : C3_LE_AUDIO_BASS_ENC_NONE,
            effective_bis);
    }
#endif
}

static void control_task(void *context)
{
    (void)context;
    int64_t volume_due_us = 0;
    int64_t next_log_us = 0;
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
    uint8_t acl_upd_tries = 0u;
    int64_t acl_upd_next_us = 0;
    uint8_t acl_dle_tries = 0u;
    int64_t acl_dle_next_us = 0;
    uint16_t last_acl_itvl = UINT16_MAX;
    uint16_t last_acl_lat = UINT16_MAX;
    uint16_t last_acl_to = UINT16_MAX;
#endif

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100u));
        if (!atomic_load(&s_host_synced)) {
            continue;
        }

        int64_t now = esp_timer_get_time();
        if (atomic_exchange(&s_vol_dirty, false)) volume_due_us = now + 3000000;
        if (volume_due_us &&
            (now >= volume_due_us || !c3_le_audio_peripheral_is_connected())) {
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
            if (!speaker_sched_bis_is_idle() && c3_le_audio_peripheral_is_connected()) {
                /* Defer flash/NVS volume writes while concurrent BIS RX is active. */
                volume_due_us = now + 3000000;
            } else
#endif
            {
                uint8_t v = 0u;
                bool m = false;
                c3_le_audio_gatt_get_volume(&v, &m);
                if ((v == s_saved_vol && m == s_saved_muted) || nvs_save_volume(v, m)) {
                    volume_due_us = 0;
                    s_saved_vol = v;
                    s_saved_muted = m;
                } else {
                    volume_due_us = now + 3000000;
                }
            }
        }

#if AURACAST_SPEAKER_REPLACEMENT_SCHED
        uint16_t ch = (uint16_t)atomic_load(&s_acl_conn_handle);
        if (ch == BLE_HS_CONN_HANDLE_NONE) {
            acl_upd_tries = 0u;
            acl_upd_next_us = 0;
            acl_dle_tries = 0u;
            acl_dle_next_us = 0;
            last_acl_itvl = UINT16_MAX;
            last_acl_lat = UINT16_MAX;
            last_acl_to = UINT16_MAX;
        } else {
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(ch, &desc) == 0) {
                /* Target 63.75..83.75 ms (51..67 * 1.25 ms, span=20 ms >= 15 ms for
                 * macOS/iOS CoreBluetooth & Android acceptance), latency=0 (small RX
                 * window widening + snappy VCS/BASS), timeout=5 s (supports acl_defer_max=8). */
                if (desc.conn_itvl >= 48u && desc.conn_itvl <= 80u &&
                    desc.conn_latency == 0u && desc.supervision_timeout >= 400u) {
                    acl_upd_tries = 3u;
                } else if (acl_upd_tries < 3u) {
                    int64_t conn_since = atomic_load(&s_acl_conn_since_us);
                    if (now >= conn_since + 500000LL && now >= acl_upd_next_us) {
                        struct ble_gap_upd_params upd = {
                            .itvl_min = 51u,
                            .itvl_max = 67u,
                            .latency = 0u,
                            .supervision_timeout = desc.supervision_timeout < 500u
                                                       ? 500u
                                                       : desc.supervision_timeout,
                        };
                        int urc = ble_gap_update_params(ch, &upd);
                        int prc = ble_gap_set_prefered_le_phy(ch, BLE_GAP_LE_PHY_2M_MASK,
                                                              BLE_GAP_LE_PHY_2M_MASK,
                                                              BLE_GAP_LE_PHY_CODED_ANY);
                        int drc = ble_gap_set_data_len(ch, 80u, 680u);
                        ++acl_upd_tries;
                        acl_upd_next_us = now + 2000000LL;
                        ESP_LOGI(TAG, "request ACL 51..67 lat=0 to=%u PHY2M DLE=80/680 rc=%d/%d/%d",
                                 (unsigned)upd.supervision_timeout, urc, prc, drc);
                    }
                }
                if (acl_dle_tries < 3u && now >= acl_dle_next_us) {
                    unsigned tx_oct = atomic_load_explicit(&s_acl_tx_octets, memory_order_relaxed);
                    unsigned tx_time = atomic_load_explicit(&s_acl_tx_time, memory_order_relaxed);
                    unsigned tx_phy = atomic_load_explicit(&s_acl_tx_phy, memory_order_relaxed);
                    bool trig = atomic_exchange_explicit(&s_acl_dle_retry_needed, false, memory_order_acq_rel);
                    bool over_cap = (tx_oct > 80u || tx_time > 680u);
                    if (over_cap || (trig && tx_phy == BLE_GAP_LE_PHY_2M && tx_oct < 80u)) {
                        int drc = ble_gap_set_data_len(ch, 80u, 680u);
                        ++acl_dle_tries;
                        acl_dle_next_us = now + 1000000LL;
                        ESP_LOGI(TAG, "re-request ACL DLE 80/680 try=%u rc=%d cur=%u/%u phy=%u",
                                 (unsigned)acl_dle_tries, drc, tx_oct, tx_time, tx_phy);
                    }
                }
                if (desc.conn_itvl != last_acl_itvl ||
                    desc.conn_latency != last_acl_lat ||
                    desc.supervision_timeout != last_acl_to) {
                    last_acl_itvl = desc.conn_itvl;
                    last_acl_lat = desc.conn_latency;
                    last_acl_to = desc.supervision_timeout;
                    update_rt_acl_defer_for_interval(desc.conn_itvl, desc.supervision_timeout);
                    ESP_LOGI(TAG, "ACL params itvl=%u lat=%u to=%u phy=%u/%u dle=%u/%u/%u/%u",
                             (unsigned)desc.conn_itvl, (unsigned)desc.conn_latency,
                             (unsigned)desc.supervision_timeout,
                             (unsigned)atomic_load_explicit(&s_acl_tx_phy, memory_order_relaxed),
                             (unsigned)atomic_load_explicit(&s_acl_rx_phy, memory_order_relaxed),
                             (unsigned)atomic_load_explicit(&s_acl_tx_octets, memory_order_relaxed),
                             (unsigned)atomic_load_explicit(&s_acl_tx_time, memory_order_relaxed),
                             (unsigned)atomic_load_explicit(&s_acl_rx_octets, memory_order_relaxed),
                             (unsigned)atomic_load_explicit(&s_acl_rx_time, memory_order_relaxed));
                }
            }
        }
        const bool receiver_idle = speaker_sched_bis_is_idle();
        const unsigned bis_state = speaker_sched_bis_state_code();
#else
        c3_bis_receiver_status_t status;
        c3_bis_receiver_get_status(&status);
        const bool receiver_idle = (status.state == C3_BIS_RECEIVER_IDLE);
        const unsigned bis_state = (unsigned)status.state;
#endif

        uint8_t slot = 0u;
        uint32_t bcast_id = 0u;
        c3_broadcast_source_t src = {0};
        uint32_t bis_sync = 0u;
        bool has_bcode = false;

        portENTER_CRITICAL(&s_ctrl_lock);
        speaker_poll_action_t act = speaker_control_poll(
            &s_ctrl, receiver_idle, now);
        slot = s_ctrl.active_slot;
        bcast_id = s_ctrl.pending_broadcast_id;
        src = s_ctrl.pending_source;
        bis_sync = s_ctrl.pending_bis_sync;
        has_bcode = s_ctrl.pending_has_bcode;
        portEXIT_CRITICAL(&s_ctrl_lock);

        if (act == SPEAKER_POLL_DISCONNECT_ACL) {
            c3_le_audio_peripheral_set_adv_resume(false);
            (void)c3_le_audio_peripheral_request_disconnect();
        } else if (act == SPEAKER_POLL_START_BASS_BIS) {
            ESP_LOGI(TAG, "Starting BASS-targeted BIS bcast_id=0x%06" PRIx32 " bis_req=0x%" PRIx32,
                     bcast_id, bis_sync);
            start_bis_session(true, slot, bcast_id, &src, bis_sync, has_bcode);
        } else if (act == SPEAKER_POLL_START_FIRST_BIS) {
            ESP_LOGI(TAG, "Idle auto-scan starting first compatible broadcast");
            start_bis_session(false, 0u, 0u, NULL, 0u, false);
        }

        if (now >= next_log_us) {
            next_log_us = now + STATUS_LOG_PERIOD_US;
            uint32_t valid = 0u, plc = 0u, errs = 0u;
            uint8_t vol = 0u;
            bool muted = false;
            audio_output_get_stats(&valid, &plc, &errs);
            c3_le_audio_gatt_get_volume(&vol, &muted);
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
            uint32_t adv = 0u, aux_adv = 0u, scan = 0u, sync = 0u, con = 0u, bis = 0u;
            bool sched_fault = false;
            (void)speaker_sched_get_stats(&adv, &aux_adv, &scan, &sync, &con, &bis, &sched_fault);
            uint32_t i2s_u = 0u, i2s_d = 0u, fw = 0u, hw_u = 0u, ph_d = 0u;
            int32_t i2s_ppm = 0, ph_last = 0, ph_min = 0, ph_max = 0;
            audio_output_get_i2s_health(&i2s_u, &i2s_d, &i2s_ppm, &fw);
            audio_output_get_i2s_phase(&ph_last, &ph_min, &ph_max, &ph_d, &hw_u);
            uint32_t rx_ev = 0u, rx_good[2] = {0}, rx_miss[2] = {0}, rx_copy[3] = {0};
            c3_acl_controller_rx_get_stats(&rx_ev, rx_good, rx_miss, rx_copy);
            ESP_LOGI(TAG,
                     "acl=%u bis_state=%u frames_ok=%" PRIu32 " plc=%" PRIu32 " dec_err=%" PRIu32
                     " vol=%u mute=%u sched adv=%" PRIu32 "/%" PRIu32 " scan=%" PRIu32
                     " sync=%" PRIu32 " con=%" PRIu32 " bis=%" PRIu32 " fault=%u"
                     " i2s_u=%" PRIu32 "/%" PRIu32 " d=%" PRIu32 " ppm=%" PRId32 " fw=%" PRIu32
                     " ph=%" PRId32 "(%" PRId32 "..%" PRId32 ")us"
                     " copy=%" PRIu32 "/%" PRIu32 "/%" PRIu32,
                     (unsigned)c3_le_audio_peripheral_is_connected(),
                     bis_state,
                     valid, plc, errs,
                     (unsigned)vol, (unsigned)muted,
                     adv, aux_adv, scan, sync, con, bis, (unsigned)sched_fault,
                     hw_u, i2s_u, i2s_d, i2s_ppm, fw,
                     ph_last, ph_min, ph_max,
                     rx_copy[0], rx_copy[1], rx_copy[2]);
            if (bis_state == 3u) {
                uint32_t nd[6] = {0}, rd[6] = {0}, f0[4] = {0};
                c3_acl_controller_noop_get_diag(nd);
                c3_acl_controller_rx_get_diag(rd);
                c3_acl_controller_noop_get_fault_slot0(f0);
                ESP_LOGW(TAG,
                         "exhausted noop=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                         "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                         " rx=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                         "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                         " f0=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32,
                         nd[0], nd[1], nd[2], nd[3], nd[4], nd[5],
                         rd[0], rd[1], rd[2], rd[3], rd[4], rd[5],
                         f0[0], f0[1], f0[2], f0[3]);
            }
#else
            ESP_LOGI(TAG,
                     "acl=%u bis_state=%u frames_ok=%" PRIu32 " plc=%" PRIu32 " dec_err=%" PRIu32 " vol=%u mute=%u",
                     (unsigned)c3_le_audio_peripheral_is_connected(),
                     bis_state,
                     valid, plc, errs,
                     (unsigned)vol, (unsigned)muted);
#endif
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
#if !AURACAST_SPEAKER_REPLACEMENT_SCHED
    for (unsigned i = 0u; i < AURACAST_SPEAKER_CHANNELS; ++i) {
        s_channels[i] = (esp_ble_iso_chan_t){
            .qos = &s_iso_qos,
            .ops = &s_iso_ops,
        };
    }
#endif

    uint8_t init_vol = (uint8_t)CONFIG_AURACAST_SPEAKER_INITIAL_VOLUME;
    bool init_muted = false;
    nvs_load_volume(&init_vol, &init_muted);
    s_saved_vol = init_vol;
    s_saved_muted = init_muted;

    speaker_control_init(&s_ctrl,
#if CONFIG_AURACAST_SPEAKER_AUTO_SCAN
                         true,
#else
                         false,
#endif
#if CONFIG_AURACAST_SPEAKER_AUTO_DISCONNECT_FOR_BIS
                         true,
#else
                         false,
#endif
                         AURACAST_SPEAKER_CHANNELS,
                         0);
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
    speaker_control_set_concurrent_acl_bis(&s_ctrl, true);
#endif

    ESP_ERROR_CHECK(nimble_port_init());
    const c3_le_audio_peripheral_config_t periph_cfg = {
        .device_name = CONFIG_AURACAST_SPEAKER_DEVICE_NAME,
        .initial_volume = init_vol,
        .initial_muted = init_muted,
        .on_acl_connected = on_acl_connected,
        .on_acl_disconnected = on_acl_disconnected,
#if AURACAST_SPEAKER_REPLACEMENT_SCHED
        .on_acl_conn_update = on_acl_conn_update,
        .on_acl_phy_update = on_acl_phy_update,
        .on_acl_data_len_chg = on_acl_data_len_chg,
#endif
        .gatt = {
            .on_bass_action = on_bass_action,
            .on_vcs_changed = on_vcs_changed,
        },
    };
    ESP_ERROR_CHECK(c3_le_audio_peripheral_init(&periph_cfg));
    audio_output_set_volume(init_vol, init_muted);

    ble_hs_cfg.sync_cb = on_nimble_sync;
    nimble_port_freertos_init(nimble_host_task);

#if AURACAST_SPEAKER_REPLACEMENT_SCHED
    for (unsigned i = 0u; i < 500u && !atomic_load(&s_host_synced); ++i) {
        vTaskDelay(pdMS_TO_TICKS(10u));
    }
    if (!atomic_load(&s_host_synced)) {
        ESP_LOGE(TAG, "NimBLE host sync timeout; aborting replacement scheduler install");
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(50u));
    if (!speaker_sched_install()) {
        ESP_LOGE(TAG, "Replacement scheduler install failed; aborting startup");
        return;
    }
    update_rt_acl_defer_for_interval(0u, 0u);
    c3_bt_probe_start();
    c3_le_audio_peripheral_on_host_sync();
    portENTER_CRITICAL(&s_ctrl_lock);
    speaker_control_on_acl_disconnected(&s_ctrl, esp_timer_get_time());
    portEXIT_CRITICAL(&s_ctrl_lock);
#endif

    if (!xTaskCreateStatic(control_task, "auracast_ctrl",
                           sizeof(s_ctrl_stack) / sizeof(StackType_t),
                           NULL, 2, s_ctrl_stack, &s_ctrl_tcb)) {
        ESP_LOGE(TAG, "Failed to create control task");
    }
}
