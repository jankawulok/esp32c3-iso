#if C3_SAMPLE_SCHED_STARTUP_TIMERS
#include "c3_sched_timer_native.h"
#include "c3_sched_routes.h"
#include "c3_sched_alarm_native.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupts.h"
#include "freertos/portmacro.h"
#endif
#if C3_SAMPLE_SCHED_STARTUP_CAPTURE
#include "c3_sched_routes.h"
#include "c3_sched_entry_catalog.h"
#endif
#include "c3_native_iso_relay.h"
#if C3_CIS_RE_ISO_SCHED_PROBE
#include "c3_iso_scheduler_probe.h"
#endif
#include "c3_bis_audio_ingress.h"
#include "c3_big_control_watch.h"
#include "c3_big_control.h"
#if C3_CIS_RE_RX_COMPLETION_TRACE
#include "c3_rx_completion_trace.h"
#endif
#include "c3_bis_sdu_task.h"
#include "c3_bis_receiver.h"
#include "c3_bis_receiver_service.h"
#include "c3_bis_receiver_owner.h"
#include "c3_bis_owner_task.h"
#include "c3_bis_reacquire.h"
#include "c3_bis_acquisition_owner.h"
#include "c3_bis_periodic_reports.h"
#include "c3_bis_gap_sync.h"
#include "c3_bis_acquisition_drain.h"
#include "c3_bis_acquisition.h"
#include "c3_bis_frame_sink.h"
#include "decode_worker.h"
#if C3_SAMPLE_CONTROLLER_AUDIO
#include "controller_stream_audio.h"
#endif
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES && C3_CIS_RE_ACL_STREAM_SECONDS == 0
#include "c3_activity_guard.h"
#if C3_CIS_RE_LEAN_BUILD
#include "c3_acl_controller_preflight.h"
#endif
#endif
#if C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
#include "c3_native_iso_probe.h"
#endif
#include "c3_native_receiver_client.h"
#include "c3_native_receiver_session.h"
#include "c3_native_receiver_discovery.h"
#include "c3_native_receiver_router.h"
#include "c3_native_receiver_encoded.h"
#include "c3_native_receiver_owner.h"
#if C3_SAMPLE_STREAM_ADAPTER
#include "c3_native_receiver_stream.h"
static c3_native_receiver_stream_t receiver_stream;
#endif
#if !C3_CIS_RE_NATIVE_CONTRACT_PROBE
static c3_native_receiver_owner_t receiver_native_owner;
#define receiver_discovery receiver_native_owner.discovery
#else
static c3_native_discovery_t receiver_discovery;
#endif
#include "c3_native_receiver_profile.h"
#include "c3_native_receiver_rx.h"
#include "c3_native_receiver.h" /* Consumer compile check for native public types. */
#include "c3_native_gap_nimble.h"
#endif
#include "c3_bis_channel.h"
#include "c3_bis_sequence.h"
#include "c3_bis_dual.h"
#include <string.h>
#include <inttypes.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdbool.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "c3_bt_probe.h"
#include "c3_acl_trace.h"
#include "c3_llcp_hook.h"
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
#include "c3_lc3_decoder.h"
#include "c3_lc3_stereo.h"
#include "c3_lc3_session.h"
#endif
#if C3_CIS_RE_I2S_PLAYBACK
#include "c3_bis_pcm_output.h"
#endif
#if !C3_CIS_RE_LEAN_BUILD
#include "c3_dtm_probe.h"
#if C3_CIS_RE_RX_STATIC_OWNER
#include "c3_rx_owner.h"
#endif
#if C3_CIS_RE_RX_OWNED_STOP
#include "c3_radio_callback_probe.h"
#endif
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
#include "c3_rx_param_probe.h"
#endif
#endif
#include "c3_sync_probe.h"
#include "c3_bis_handoff.h"
#include "c3_bis_acquisition_handoff.h"
#define C3_BIS_COMPONENT_HANDOFF (C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && !C3_CIS_RE_NRF_NATIVE_SOURCE)
#define C3_BIS_COMPONENT_RX_START (C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD && !C3_CIS_RE_NATIVE_CONTRACT_PROBE && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && CONFIG_C3_CIS_RE_RX_PARAM_PROBE && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
#define C3_BIS_COMPONENT_OWNER (C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD && !C3_CIS_RE_NATIVE_CONTRACT_PROBE && CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST)
#define C3_BIS_COMPONENT_ROUTER (C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD && !C3_CIS_RE_NATIVE_CONTRACT_PROBE && C3_CIS_RE_BIG_CONTROL_RX_PROBE && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED)
#define C3_BIS_COMPONENT_ENCODED (C3_BIS_COMPONENT_RX_START && CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED && !C3_CIS_RE_NRF_NATIVE_SOURCE)
#define C3_BIS_COMPONENT_PROFILE (C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD && CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED && !C3_CIS_RE_NATIVE_CONTRACT_PROBE)
#include "c3_base.h"
#if !C3_CIS_RE_LEAN_BUILD
#include "c3_bis_rx_loop.h"
#include "c3_bis_rx_policy.h"
#endif
#include "c3_broadcast_select.h"
#include "c3_adv_reassembly.h"
#include "c3_task_handoff.h"
#if CONFIG_C3_CIS_RE_LC3_SMOKE_TEST && !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
#include "encoder/esp_audio_enc.h"
#include "encoder/impl/esp_lc3_enc.h"
#endif
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#if CONFIG_C3_CIS_RE_LARGE_GATT_READ
#include "host/ble_att.h"
#endif
#if CONFIG_C3_CIS_RE_DTM_RX_TEST
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#define C3_TEST_SERVICE_UUID 0xFFF0
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "c3_acl_controller_rx.h"
#include "c3_acl_controller_noop.h"
#include "mixed_sched_activator.h"
#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#endif
#endif
#include "ble_console.h"
#if C3_SAMPLE_BAP_FRONTEND
#include "c3_bap_receiver.h"
#endif
#define C3_TEST_VALUE_UUID 0xFFF1

static const char *TAG = "c3_cis_baseline";
#if C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
static c3_native_receiver_client_t receiver_native_client;
#define receiver_native_application receiver_native_client.application
static esp_ble_iso_big_t *receiver_native_big;
static unsigned receiver_native_valid,receiver_native_missing,receiver_native_errors;
static unsigned receiver_native_connections,receiver_native_disconnections;
#else
#include "native_bis_app.h"
static native_bis_app_t receiver_native_application;
#define receiver_native_big receiver_native_application.big
#define receiver_native_valid receiver_native_application.valid
#define receiver_native_missing receiver_native_application.missing
#define receiver_native_errors receiver_native_application.errors
#define receiver_native_connections receiver_native_application.connections
#define receiver_native_disconnections receiver_native_application.disconnections
#define receiver_native_path_error receiver_native_application.path_error
#endif
static void receiver_native_result(esp_err_t rc)
{
    if(rc!=ESP_OK) ++receiver_native_errors;
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_result(rc);
#endif
}
#endif

static uint8_t own_addr_type;
static uint16_t connection_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t test_value_handle;
static uint32_t test_read_count;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
#define C3_RECOVERY_RTC_MAGIC UINT32_C(0xc3b150e1)
static RTC_NOINIT_ATTR struct {
    uint32_t magic;
    uint32_t restarts;
    uint32_t reason;
    uint32_t clean;
    uint32_t frames;
    uint32_t rx_ev;
    uint32_t noop_flags;
    uint32_t rx_flags;
} s_recovery_rtc;
#endif
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
static c3_bis_acquisition_t periodic_acquisition;
static void start_periodic_sync_probe(void);
#endif
#if CONFIG_C3_CIS_RE_DTM_RX_TEST && !C3_CIS_RE_LEAN_BUILD
static bool dtm_test_active;
static unsigned rx_session_number = 1u;
#endif
#if CONFIG_C3_CIS_RE_PASSIVE_SCAN_TEST
static uint32_t passive_scan_reports;
static bool passive_scan_started;

#if CONFIG_C3_CIS_RE_SCAN_AA_TEST
/* Raw ABI evidence: controller vshci_task.o splits the vendor command's four
 * bytes into two 16-bit halves, calls esp_ble_scan_aa_setting in that order,
 * and treats return 0 as success. The controller wrapper tail-calls
 * ble_ll_scan_aa_setting. This is a controller QA setting, not a public IDF
 * API. */
extern int esp_ble_scan_aa_setting(uint16_t aa_low, uint16_t aa_high);

static uint8_t scan_aa_test_stage;

static void start_scan_aa_test_stage(uint8_t stage);
#endif

static int
passive_scan_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        ++passive_scan_reports;
        return 0;

    case BLE_GAP_EVENT_DISC_COMPLETE:
        passive_scan_started = false;
#if CONFIG_C3_CIS_RE_SCAN_AA_TEST
        ESP_LOGI(TAG,
                 "scan AA A/B stage=%u complete; reason=%d reports=%" PRIu32,
                 (unsigned)scan_aa_test_stage, event->disc_complete.reason,
                 passive_scan_reports);
        if (event->disc_complete.reason == 0 && scan_aa_test_stage < 2u) {
            start_scan_aa_test_stage((uint8_t)(scan_aa_test_stage + 1u));
        } else if (scan_aa_test_stage >= 2u) {
            ESP_LOGI(TAG, "scan AA A/B complete; standard advertising AA restored");
        }
#else
        ESP_LOGI(TAG, "passive coexistence scan complete; reason=%d reports=%" PRIu32,
                 event->disc_complete.reason, passive_scan_reports);
#endif
        return 0;

    default:
        return 0;
    }
}

#if CONFIG_C3_CIS_RE_SCAN_AA_TEST
static void
start_scan_aa_test_stage(uint8_t stage)
{
    const struct ble_gap_disc_params params = {
        .itvl = 0x20,
        .window = 0x10,
        .filter_policy = BLE_HCI_SCAN_FILT_NO_WL,
        .passive = 1,
        .filter_duplicates = 1,
    };
    const uint32_t aa = stage == 1u ? UINT32_C(0x71764129) : UINT32_C(0x8e89bed6);
    int rc;

    scan_aa_test_stage = stage;
    passive_scan_reports = 0;
    rc = esp_ble_scan_aa_setting((uint16_t)aa, (uint16_t)(aa >> 16));
    if (rc != 0) {
        ESP_LOGE(TAG, "scan AA QA setter rejected stage=%u aa=%08" PRIx32 " rc=%d",
                 (unsigned)stage, aa, rc);
        (void)esp_ble_scan_aa_setting(UINT16_C(0xbed6), UINT16_C(0x8e89));
        return;
    }

    rc = ble_gap_disc(own_addr_type, 2000, &params, passive_scan_event, NULL);
    if (rc == 0) {
        passive_scan_started = true;
        ESP_LOGI(TAG, "started scan AA A/B stage=%u aa=%08" PRIx32,
                 (unsigned)stage, aa);
    } else {
        ESP_LOGE(TAG, "scan AA A/B start failed at stage=%u rc=%d; restoring stock AA",
                 (unsigned)stage, rc);
        (void)esp_ble_scan_aa_setting(UINT16_C(0xbed6), UINT16_C(0x8e89));
    }
}
#endif

static void
start_passive_scan_test(void)
{
#if CONFIG_C3_CIS_RE_SCAN_AA_TEST
    if (passive_scan_started) {
        return;
    }
    start_scan_aa_test_stage(0u);
#else
    const struct ble_gap_disc_params params = {
        .itvl = 0x20,
        .window = 0x10,
        .filter_policy = BLE_HCI_SCAN_FILT_NO_WL,
        .passive = 1,
        .filter_duplicates = 1,
    };
    int rc;

    if (passive_scan_started) {
        return;
    }
    passive_scan_reports = 0;
    rc = ble_gap_disc(own_addr_type, 2000, &params, passive_scan_event, NULL);
    if (rc == 0) {
        passive_scan_started = true;
        ESP_LOGI(TAG, "started 2s NimBLE passive scan during ACL; interval=20ms window=10ms");
    } else {
        ESP_LOGW(TAG, "passive coexistence scan start failed: %d", rc);
    }
#endif
}
#endif

#if CONFIG_C3_CIS_RE_LC3_SMOKE_TEST && !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
static c3_lc3_decoder_t s_lc3_smoke_decoder = C3_LC3_DECODER_INITIALIZER;
static int16_t s_lc3_smoke_input[C3_LC3_PCM_SAMPLES];
static uint8_t s_lc3_smoke_encoded[C3_LC3_FRAME_BYTES];

static void
run_lc3_decoder_smoke_test(void)
{
    const int16_t *pcm = NULL;
    size_t pcm_bytes = 0u;
    esp_audio_err_t rc;
    void *encoder = NULL;
    esp_lc3_enc_config_t enc_config = ESP_LC3_ENC_CONFIG_DEFAULT();
    esp_audio_enc_in_frame_t input = {
        .buffer = (uint8_t *)s_lc3_smoke_input,
        .len = sizeof(s_lc3_smoke_input),
    };
    esp_audio_enc_out_frame_t encoded = {
        .buffer = s_lc3_smoke_encoded,
        .len = sizeof(s_lc3_smoke_encoded),
    };

    for (size_t i = 0; i < C3_LC3_PCM_SAMPLES; ++i) {
        int32_t ramp = (int32_t)(i % 64u) - 32;
        s_lc3_smoke_input[i] = (int16_t)(ramp * 512);
    }

    enc_config.channel = ESP_AUDIO_MONO;
    enc_config.nbyte = C3_LC3_FRAME_BYTES;
    rc = esp_lc3_enc_open(&enc_config, sizeof(enc_config), &encoder);
    if (rc != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "LC3 encoder open failed: %d", (int)rc);
        return;
    }

    rc = esp_lc3_enc_process(encoder, &input, &encoded);
    esp_lc3_enc_close(encoder);
    if (rc != ESP_AUDIO_ERR_OK || encoded.encoded_bytes != C3_LC3_FRAME_BYTES) {
        ESP_LOGE(TAG, "LC3 encoder smoke failed: rc=%d bytes=%u",
                 (int)rc, (unsigned)encoded.encoded_bytes);
        return;
    }

    rc = c3_lc3_decoder_open(&s_lc3_smoke_decoder);

    if (rc != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "LC3 decoder open failed: %d", (int)rc);
        return;
    }

    c3_lc3_decode_result_t decode_rc = c3_lc3_decoder_decode(
        &s_lc3_smoke_decoder, s_lc3_smoke_encoded, encoded.encoded_bytes,
        false, &pcm, &pcm_bytes);
    ESP_LOGI(TAG, "LC3 roundtrip smoke: encode_bytes=%u decode_rc=%d pcm_bytes=%u",
             (unsigned)encoded.encoded_bytes, (int)decode_rc, (unsigned)pcm_bytes);

    decode_rc = c3_lc3_decoder_decode(
        &s_lc3_smoke_decoder, NULL, 0u, true, &pcm, &pcm_bytes);
    ESP_LOGI(TAG, "LC3 PLC smoke: decode_rc=%d pcm_bytes=%u",
             (int)decode_rc, (unsigned)pcm_bytes);
    (void)pcm;

    rc = c3_lc3_decoder_close(&s_lc3_smoke_decoder);
    if (rc != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "LC3 decoder close failed: %d", (int)rc);
    }
}
#endif

static int
test_value_access(uint16_t conn_handle, uint16_t attr_handle,
                  struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    uint8_t value[4];
    uint32_t count;
    int rc;

    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    count = ++test_read_count;
    value[0] = (uint8_t)count;
    value[1] = (uint8_t)(count >> 8);
    value[2] = (uint8_t)(count >> 16);
    value[3] = (uint8_t)(count >> 24);
    rc = os_mbuf_append(ctxt->om, value, sizeof(value));
#if CONFIG_C3_CIS_RE_LARGE_GATT_READ
    /* Normal Host-task diagnostic. Static padding; stock NimBLE owns mbufs.
     * A 255-byte value gives 260 bytes with ATT/L2CAP headers, exceeding a
     * negotiated 251-octet LL data PDU. Confirm fragmentation on the air. */
    static const uint8_t padding[251] = {0};
    uint16_t mtu = ble_att_mtu(conn_handle);
    uint16_t length = mtu > 256u ? 255u : (mtu > 5u ? mtu - 1u : 4u);
    if (rc == 0 && length > sizeof(value))
        rc = os_mbuf_append(ctxt->om, padding, length - sizeof(value));
#endif
    return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static const struct ble_gatt_svc_def test_gatt_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(C3_TEST_SERVICE_UUID),
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = BLE_UUID16_DECLARE(C3_TEST_VALUE_UUID),
                .access_cb = test_value_access,
                .val_handle = &test_value_handle,
                .flags = BLE_GATT_CHR_F_READ,
            },
            { 0 },
        },
    },
    { 0 },
};

static void start_advertising(void);

#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST


typedef struct { int64_t previous_payload_us; unsigned payloads_drained; } periodic_observation_t;
static periodic_observation_t periodic_observation;
static void observe_periodic_report(const c3_bis_periodic_report_t *record,void *context)
{
    periodic_observation_t *observer=context;
    int64_t now=esp_timer_get_time();
    if(observer->payloads_drained<4u || now-observer->previous_payload_us>=1000000) {
        ESP_LOGI(TAG,"periodic payload handle=%u len=%u copied=%u status=%u sequence=%" PRIu32 " rssi=%d ts_us=%" PRId64,
            record->handle,record->length,(unsigned)record->copied,(unsigned)record->status,
            record->sequence,(int)record->rssi,record->timestamp_us);
        unsigned dump_length=record->copied>64u?16u:record->copied;
        ESP_LOG_BUFFER_HEX_LEVEL(TAG,record->data,dump_length,ESP_LOG_INFO);
        observer->previous_payload_us=now;
    }
    ++observer->payloads_drained;
}
static atomic_uint observed_base_frame_bytes=100u;
static atomic_uint observed_base_presentation_delay_us=20000u;
static void observe_candidate(c3_bis_rx_candidate_result_t result,const c3_bis_rx_candidate_t *candidate,void *context)
{
    (void)context;
    if(result==C3_BIS_RX_CANDIDATE_ACCEPTED && candidate) {
        const c3_base_selection_t *selection=&candidate->base;
        if(selection->frame_bytes>=20u && selection->frame_bytes<=128u)
            atomic_store_explicit(&observed_base_frame_bytes,selection->frame_bytes,memory_order_release);
        if(selection->presentation_delay_us<=0xffffffu)
            atomic_store_explicit(&observed_base_presentation_delay_us,selection->presentation_delay_us,memory_order_release);
        ESP_LOGI(TAG,"BASE BIS=%u rate=%" PRIu32 " frame=%u presentation_delay_us=%" PRIu32,
            selection->bis_index,selection->sample_rate_hz,selection->frame_bytes,selection->presentation_delay_us);
    } else if(result==C3_BIS_RX_CANDIDATE_MALFORMED) ESP_LOGW(TAG,"Malformed periodic AdvData rejected");
    else if(result==C3_BIS_RX_CANDIDATE_UNSUPPORTED) ESP_LOGW(TAG,"BASE selection rejected or incompatible with BIGInfo");
}
static void observe_announcement(const c3_bis_announcement_t *record,void *context)
{
    (void)context;
    ESP_LOGI(TAG,"extended report address_raw=%02x:%02x:%02x:%02x:%02x:%02x type=%u sid=%u pa_interval=%u phy=%u/%u rssi=%d",
        record->address[0],record->address[1],record->address[2],record->address[3],record->address[4],record->address[5],
        record->address_type,record->sid,record->periodic_interval,record->primary_phy,record->secondary_phy,(int)record->rssi);
}
static void observe_source(const c3_bis_announcement_t *record,uint32_t id,bool selected,void *context)
{
    (void)context;
    ESP_LOGI(TAG,"broadcast announcement id=%06" PRIx32 " sid=%u",id,record->sid);
    if(selected) ESP_LOGI(TAG,"selected broadcast id=%06" PRIx32 " sid=%u",id,record->sid);
}
static const c3_bis_acquisition_observers_t periodic_observers={
    .report=observe_periodic_report,.candidate=observe_candidate,
    .announcement=observe_announcement,.source=observe_source};

static void
periodic_metrics(void *arg)
{
    static bool previous_established = false;
    static uint32_t previous_reports = 0;
    static unsigned previous_ext_reports = 0;
    static unsigned previous_candidates = 0;
    static unsigned previous_error = 0;
    static unsigned previous_sync_status = UINT_MAX;
    static int64_t previous_summary_us = 0;
    static int64_t previous_stack_log_us = 0;
    (void)arg;
    bool established=atomic_load_explicit(&periodic_acquisition.owner.sync_established,memory_order_acquire);
    uint32_t reports = atomic_load_explicit(&periodic_acquisition.gap.report_count,
                                            memory_order_relaxed);
    unsigned ext_reports = atomic_load_explicit(&periodic_acquisition.gap.ext_report_count,
                                                memory_order_relaxed);
    unsigned candidates = atomic_load_explicit(&periodic_acquisition.gap.ext_candidate_count,
                                               memory_order_relaxed);
    unsigned error = atomic_load_explicit(&periodic_acquisition.drain.callback_error,
                                          memory_order_relaxed);
    unsigned sync_status = atomic_load_explicit(&periodic_acquisition.gap.status,
                                                memory_order_relaxed);
    bool requested = atomic_load_explicit(&periodic_acquisition.owner.sync_requested,
                                          memory_order_acquire);
    unsigned tail = atomic_load_explicit(&periodic_acquisition.reports.tail,
                                         memory_order_relaxed);
    unsigned head = atomic_load_explicit(&periodic_acquisition.reports.head,
                                         memory_order_acquire);
    bool have_report = tail != head;
    int64_t now_us = esp_timer_get_time();
    if (now_us - previous_stack_log_us >= 5000000) {
        ESP_LOGI(TAG, "periodic logger minimum free stack=%u bytes",
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
        previous_stack_log_us = now_us;
    }
    if (now_us - previous_summary_us >= 1000000 &&
        (established != previous_established || reports != previous_reports ||
        ext_reports != previous_ext_reports || candidates != previous_candidates ||
        error != previous_error || sync_status != previous_sync_status ||
        have_report)) {
        ESP_LOGI(TAG,
                 "periodic sync established=%u handle=%u reports=%" PRIu32
                 " failed=%u dropped=%u ext_reports=%u candidates=%u requested=%u attempts=%u sync_status=%u request_error=%u",
                 (unsigned)established,
                 atomic_load_explicit(&periodic_acquisition.owner.sync_handle, memory_order_relaxed),
                 reports,
                 atomic_load_explicit(&periodic_acquisition.gap.report_fail_count,
                                      memory_order_relaxed),
                 atomic_load_explicit(&periodic_acquisition.reports.dropped,
                                      memory_order_relaxed), ext_reports,
                 candidates, (unsigned)requested,
                 atomic_load_explicit(&periodic_acquisition.owner.sync_attempts,
                                      memory_order_relaxed),
                 sync_status, error);
        previous_established = established;
        previous_reports = reports;
        previous_ext_reports = ext_reports;
        previous_candidates = candidates;
        previous_sync_status = sync_status;
        previous_error = error;
        previous_summary_us = now_us;
    }
}

static void
start_periodic_sync_probe(void)
{
    int rc=c3_bis_acquisition_begin(&periodic_acquisition,&periodic_observers,
        &periodic_observation,periodic_metrics,own_addr_type,
        CONFIG_C3_CIS_RE_PERIODIC_SCAN_DUP_FILTER);
    ESP_LOGI(TAG,"periodic-sync extended scan start rc=%d",rc);
}
#endif

#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST && !C3_CIS_RE_LEAN_BUILD
/* Called only from the main acquisition wait, never from the GAP callback or
 * logger. Main cannot simultaneously be handing off that PA slot to RX. */
static bool acquisition_acl_idle(void *context)
{
    (void)context;
    return connection_handle == BLE_HS_CONN_HANDLE_NONE;
}
#endif
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST && C3_CIS_RE_RX_SESSIONS == 0 && !C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_LEAN_BUILD
static bool acquisition_restart_scan(void *context)
{
    (void)context;
    if (!c3_bis_acquisition_prepare_rescan(&periodic_acquisition)) return false;
    ESP_LOGI(TAG,"Acquisition lost periodic sync; restarting discovery");
    start_periodic_sync_probe();
    return ble_gap_disc_active();
}
static bool service_reacquire_lost_sync(void)
{
    return c3_bis_acquisition_recover_owned(&periodic_acquisition,
        acquisition_acl_idle,acquisition_restart_scan,NULL);
}
#endif

#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST && CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST && !C3_CIS_RE_LEAN_BUILD
/* Main task only: logger receipt excludes an in-flight CreateSync call. */
static bool cancel_periodic_acquisition(void)
{
    return c3_bis_acquisition_cancel_owned(&periodic_acquisition);
}

#endif

static void
log_connection_parameters(uint16_t handle, const char *event_name, bool new_session)
{
    struct ble_gap_conn_desc desc;
    int rc = ble_gap_conn_find(handle, &desc);

    if (rc != 0) {
        ESP_LOGW(TAG, "%s; handle=%u; ble_gap_conn_find rc=%d",
                 event_name, (unsigned)handle, rc);
        return;
    }

    c3_llcp_link_policy_publish(handle, desc.conn_itvl,
                                 desc.sec_state.encrypted != 0, new_session);
    ESP_LOGI(TAG,
             "%s; handle=%u interval=%u*1.25ms latency=%u supervision=%u*10ms",
             event_name, (unsigned)handle, (unsigned)desc.conn_itvl,
             (unsigned)desc.conn_latency,
             (unsigned)desc.supervision_timeout);
}

#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
static atomic_uint single_acl_handle=BLE_HS_CONN_HANDLE_NONE;
#endif
static uint8_t acl_conn_upd_retries;

#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM
static void
update_rt_acl_defer_for_interval(uint16_t conn_itvl, uint16_t sup_to)
{
    if (conn_itvl == 0u) {
        c3_rt_sched_set_acl_defer_max(5u);
        c3_rt_sched_set_acl_max_evt_slots(2u);
    } else if (conn_itvl <= 16u) {
        c3_rt_sched_set_acl_defer_max(6u);
        c3_rt_sched_set_acl_max_evt_slots(2u);
    } else if (conn_itvl <= 48u) {
        c3_rt_sched_set_acl_defer_max(sup_to >= 400u ? 8u : 4u);
        c3_rt_sched_set_acl_max_evt_slots(2u);
    } else {
        c3_rt_sched_set_acl_defer_max(sup_to >= 400u ? 8u : 4u);
        c3_rt_sched_set_acl_max_evt_slots(2u);
    }
}
#endif

#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
static atomic_bool s_acl_upd_subscribed;
static atomic_bool s_acl_dle_retry_needed;
static atomic_uint s_acl_tx_octets, s_acl_tx_time, s_acl_rx_octets, s_acl_rx_time;
static atomic_uint s_acl_tx_phy, s_acl_rx_phy;
#endif

#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
enum { GAP_LOG_SLOTS = 8u };
typedef struct {
    uint8_t kind;
    uint16_t handle;
    int16_t status;
    uint16_t itvl;
    uint16_t lat;
    uint16_t to;
} gap_log_entry_t;
static gap_log_entry_t s_gap_logs[GAP_LOG_SLOTS];
static atomic_uint s_gap_log_head, s_gap_log_tail;

static void
push_gap_log(uint8_t kind, uint16_t handle, int16_t status,
             uint16_t itvl, uint16_t lat, uint16_t to)
{
    unsigned h = atomic_load_explicit(&s_gap_log_head, memory_order_relaxed);
    unsigned t = atomic_load_explicit(&s_gap_log_tail, memory_order_acquire);
    if ((unsigned)(h - t) >= GAP_LOG_SLOTS) {
        return;
    }
    s_gap_logs[h % GAP_LOG_SLOTS] = (gap_log_entry_t){
        .kind = kind,
        .handle = handle,
        .status = status,
        .itvl = itvl,
        .lat = lat,
        .to = to,
    };
    atomic_store_explicit(&s_gap_log_head, h + 1u, memory_order_release);
}

static void
drain_gap_logs(void)
{
    unsigned t = atomic_load_explicit(&s_gap_log_tail, memory_order_relaxed);
    unsigned h = atomic_load_explicit(&s_gap_log_head, memory_order_acquire);
    while (t != h) {
        const gap_log_entry_t *e = &s_gap_logs[t % GAP_LOG_SLOTS];
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
        uint32_t sw_u = 0u, hw_u = 0u, eof_late = 0u, zdrop[2] = {0};
#if C3_CIS_RE_I2S_PLAYBACK
        c3_bis_pcm_output_get_health(&sw_u, NULL, NULL, NULL);
        hw_u = c3_bis_pcm_output_get_hw_underruns();
        c3_bis_pcm_output_get_hw_diag(NULL, NULL, &eof_late, zdrop);
#endif
        uint32_t pdiag[9] = {0};
        c3_acl_controller_preflight_get_standalone_diag(pdiag);
        if (e->kind == 1u) {
            ESP_LOGW(TAG, "ACL connected t=%" PRIu32 "ms handle=%u itvl=%u hw_u=%" PRIu32
                     " sw_u=%" PRIu32 " eof_late=%" PRIu32 " zd=%" PRIu32 "/%" PRIu32
                     " poll=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
                     "(max=%" PRIu32 ")/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
                     now_ms, (unsigned)e->handle, (unsigned)e->itvl, hw_u, sw_u,
                     eof_late, zdrop[0], zdrop[1],
                     pdiag[0], pdiag[1], pdiag[2], pdiag[3], pdiag[8],
                     pdiag[4], pdiag[5], pdiag[6], pdiag[7]);
        } else if (e->kind == 2u) {
            ESP_LOGW(TAG, "ACL params updated t=%" PRIu32 "ms handle=%u status=%d itvl=%u lat=%u to=%u"
                     " hw_u=%" PRIu32 " sw_u=%" PRIu32 " eof_late=%" PRIu32 " zd=%" PRIu32 "/%" PRIu32
                     " poll=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
                     "(max=%" PRIu32 ")/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
                     now_ms, (unsigned)e->handle, (int)e->status, (unsigned)e->itvl,
                     (unsigned)e->lat, (unsigned)e->to, hw_u, sw_u,
                     eof_late, zdrop[0], zdrop[1],
                     pdiag[0], pdiag[1], pdiag[2], pdiag[3], pdiag[8],
                     pdiag[4], pdiag[5], pdiag[6], pdiag[7]);
        } else if (e->kind == 3u) {
            ESP_LOGW(TAG, "ACL disconnected t=%" PRIu32 "ms handle=%u reason=%u"
                     " hw_u=%" PRIu32 " sw_u=%" PRIu32 " eof_late=%" PRIu32 " zd=%" PRIu32 "/%" PRIu32
                     " poll=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
                     "(max=%" PRIu32 ")/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
                     now_ms, (unsigned)e->handle, (unsigned)(uint16_t)e->status, hw_u, sw_u,
                     eof_late, zdrop[0], zdrop[1],
                     pdiag[0], pdiag[1], pdiag[2], pdiag[3], pdiag[8],
                     pdiag[4], pdiag[5], pdiag[6], pdiag[7]);
        }
#if C3_CIS_RE_RT_SCHED
        c3_rt_sched_air_diag_t ad;
        c3_rt_sched_get_air_diag(&ad, true);
        c3_rt_sched_drop_diag_t dd;
        c3_rt_sched_get_drop_diag(&dd, false);
        const c3_rt_sched_t *rt = c3_rt_sched_state();
        ESP_LOGW(TAG, "AIR kind=%u pd=%u acl_ins=%" PRIu32 " node=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ")hus"
                 " desc=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ")hus"
                 " acl_air=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ")hus(n=%" PRIu32 ",ov=%" PRIu32 "/%" PRIu32 ")"
                 " bis_air=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ")hus(n=%" PRIu32 ")"
                 " rt=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "us",
                 (unsigned)e->kind, (unsigned)dd.prog_delay, ad.acl_ins_count,
                 ad.acl_node_dur_min_hus, ad.acl_node_dur_max_hus, ad.acl_node_dur_last_hus,
                 ad.acl_desc_dur_min_hus, ad.acl_desc_dur_max_hus, ad.acl_desc_dur_last_hus,
                 ad.acl_air_min_hus, ad.acl_air_max_hus, ad.acl_air_last_hus, ad.acl_ends,
                 dd.acl_overrun_count, dd.acl_overrun_max_hus,
                 ad.bis_air_min_hus, ad.bis_air_max_hus, ad.bis_air_last_hus, ad.bis_ends,
                 rt->insert_cycles_max / 160u,
                 rt->start_cycles_max / 160u,
                 rt->end_cycles_max / 160u);
        ESP_LOGW(TAG, "DROP ins=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
                 " hold=%" PRIu32 " plate=%" PRIu32 "(bar=%" PRIu32 ")"
                 " cut=%" PRIu32 "/%" PRIu32 " aprio=%" PRIu32 "(max=%u) aclose=%" PRIu32
                 " anondef=%" PRIu32 " advov=%" PRIu32 " mcap=%" PRIu32
                 " phy=%u/%u dle=%u/%u/%u/%u",
                 dd.bis_ins_refuse_early, dd.bis_ins_refuse_retained,
                 dd.bis_ins_refuse_curr, dd.bis_ins_refuse_wait,
                 dd.bis_barrier_holds, dd.bis_prep_late, dd.bis_prep_late_after_barrier,
                 dd.cutoff_ret_busy, dd.cutoff_zero,
                 dd.cutoff_acl_prio, (unsigned)dd.cutoff_acl_prio_max,
                 dd.cutoff_acl_close, dd.cutoff_acl_nondef, dd.cutoff_adv_overlap,
                 dd.acl_maxevt_caps,
                 (unsigned)atomic_load_explicit(&s_acl_tx_phy, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_acl_rx_phy, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_acl_tx_octets, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_acl_tx_time, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_acl_rx_octets, memory_order_relaxed),
                 (unsigned)atomic_load_explicit(&s_acl_rx_time, memory_order_relaxed));
#endif
        ++t;
        atomic_store_explicit(&s_gap_log_tail, t, memory_order_release);
    }
}
#endif

static void
request_acl_conn_update(uint16_t handle)
{
    /* A 420 ms central timeout covers fewer than nine ACL intervals.
     * Request a normal BLE timeout with more margin for RF gaps.
     * The audio coexistence diagnostic separately requests its
     * configured interval and zero latency through normal GAP. */
    struct ble_gap_conn_desc desc;
#if C3_CIS_RE_STANDALONE_STREAM
    if (ble_gap_conn_find(handle, &desc) == 0 &&
        (desc.supervision_timeout < 400u || desc.conn_itvl < 36u ||
         desc.conn_itvl > 80u || desc.conn_latency != 0u)) {
        struct ble_gap_upd_params params = {
            .itvl_min = 43u,
            .itvl_max = 59u,
            .latency = 0u,
            .supervision_timeout = desc.supervision_timeout < 500u ? 500u : desc.supervision_timeout,
            .min_ce_len = 0u,
            .max_ce_len = 0u,
        };
        int rc = ble_gap_update_params(handle, &params);
        ESP_LOGI(TAG, "request ACL interval=43..59*1.25ms latency=0 timeout=%u*10ms; rc=%d",
            params.supervision_timeout, rc);
        if (rc != 0) {
            ESP_LOGW(TAG, "request ACL update rc=%d", rc);
        }
        /* Bound single-packet TX airtime on the BLE console ACL link (~372 us
         * at 2M PHY for 80 B) and request 2M PHY explicitly. */
        int prc = ble_gap_set_prefered_le_phy(handle, BLE_GAP_LE_PHY_2M_MASK,
                                              BLE_GAP_LE_PHY_2M_MASK,
                                              BLE_GAP_LE_PHY_CODED_ANY);
        int drc = ble_gap_set_data_len(handle, 80u, 680u);
        if (prc != 0 || drc != 0) {
            ESP_LOGW(TAG, "request ACL PHY/DLE rc=%d/%d", prc, drc);
        }
    }
#else
    if (ble_gap_conn_find(handle, &desc) == 0 &&
        (desc.supervision_timeout < 400u ||
         ((C3_CIS_RE_ACL_BIS_AUDIO_PROBE || C3_CIS_RE_ACL_CONTROLLER_STREAM) &&
          (desc.conn_itvl != (C3_CIS_RE_ACL_CONTROLLER_STREAM?C3_SAMPLE_STREAM_ACL_INTERVAL:C3_CIS_RE_ACL_BIS_INTERVAL_UNITS) || desc.conn_latency != 0u)))) {
        struct ble_gap_upd_params params = {
            .itvl_min = C3_CIS_RE_ACL_CONTROLLER_STREAM?C3_SAMPLE_STREAM_ACL_INTERVAL:(C3_CIS_RE_ACL_BIS_AUDIO_PROBE?C3_CIS_RE_ACL_BIS_INTERVAL_UNITS:desc.conn_itvl),
            .itvl_max = C3_CIS_RE_ACL_CONTROLLER_STREAM?C3_SAMPLE_STREAM_ACL_INTERVAL:(C3_CIS_RE_ACL_BIS_AUDIO_PROBE?C3_CIS_RE_ACL_BIS_INTERVAL_UNITS:desc.conn_itvl),
            .latency = (C3_CIS_RE_ACL_BIS_AUDIO_PROBE || C3_CIS_RE_ACL_CONTROLLER_STREAM)?0u:desc.conn_latency,
            .supervision_timeout = desc.supervision_timeout<400u?400u:desc.supervision_timeout,
            .min_ce_len = 0u,
            .max_ce_len = 0u,
        };
        int rc = ble_gap_update_params(handle, &params);
        ESP_LOGI(TAG, "request ACL interval=%u*1.25ms latency=%u timeout=%u*10ms; rc=%d",
            params.itvl_min,params.latency,params.supervision_timeout,rc);
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
        if (rc != 0) {
            ESP_LOGW(TAG, "request ACL update rc=%d", rc);
        }
#endif
    }
#endif
}

static int
gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            connection_handle = event->connect.conn_handle;
            acl_conn_upd_retries = 0u;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
            atomic_store_explicit(&s_acl_upd_subscribed, false, memory_order_release);
            atomic_store_explicit(&s_acl_dle_retry_needed, false, memory_order_release);
            atomic_store_explicit(&s_acl_tx_octets, 27u, memory_order_relaxed);
            atomic_store_explicit(&s_acl_tx_time, 328u, memory_order_relaxed);
            atomic_store_explicit(&s_acl_rx_octets, 27u, memory_order_relaxed);
            atomic_store_explicit(&s_acl_rx_time, 328u, memory_order_relaxed);
            atomic_store_explicit(&s_acl_tx_phy, 1u, memory_order_relaxed);
            atomic_store_explicit(&s_acl_rx_phy, 1u, memory_order_relaxed);
#endif
            ble_console_on_connect(connection_handle);
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
            atomic_store(&single_acl_handle,connection_handle);
#endif
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0 || (C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM)
            {
                struct ble_gap_conn_desc init_desc = {0};
                if (ble_gap_conn_find(connection_handle, &init_desc) != 0) {
                    init_desc.conn_itvl = 0u;
                }
#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM
                update_rt_acl_defer_for_interval(init_desc.conn_itvl ? init_desc.conn_itvl : 12u,
                                                 init_desc.supervision_timeout);
#endif
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
                push_gap_log(1u, connection_handle, 0, init_desc.conn_itvl, 0u, 0u);
#endif
            }
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
            log_connection_parameters(connection_handle, "ACL parameters", true);
#if (CONFIG_C3_CIS_RE_PERIODIC_SYNC_ACL_COEX_TEST || C3_CIS_RE_ACL_IDENTITY_PROBE) && CONFIG_BT_NIMBLE_EXT_ADV
            /* Advertising has completed as a consequence of this connection.
             * Remove its now-unused set before allocating scan/sync state. */
            (void)ble_gap_ext_adv_remove(0);
#endif
            c3_bt_probe_link_up(connection_handle);
#endif
#endif
#if C3_CIS_RE_ACL_STREAM_SECONDS != 0
            c3_bt_probe_link_up(connection_handle);
            ESP_LOGI(TAG, "ACL connected; public HCI handle=%u",
                     (unsigned)connection_handle);
            ESP_LOGI(TAG, "GATT test service ready; read value handle=%u",
                     (unsigned)test_value_handle);
            log_connection_parameters(connection_handle, "ACL parameters", true);
#if (CONFIG_C3_CIS_RE_PERIODIC_SYNC_ACL_COEX_TEST || C3_CIS_RE_ACL_IDENTITY_PROBE) && CONFIG_BT_NIMBLE_EXT_ADV
            /* Advertising has completed as a consequence of this connection.
             * Remove its now-unused set before allocating scan/sync state. */
            int adv_rc = ble_gap_ext_adv_remove(0);
            ESP_LOGI(TAG, "remove completed advertising set after ACL connect rc=%d",
                     adv_rc);
#endif
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST && !C3_CIS_RE_ACL_IDENTITY_PROBE
            start_periodic_sync_probe();
#endif
#if CONFIG_C3_CIS_RE_PASSIVE_SCAN_TEST
            start_passive_scan_test();
#endif
            request_acl_conn_update(connection_handle);
#endif
        } else {
            ESP_LOGW(TAG, "connection failed; status=%d",
                     event->connect.status);
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        c3_llcp_link_policy_publish(BLE_HS_CONN_HANDLE_NONE, 0u, false, true);
        c3_bt_probe_link_down();
        ble_console_on_disconnect();
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        atomic_store_explicit(&s_acl_upd_subscribed, false, memory_order_release);
#endif
#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM
        update_rt_acl_defer_for_interval(0u, 0u);
#endif
        ESP_LOGI(TAG, "ACL disconnected; handle=%u reason=%u",
                 (unsigned)event->disconnect.conn.conn_handle,
                 (unsigned)event->disconnect.reason);
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
        push_gap_log(3u, event->disconnect.conn.conn_handle,
                     (int16_t)event->disconnect.reason, 0u, 0u, 0u);
#endif
        connection_handle = BLE_HS_CONN_HANDLE_NONE;
        acl_conn_upd_retries = 0u;
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
        atomic_store(&single_acl_handle,BLE_HS_CONN_HANDLE_NONE);
#endif
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
        {
            bool stream_clean = false;
#if C3_CIS_RE_STANDALONE_STREAM
            if (!c3_acl_controller_stream_done(&stream_clean)) {
                start_advertising();
            }
#elif C3_CIS_RE_ACL_STREAM_SECONDS == 0
            if (!c3_acl_controller_stream_done(&stream_clean) &&
                !c3_activity_guard_acl_radio_active()) {
                start_advertising();
            }
#else
            if (!c3_acl_controller_stream_done(&stream_clean)) {
                start_advertising();
            }
#endif
        }
#else
        start_advertising();
#endif
        return 0;

    case BLE_GAP_EVENT_CONN_UPDATE:
        ESP_LOGI(TAG, "connection parameters updated; handle=%u status=%d",
                 (unsigned)event->conn_update.conn_handle,
                 event->conn_update.status);
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0 || (C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM)
        {
            struct ble_gap_conn_desc upd_desc;
            bool upd_found = ble_gap_conn_find(event->conn_update.conn_handle, &upd_desc) == 0;
#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM
            if (upd_found) {
                update_rt_acl_defer_for_interval(upd_desc.conn_itvl, upd_desc.supervision_timeout);
            }
#endif
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
            push_gap_log(2u, event->conn_update.conn_handle,
                         (int16_t)event->conn_update.status,
                         upd_found ? upd_desc.conn_itvl : 0u,
                         upd_found ? upd_desc.conn_latency : 0u,
                         upd_found ? upd_desc.supervision_timeout : 0u);
#endif
        }
#endif
        if (event->conn_update.status == 0) {
            log_connection_parameters(event->conn_update.conn_handle,
                                      "updated ACL parameters", false);
#if C3_SAMPLE_CONTROLLER_AUDIO || C3_CIS_RE_ACL_BIS_AUDIO_PROBE || C3_CIS_RE_ACL_CONTROLLER_STREAM
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0) {
#if C3_SAMPLE_CONTROLLER_AUDIO
                if (desc.conn_itvl >= 48u) {
                    controller_stream_audio_allow_start();
                }
#endif
#if (C3_CIS_RE_ACL_BIS_AUDIO_PROBE || C3_CIS_RE_ACL_CONTROLLER_STREAM) && C3_CIS_RE_ACL_STREAM_SECONDS != 0
                if (acl_conn_upd_retries < 3u) {
                    const uint16_t target_itvl =
                        C3_CIS_RE_ACL_CONTROLLER_STREAM ? C3_SAMPLE_STREAM_ACL_INTERVAL
                                                        : C3_CIS_RE_ACL_BIS_INTERVAL_UNITS;
                    if (desc.conn_itvl != target_itvl || desc.conn_latency != 0u) {
                        ++acl_conn_upd_retries;
                        request_acl_conn_update(event->conn_update.conn_handle);
                    }
                }
#endif
            }
#endif
#if C3_CIS_RE_ACL_STREAM_SECONDS != 0
        } else if (acl_conn_upd_retries < 3u) {
            ++acl_conn_upd_retries;
            request_acl_conn_update(event->conn_update.conn_handle);
#endif
        }
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        log_connection_parameters(event->enc_change.conn_handle,
                                  "ACL encryption state", false);
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
#if CONFIG_C3_CIS_RE_DTM_RX_TEST && !C3_CIS_RE_LEAN_BUILD
        if (dtm_test_active) {
            ESP_LOGI(TAG, "advertising stopped for DTM RX test");
            return 0;
        }
#endif
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
        if (event->adv_complete.reason == 0 || connection_handle != BLE_HS_CONN_HANDLE_NONE) {
            return 0;
        }
        {
            bool stream_clean = false;
            if (c3_acl_controller_stream_done(&stream_clean)) {
                ESP_LOGI(TAG, "advertising complete after stream end; staying idle");
                return 0;
            }
        }
#endif
        ESP_LOGI(TAG, "advertising complete; restarting");
        start_advertising();
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        ble_console_on_subscribe(event->subscribe.attr_handle,
                                 event->subscribe.cur_notify != 0);
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        if (event->subscribe.cur_notify != 0) {
            atomic_store_explicit(&s_acl_upd_subscribed, true, memory_order_release);
        }
#endif
        return 0;

    case BLE_GAP_EVENT_MTU:
        ble_console_on_mtu(event->mtu.value);
        return 0;

    case BLE_GAP_EVENT_DATA_LEN_CHG:
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        atomic_store_explicit(&s_acl_tx_octets, event->data_len_chg.max_tx_octets, memory_order_relaxed);
        atomic_store_explicit(&s_acl_tx_time, event->data_len_chg.max_tx_time, memory_order_relaxed);
        atomic_store_explicit(&s_acl_rx_octets, event->data_len_chg.max_rx_octets, memory_order_relaxed);
        atomic_store_explicit(&s_acl_rx_time, event->data_len_chg.max_rx_time, memory_order_relaxed);
        if (event->data_len_chg.max_tx_octets > 80u || event->data_len_chg.max_tx_time > 680u) {
            atomic_store_explicit(&s_acl_dle_retry_needed, true, memory_order_release);
        }
#endif
        return 0;

    case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        if (event->phy_updated.status == 0) {
            atomic_store_explicit(&s_acl_tx_phy, event->phy_updated.tx_phy, memory_order_relaxed);
            atomic_store_explicit(&s_acl_rx_phy, event->phy_updated.rx_phy, memory_order_relaxed);
            atomic_store_explicit(&s_acl_dle_retry_needed, true, memory_order_release);
        }
#endif
        return 0;

    default:
        return 0;
    }
}

static void
start_advertising(void)
{
#if CONFIG_BT_NIMBLE_EXT_ADV
#if C3_SAMPLE_BLE_CONSOLE
    static const uint8_t adv_data[] = {
        0x02, 0x01, 0x06,
        0x03, 0x03, 0xf0, 0xff,
        0x0d, 0x09, 'C', '3', '-', 'B', 'I', 'S', '-',
        'A', 'u', 'd', 'i', 'o',
    };
    static const uint8_t rsp_data[] = {
        0x11, 0x07,
        0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
        0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e,
    };
    (void)ble_gap_ext_adv_stop(0);
    (void)ble_gap_ext_adv_remove(0);
#else
    static const uint8_t adv_data[] = {
        0x02, 0x01, 0x06,
        0x03, 0x03, 0xf0, 0xff,
        0x10, 0x09, 'C', '3', '-', 'C', 'I', 'S', '-',
        'b', 'a', 's', 'e', 'l', 'i', 'n', 'e',
    };
#endif
    const struct ble_gap_ext_adv_params ext_params = {
        .connectable = 1,
        .scannable = 1,
        .legacy_pdu = 1,
        .itvl_min = C3_CIS_RE_STANDALONE_STREAM ? 160u : BLE_GAP_ADV_FAST_INTERVAL1_MIN,
        .itvl_max = C3_CIS_RE_STANDALONE_STREAM ? 200u : BLE_GAP_ADV_FAST_INTERVAL1_MAX,
        .channel_map = C3_CIS_RE_STANDALONE_STREAM ? 0x01 : 0x07,
        .own_addr_type = own_addr_type,
        .primary_phy = BLE_HCI_LE_PHY_1M,
        .secondary_phy = BLE_HCI_LE_PHY_1M,
        .tx_power = 127,
        .sid = 0,
    };
    struct os_mbuf *data;
    int rc;

    rc = ble_gap_ext_adv_configure(0, &ext_params, NULL, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "configuring legacy extended advertising failed: %d", rc);
        return;
    }
    data = os_msys_get_pkthdr(sizeof(adv_data), 0);
    if (data == NULL || os_mbuf_append(data, adv_data, sizeof(adv_data)) != 0) {
        if (data != NULL) {
            os_mbuf_free_chain(data);
        }
        ESP_LOGE(TAG, "allocating legacy extended advertising data failed");
        return;
    }
    rc = ble_gap_ext_adv_set_data(0, data);
#if C3_SAMPLE_BLE_CONSOLE
    if (rc == 0) {
        struct os_mbuf *rsp = os_msys_get_pkthdr(sizeof(rsp_data), 0);
        if (rsp == NULL || os_mbuf_append(rsp, rsp_data, sizeof(rsp_data)) != 0) {
            if (rsp != NULL) {
                os_mbuf_free_chain(rsp);
            }
            ESP_LOGE(TAG, "allocating extended scan response data failed");
            return;
        }
        rc = ble_gap_ext_adv_rsp_set_data(0, rsp);
    }
#endif
    if (rc == 0) {
        rc = ble_gap_ext_adv_start(0, 0, 0);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "starting legacy extended advertising failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "connectable advertising started (extended API, legacy PDUs)");
    }
#else
    struct ble_hs_adv_fields fields;
    struct ble_gap_adv_params params;
    const char *name = "C3-CIS-baseline";
    int rc;

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)name;
    fields.name_len = strlen(name);
    fields.name_is_complete = 1;
    fields.uuids16 = (ble_uuid16_t[]) { BLE_UUID16_INIT(C3_TEST_SERVICE_UUID) };
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "setting advertising fields failed: %d", rc);
        return;
    }

    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER,
                           &params, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "starting advertising failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "connectable advertising started");
    }
#endif
}

#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
#include "c3_acl_bis_single.h"
#include "c3_sync_probe.h"
#include "c3_bis_handoff.h"
#include "acl_bis_audio_probe.h"
static StaticTask_t single_tcb;
static StackType_t single_stack[4096/sizeof(StackType_t)];
static void single_bis_task(void *arg)
{
    (void)arg;c3_biginfo_t info;c3_bis_plan_t plan;bool have=false;
    for(unsigned i=0;i<1000u && !have;++i) {
        have=c3_sync_probe_get_bis_candidate(&info,&plan);
        if(!have)vTaskDelay(pdMS_TO_TICKS(10));
    }
    if(!have || !c3_bis_acquisition_cancel_owned(&periodic_acquisition) ||
       connection_handle!=BLE_HS_CONN_HANDLE_NONE || !c3_bis_handoff_controller_reset(&plan)) {
        ESP_LOGE(TAG,"Single BIS/ACL acquisition/reset failed before ACL; no RX insertion");goto done;
    }
    int64_t saved_us=esp_timer_get_time();
    start_advertising();
    ESP_LOGI(TAG,"Single BIS/ACL cached source ready; waiting up to15seconds for ACL");
    while(atomic_load(&single_acl_handle)==BLE_HS_CONN_HANDLE_NONE && esp_timer_get_time()-saved_us<15000000)
        vTaskDelay(pdMS_TO_TICKS(10));
    if(atomic_load(&single_acl_handle)==BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGE(TAG,"Single BIS/ACL no central; no RX insertion");goto done;
    }
    uint16_t handle=atomic_load(&single_acl_handle);
    vTaskDelay(pdMS_TO_TICKS(500));
    ESP_LOGI(TAG,"Single BIS/ACL saved anchor age_us=%" PRId64,esp_timer_get_time()-saved_us);
#if C3_CIS_RE_ACL_BIS_AUDIO_PROBE
    bool audio_result=acl_bis_audio_probe(handle,&info,&plan);
    ESP_LOGI(TAG,"BIS/ACL audio result=%u still_connected=%u",audio_result,atomic_load(&single_acl_handle)==handle);
#else
    unsigned passed=0;
    for(unsigned attempt=0;attempt<16u;++attempt) {
        bool result=atomic_load(&single_acl_handle)==handle &&
            esp_timer_get_time()-saved_us<15000000 && c3_acl_bis_single_run(handle,&info,&plan);
        ESP_LOGI(TAG,"Single BIS/ACL attempt=%u result=%u handle=%u still_connected=%u",
            attempt+1u,result,handle,atomic_load(&single_acl_handle)==handle);
        if(!result)break; /* Never retry after an ambiguous receipt or miss. */
        ++passed;vTaskDelay(pdMS_TO_TICKS(20));
    }
    ESP_LOGI(TAG,"BIS/ACL bounded sequence passed=%u requested=16 still_connected=%u",
        passed,atomic_load(&single_acl_handle)==handle);
#endif
done:
    for(;;)vTaskSuspend(NULL);
}
#endif

#if C3_CIS_RE_ACL_CONTROLLER_BIS
#include "c3_acl_controller_rx.h"
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#include "mixed_sched_activator.h"
#endif
#if C3_SAMPLE_CONTROLLER_AUDIO
#include "controller_stream_audio.h"
#endif
#include "c3_sync_probe.h"
#include "c3_bis_handoff.h"
static StaticTask_t controller_source_tcb;
static StackType_t controller_source_stack[3072/sizeof(StackType_t)];
#if C3_SAMPLE_BLE_CONSOLE
static void console_status_cb(void)
{
    uint32_t frames = 0u, valid[2] = {0}, plc[2] = {0}, dropped = 0u, avg_dec = 0u, max_dec = 0u;
#if C3_SAMPLE_CONTROLLER_AUDIO
    controller_stream_audio_get_stats(&frames, valid, plc, &dropped, &avg_dec, &max_dec);
#endif
    int32_t ppm = 0;
    (void)c3_acl_controller_rx_clock_ppm(&ppm);
    uint32_t ev = 0u, rgood[2] = {0}, rmiss[2] = {0}, cgood[3] = {0};
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    c3_acl_controller_rx_get_stats(&ev, rgood, rmiss, cgood);
#endif
    uint32_t rt_ins = 0u, rt_max_us = 0u, rt_start_us = 0u, rt_end_us = 0u;
#if C3_CIS_RE_RT_SCHED
    const c3_rt_sched_t *rt = c3_rt_sched_state();
    rt_ins = rt->inserts;
    rt_max_us = rt->insert_cycles_max / 160u;
    rt_start_us = rt->start_cycles_max / 160u;
    rt_end_us = rt->end_cycles_max / 160u;
#endif
    uint16_t acl_itvl = 0u;
    uint8_t tx_phy = 0u, rx_phy = 0u;
    uint16_t h = connection_handle;
    if (h != BLE_HS_CONN_HANDLE_NONE) {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(h, &desc) == 0) {
            acl_itvl = desc.conn_itvl;
        }
        (void)ble_gap_read_le_phy(h, &tx_phy, &rx_phy);
    }
    uint32_t i2s_u = 0u, i2s_hw_u = 0u;
    uint32_t eof_min = 0u, eof_max = 0u, eof_late = 0u, zdrop[2] = {0};
    int32_t ph_us = 0, ph_min = 0, ph_max = 0;
#if C3_CIS_RE_I2S_PLAYBACK
    c3_bis_pcm_output_get_health(&i2s_u, NULL, NULL, NULL);
    i2s_hw_u = c3_bis_pcm_output_get_hw_underruns();
    c3_bis_pcm_output_get_hw_diag(&eof_min, &eof_max, &eof_late, zdrop);
    c3_bis_pcm_output_get_phase(&ph_us, &ph_min, &ph_max, NULL);
#endif
    ble_console_printf(
        "[STAT] frames=%" PRIu32 " valid=%" PRIu32 "/%" PRIu32 " plc=%" PRIu32 "/%" PRIu32
        " drop=%" PRIu32 " i2s_u=%" PRIu32 " dec=%" PRIu32 "/%" PRIu32 "us ppm=%" PRId32 " ram=%u\n",
        frames, valid[0], valid[1], plc[0], plc[1], dropped, i2s_u, avg_dec, max_dec, ppm,
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
#if C3_CIS_RE_I2S_PLAYBACK
    ble_console_printf(
        "[I2S] phase=%" PRId32 "us (%" PRId32 "..%" PRId32 ") sw_u=%" PRIu32 " hw_u=%" PRIu32
        " eof=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ") zd=%" PRIu32 "/%" PRIu32 "\n",
        ph_us, ph_min, ph_max, i2s_u, i2s_hw_u, eof_min, eof_max, eof_late, zdrop[0], zdrop[1]);
#endif
    uint32_t pdiag[9] = {0};
    c3_acl_controller_preflight_get_standalone_diag(pdiag);
    ble_console_printf(
        "[POLL] prog=%" PRIu32 " arb=%" PRIu32 " wclose=%" PRIu32 " aprio=%" PRIu32 "(max=%" PRIu32 ")"
        " aclose=%" PRIu32 " anondef=%" PRIu32 " astreak=%" PRIu32 " fail=%" PRIu32 "\n",
        pdiag[0], pdiag[1], pdiag[2], pdiag[3], pdiag[8],
        pdiag[4], pdiag[5], pdiag[6], pdiag[7]);
#if C3_CIS_RE_RT_SCHED
    c3_rt_sched_air_diag_t ad;
    c3_rt_sched_get_air_diag(&ad, false);
    ble_console_printf(
        "[AIR] ins=%" PRIu32 " node=%" PRIu32 "..%" PRIu32 " desc=%" PRIu32 "..%" PRIu32
        " acl=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ") bis=%" PRIu32 "..%" PRIu32 "(%" PRIu32 ")\n",
        ad.acl_ins_count, ad.acl_node_dur_min_hus, ad.acl_node_dur_max_hus,
        ad.acl_desc_dur_min_hus, ad.acl_desc_dur_max_hus,
        ad.acl_air_min_hus, ad.acl_air_max_hus, ad.acl_ends,
        ad.bis_air_min_hus, ad.bis_air_max_hus, ad.bis_ends);
#endif
    ble_console_printf(
        "[STAT] rx_ev=%" PRIu32 " good=%" PRIu32 "/%" PRIu32 " miss=%" PRIu32 "/%" PRIu32
        " copy=%" PRIu32 "/%" PRIu32 "/%" PRIu32 " rt_ins=%" PRIu32
        " rt_max=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "us acl_itvl=%u phy=%u/%u\n",
        ev, rgood[0], rgood[1], rmiss[0], rmiss[1], cgood[0], cgood[1], cgood[2],
        rt_ins, rt_max_us, rt_start_us, rt_end_us, (unsigned)acl_itvl,
        (unsigned)tx_phy, (unsigned)rx_phy);
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    uint32_t ndiag[6] = {0}, rdiag[6] = {0};
    c3_acl_controller_noop_get_diag(ndiag);
    c3_acl_controller_rx_get_diag(rdiag);
    uint32_t restarts = 0u;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
    restarts = (s_recovery_rtc.magic == C3_RECOVERY_RTC_MAGIC) ? s_recovery_rtc.restarts : 0u;
#endif
    ble_console_printf(
        "[DIAG] lease=%" PRIu32 " batch=%" PRIu32 " fault=%" PRIu32 "/%" PRIu32
        " planned=%02" PRIx32 " st=%07" PRIx32 " late=%" PRIu32 "/%" PRIu32
        " miss_all=%" PRIu32 "/%" PRIu32 " restarts=%" PRIu32 "\n",
        ndiag[0], ndiag[1] & 0xffu, (ndiag[1] >> 8) & 0xffu, rdiag[0],
        (ndiag[1] >> 16) & 0xffu, ndiag[2], rdiag[2], rdiag[3],
        rdiag[4], rdiag[5], restarts);
    c3_acl_rmt_diag_t rmtd = {0};
    c3_acl_controller_rx_get_rmt_diag(&rmtd);
    ble_console_printf(
        "[RMT] rx_hi=%" PRIu32 "us gap_min=%" PRIu32 "us bursts=%" PRIu32
        " drift=%" PRId32 "%s rej=%" PRIu32 " seq=%" PRIu32
        " wdog=%" PRIu32 "/%" PRIu32 " max=%" PRIu32 "us%s\n",
        rmtd.rx_on_high_max_us, rmtd.rx_on_low_min_us, rmtd.rx_on_bursts,
        rmtd.drift_ppm, rmtd.drift_valid ? "" : "?", rmtd.drift_rejected,
        rmtd.seq_hops, rmtd.wdog_pets, rmtd.wdog_timeouts,
        rmtd.wdog_max_gap_us, rmtd.wdog_timed_out ? " TIMEOUT" : "");
#endif
}
#endif
static void controller_source_task(void *arg)
{
    (void)arg;c3_biginfo_t info;c3_bis_plan_t plan;bool have=false;
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
    unsigned wait_ticks=0u;
    while(!have) {
        have=c3_sync_probe_get_bis_candidate(&info,&plan);
        if(have)break;
        ++wait_ticks;
        if((wait_ticks%1000u)==0u) {
            ESP_LOGW(TAG,"waiting for BIS broadcast... (%us)",wait_ticks/100u);
        }
        bool task_failed=atomic_load_explicit(&periodic_acquisition.task.failed,memory_order_acquire);
        bool scan_active=ble_gap_disc_active()!=0;
        bool sync_est=atomic_load_explicit(&periodic_acquisition.owner.sync_established,memory_order_acquire);
        if(task_failed || (wait_ticks>=1000u && (wait_ticks%1000u)==0u && !scan_active && !sync_est)) {
            if(s_recovery_rtc.magic==C3_RECOVERY_RTC_MAGIC) {
                ++s_recovery_rtc.restarts;
                s_recovery_rtc.reason=3u;
                s_recovery_rtc.clean=0u;
                s_recovery_rtc.frames=0u;
                s_recovery_rtc.rx_ev=0u;
                s_recovery_rtc.noop_flags=(uint32_t)task_failed;
                s_recovery_rtc.rx_flags=0u;
            }
            ESP_LOGW(TAG,"PA acquisition stalled (failed=%u scan=%u sync=%u); restarting",(unsigned)task_failed,(unsigned)scan_active,(unsigned)sync_est);
            vTaskDelay(pdMS_TO_TICKS(150));
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
#else
    for(unsigned i=0;i<3000u && !have;++i) {
        have=c3_sync_probe_get_bis_candidate(&info,&plan);
        if(!have)vTaskDelay(pdMS_TO_TICKS(10));
    }
#endif
    bool canceled=have && connection_handle==BLE_HS_CONN_HANDLE_NONE &&
        c3_bis_acquisition_cancel_owned(&periodic_acquisition);
    if(canceled)(void)c3_sync_probe_get_bis_candidate(&info,&plan);
    bool reset=canceled && c3_bis_handoff_controller_reset(&plan);
    bool sched_active=reset;
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
    sched_active=reset && mixed_sched_activate();
#endif
#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM
    if (sched_active) {
        update_rt_acl_defer_for_interval(0u, 0u);
    }
#endif
    unsigned frame_bytes=atomic_load_explicit(&observed_base_frame_bytes,memory_order_acquire);
    uint32_t pres_delay_us=atomic_load_explicit(&observed_base_presentation_delay_us,memory_order_acquire);
    bool audio=true;
#if C3_SAMPLE_CONTROLLER_AUDIO
    c3_bis_timing_t stream_timing={0};
    bool timing_ok=c3_bis_timing_build(&info,pres_delay_us,&stream_timing);
    ESP_LOGI(TAG, "Controller BIS timing BIG_sync_us=%u presentation_delay_us=%u extra_trim_us=%u",
             (unsigned)stream_timing.big_sync_delay_us,
             (unsigned)stream_timing.presentation_delay_us,
             (unsigned)C3_SAMPLE_I2S_EXTRA_DELAY_US);
    ESP_LOGI(TAG, "Controller BIS pre-audio frame_bytes=%u free_internal=%u largest=%u",
             frame_bytes,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    audio=sched_active && timing_ok && info.num_bis==2u && info.iso_interval==8u && info.sdu_interval_us==10000u &&
        info.max_sdu>=frame_bytes && controller_stream_audio_begin(frame_bytes,&stream_timing);
    ESP_LOGI(TAG, "Controller BIS post-audio ok=%u free_internal=%u largest=%u",
             (unsigned)audio,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
#else
    (void)pres_delay_us;
#endif
#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM
    /* Configure the controller's advertising storage before publishing the BIS
     * source. Publication releases the standalone worker to acquire its lease. */
    if (sched_active && audio) start_advertising();
#endif
    bool accepted=sched_active && audio && c3_acl_controller_rx_set_frame_bytes(frame_bytes) &&
        c3_acl_controller_rx_source_set(&info,&plan);
    if(!accepted) {
#if C3_SAMPLE_CONTROLLER_AUDIO
        if(audio)c3_acl_controller_stream_finish(false);
#endif
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#if C3_CIS_RE_RT_SCHED
        if (sched_active) {
#if C3_CIS_RE_STANDALONE_STREAM
            if (audio) {
#if CONFIG_BT_NIMBLE_EXT_ADV
                (void)ble_gap_ext_adv_stop(0);
                (void)ble_gap_ext_adv_remove(0);
#else
                if (ble_gap_adv_active()) (void)ble_gap_adv_stop();
#endif
            }
#endif
            if (!mixed_sched_retire()) {
                ESP_LOGE(TAG, "Unconfirmed scheduler retirement after source setup failure");
                for (;;) vTaskSuspend(NULL);
            }
        }
#else
        if(sched_active)(void)mixed_sched_retire();
#endif
#endif
        ESP_LOGE(TAG,"Controller BIS source failed have=%u cancel=%u reset=%u sched=%u accept=%u; no ACL/RX started",
            have,canceled,reset,sched_active,accepted);
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        if(s_recovery_rtc.magic==C3_RECOVERY_RTC_MAGIC) {
            ++s_recovery_rtc.restarts;
            s_recovery_rtc.reason=4u;
            s_recovery_rtc.clean=0u;
            s_recovery_rtc.frames=0u;
            s_recovery_rtc.rx_ev=0u;
            s_recovery_rtc.noop_flags=((uint32_t)have<<0)|((uint32_t)canceled<<1)|((uint32_t)reset<<2)|((uint32_t)sched_active<<3)|((uint32_t)accepted<<4);
            s_recovery_rtc.rx_flags=0u;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_restart();
#endif
    } else {
        ESP_LOGI(TAG,"Controller BIS cached source BIS=%u AA=%08" PRIx32 " max_pdu=%u max_sdu=%u; cache age limited to15s",
            plan.bis_index,plan.access_address,info.max_pdu,info.max_sdu);
#if C3_CIS_RE_STANDALONE_STREAM
        for(unsigned w=0u;w<400u && !c3_acl_controller_noop_lease_ready();++w) {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        if(!c3_acl_controller_noop_lease_ready()) {
            ESP_LOGE(TAG,"Standalone BIS lease readiness timed out");
        }
#if C3_SAMPLE_CONTROLLER_AUDIO
        controller_stream_audio_allow_start();
#endif
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0 && C3_SAMPLE_CONTROLLER_AUDIO
        ESP_LOGW(TAG, "BIS standalone ready: frame=%uB BIG_sync=%uus pres=%uus trim=%uus free_ram=%uB ble_console=%u",
                 frame_bytes,
                 (unsigned)stream_timing.big_sync_delay_us,
                 (unsigned)stream_timing.presentation_delay_us,
                 (unsigned)C3_SAMPLE_I2S_EXTRA_DELAY_US,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)C3_SAMPLE_BLE_CONSOLE);
#endif
#elif C3_CIS_RE_ACL_STREAM_SECONDS == 0 && C3_SAMPLE_CONTROLLER_AUDIO
        ESP_LOGW(TAG, "BIS continuous ready: frame=%uB BIG_sync=%uus pres=%uus trim=%uus free_ram=%uB",
                 frame_bytes,
                 (unsigned)stream_timing.big_sync_delay_us,
                 (unsigned)stream_timing.presentation_delay_us,
                 (unsigned)C3_SAMPLE_I2S_EXTRA_DELAY_US,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
#endif
#if !(C3_CIS_RE_RT_SCHED && C3_CIS_RE_STANDALONE_STREAM)
        start_advertising();
#endif
#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
        bool clean=false;
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
        unsigned upd_wait = 0u, upd_tries = 0u;
#if C3_CIS_RE_STANDALONE_STREAM
        unsigned dle_tries = 0u, dle_wait = 0u;
#endif
#if C3_CIS_RE_LEAN_BUILD
        unsigned drain_wait = 0u;
#endif
        while (!c3_acl_controller_stream_done(&clean)) {
            uint16_t h = connection_handle;
            drain_gap_logs();
            ble_console_poll(h);
#if C3_SAMPLE_CONTROLLER_AUDIO
            controller_stream_audio_poll_health();
#endif
            if (h == BLE_HS_CONN_HANDLE_NONE) {
                upd_wait = 0u;
                upd_tries = 0u;
#if C3_CIS_RE_STANDALONE_STREAM
                dle_tries = 0u;
                dle_wait = 0u;
                atomic_store_explicit(&s_acl_dle_retry_needed, false, memory_order_release);
#endif
            } else {
#if C3_CIS_RE_STANDALONE_STREAM
                if (dle_tries < 3u) {
                    if (dle_wait < 10u) {
                        ++dle_wait;
                    } else {
                        unsigned tx_oct = atomic_load_explicit(&s_acl_tx_octets, memory_order_relaxed);
                        unsigned tx_time = atomic_load_explicit(&s_acl_tx_time, memory_order_relaxed);
                        unsigned tx_phy = atomic_load_explicit(&s_acl_tx_phy, memory_order_relaxed);
                        bool trig_dle = atomic_exchange_explicit(&s_acl_dle_retry_needed, false, memory_order_acq_rel);
                        bool over_cap = (tx_oct > 80u || tx_time > 680u);
                        if (over_cap || (trig_dle && tx_phy == BLE_GAP_LE_PHY_2M && tx_oct < 80u)) {
                            int drc = ble_gap_set_data_len(h, 80u, 680u);
                            ++dle_tries;
                            dle_wait = 0u;
                            ESP_LOGW(TAG, "request ACL DLE 80/680 try=%u rc=%d cur=%u/%u phy=%u",
                                     dle_tries, drc, tx_oct, tx_time, tx_phy);
                        }
                    }
                }
#endif
                if (upd_tries < (C3_CIS_RE_STANDALONE_STREAM ? 3u : 5u)) {
                    struct ble_gap_conn_desc desc;
                    bool itvl_ok = false;
                    if (ble_gap_conn_find(h, &desc) == 0) {
                        itvl_ok = C3_CIS_RE_STANDALONE_STREAM
                            ? (desc.conn_itvl >= 36u && desc.conn_itvl <= 80u && desc.conn_latency == 0u && desc.supervision_timeout >= 400u)
                            : (desc.conn_itvl >= 48u);
                    }
                if (itvl_ok) {
                    upd_tries = C3_CIS_RE_STANDALONE_STREAM ? 3u : 5u;
                } else {
#if C3_CIS_RE_STANDALONE_STREAM
                    bool trig = (upd_tries == 0u &&
                        atomic_exchange_explicit(&s_acl_upd_subscribed, false, memory_order_acq_rel));
                    unsigned thresh = (upd_tries == 0u ? 30u : 40u);
                    if (trig || ++upd_wait >= thresh) {
                        upd_wait = 0u;
                        ++upd_tries;
                        request_acl_conn_update(h);
                    }
#else
                    ++upd_wait;
                    unsigned thresh = (upd_tries == 0u ? 6u : 12u);
                    if (upd_wait >= thresh) {
                        upd_wait = 0u;
                        ++upd_tries;
                        request_acl_conn_update(h);
                    }
#endif
                }
            }
            }
#if C3_CIS_RE_LEAN_BUILD
            if (++drain_wait >= 20u) {
                drain_wait = 0u;
                c3_acl_controller_preflight_drain();
            }
#endif
            vTaskDelay(pdMS_TO_TICKS(50));
        }
#else
        for(unsigned wait=0;wait<2000u && !c3_acl_controller_stream_done(&clean);++wait)
            vTaskDelay(pdMS_TO_TICKS(20));
#endif
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        uint32_t end_frames = 0u, end_ev = 0u;
        uint32_t ndiag[6] = {0}, rdiag[6] = {0};
#if C3_SAMPLE_CONTROLLER_AUDIO
        controller_stream_audio_get_stats(&end_frames, NULL, NULL, NULL, NULL, NULL);
#endif
        c3_acl_controller_rx_get_stats(&end_ev, NULL, NULL, NULL);
        c3_acl_controller_noop_get_diag(ndiag);
        c3_acl_controller_rx_get_diag(rdiag);
        if (s_recovery_rtc.magic == C3_RECOVERY_RTC_MAGIC) {
            ++s_recovery_rtc.restarts;
            s_recovery_rtc.reason = clean ? 1u : 2u;
            s_recovery_rtc.clean = clean ? 1u : 0u;
            s_recovery_rtc.frames = end_frames;
            s_recovery_rtc.rx_ev = end_ev;
            s_recovery_rtc.noop_flags = ndiag[1];
            s_recovery_rtc.rx_flags = rdiag[1] | ((rdiag[0] & 1u) << 31);
        }
        ESP_LOGW(TAG, "BIS stream ended clean=%u (frames=%" PRIu32 " rx_ev=%" PRIu32 "); restarting to re-acquire",
                 (unsigned)clean, end_frames, end_ev);
        drain_gap_logs();
        for (unsigned fp = 0u; fp < 4u; ++fp) {
            ble_console_poll(connection_handle);
            vTaskDelay(pdMS_TO_TICKS(50));
        }
#if C3_SAMPLE_CONTROLLER_AUDIO
        for (unsigned sw = 0u; sw < 25u && !controller_stream_audio_is_stopped(); ++sw) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
#endif
        if (connection_handle != BLE_HS_CONN_HANDLE_NONE) {
            (void)ble_gap_terminate(connection_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        for (unsigned wait = 0u; wait < 100u && connection_handle != BLE_HS_CONN_HANDLE_NONE; ++wait) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
#else
        if(!clean && connection_handle!=BLE_HS_CONN_HANDLE_NONE)
            (void)ble_gap_terminate(connection_handle,BLE_ERR_REM_USER_CONN_TERM);
        for(unsigned wait=0;wait<250u && connection_handle!=BLE_HS_CONN_HANDLE_NONE;++wait)
            vTaskDelay(pdMS_TO_TICKS(20));
        if(connection_handle!=BLE_HS_CONN_HANDLE_NONE) {
            (void)ble_gap_terminate(connection_handle,BLE_ERR_REM_USER_CONN_TERM);
            for(unsigned wait=0;wait<100u && connection_handle!=BLE_HS_CONN_HANDLE_NONE;++wait)
                vTaskDelay(pdMS_TO_TICKS(20));
        }
#endif
        vTaskDelay(pdMS_TO_TICKS(200));
#if CONFIG_BT_NIMBLE_EXT_ADV
        (void)ble_gap_ext_adv_stop(0);
        (void)ble_gap_ext_adv_remove(0);
#else
        if(ble_gap_adv_active())(void)ble_gap_adv_stop();
#endif
#if C3_CIS_RE_RT_SCHED
        if (!clean || !mixed_sched_retire()) {
            ESP_LOGE(TAG, "Unconfirmed stream or scheduler retirement; ownership retained");
            for (;;) vTaskSuspend(NULL);
        }
#else
        (void)mixed_sched_retire();
#endif
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
#endif
#endif
    }
    for(;;)vTaskSuspend(NULL);
}
#endif

#if C3_SAMPLE_SCHED_STARTUP_TIMERS
/* Observe public C3 VHCI submissions without changing delivery. */
static uint32_t startup_vhci_sends;
void __real_esp_vhci_host_send_packet(uint8_t *data, uint16_t len);
void __wrap_esp_vhci_host_send_packet(uint8_t *data, uint16_t len)
{
    __atomic_fetch_add(&startup_vhci_sends, 1u, __ATOMIC_RELAXED);
    __real_esp_vhci_host_send_packet(data, len);
}
#endif

static void
on_sync(void)
{
#if C3_SAMPLE_SCHED_STARTUP_TIMERS
    ESP_LOGI(TAG, "Scheduler VHCI submissions at host sync=%lu",
             (unsigned long)__atomic_load_n(&startup_vhci_sends, __ATOMIC_RELAXED));
#endif

#if C3_SAMPLE_BLE_CONSOLE
    ble_addr_t rnd_addr = {0};
    if (ble_hs_id_gen_rnd(0, &rnd_addr) == 0 && ble_hs_id_set_rnd(rnd_addr.val) == 0) {
        own_addr_type = BLE_OWN_ADDR_RANDOM;
    } else
#endif
    {
        int rc = ble_hs_id_infer_auto(0, &own_addr_type);
        if (rc != 0) {
            ESP_LOGE(TAG, "address type inference failed: %d", rc);
            return;
        }
    }
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE || C3_CIS_RE_ACL_CONTROLLER_BIS
    start_periodic_sync_probe();
#elif C3_CIS_RE_ACL_IDENTITY_PROBE
    start_advertising();
#elif C3_CIS_RE_NRF_NATIVE_SOURCE || (CONFIG_C3_CIS_RE_DTM_RX_TEST && !CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST)
    ESP_LOGI(TAG, "host synchronized; advertising deferred for idle DTM test");
#elif CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_ACL_COEX_TEST
    ESP_LOGI(TAG, "host synchronized; starting connectable advertising for ACL coexistence test");
    start_advertising();
#else
#if C3_CIS_RE_NATIVE_BACKEND
    ESP_LOGI(TAG, "host synchronized; scan deferred until native callback registration");
#else
    ESP_LOGI(TAG, "host synchronized; starting read-only periodic-sync scan");
    start_periodic_sync_probe();
#endif
#endif
#else
    start_advertising();
#endif
}

static void
host_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "NimBLE host task started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

#if CONFIG_C3_CIS_RE_DTM_RX_TEST && !C3_CIS_RE_LEAN_BUILD
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
#if C3_CIS_RE_RX_BIS_PROBE
#include "c3_bis_pdu.h"
#endif
static uint32_t rx_sink_count, rx_sink_bad_time, rx_sink_bad_shape;
static unsigned rx_expected_length = 37;
static int64_t rx_last_audio_us;
static bool rx_silence_timeout;
#if C3_CIS_RE_NRF_NATIVE_SOURCE
static uint32_t rx_prbs_good,rx_prbs_bad;
#endif
static uint32_t rx_sink_coarse, rx_sink_fine;
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
#if C3_CIS_RE_NATIVE_PAYLOAD_ONLY
/* Diagnostic zeros only: no codec object, PCM storage, or vendor headers. */
static struct { struct { uint32_t decoded_frames,concealed_frames,decode_errors;
    void *handle; } channel[2]; } rx_encoded_codec_metrics;
#define rx_lc3_stereo rx_encoded_codec_metrics
#else
static c3_lc3_session_t rx_codec_session;
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
static c3_lc3_decoder_t rx_dual_right;
static unsigned rx_dual_left_packets,rx_dual_right_packets,rx_dual_pairs,rx_dual_bad;
static uint16_t rx_dual_left_counter;
static bool rx_dual_left_seen;
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
#define RX_DUAL_RING_COUNT 8u
static uint8_t rx_dual_ring[RX_DUAL_RING_COUNT][100];
static atomic_uint rx_dual_write,rx_dual_read,rx_dual_command,rx_dual_ack;
static atomic_uint rx_dual_decoded,rx_dual_errors,rx_dual_peak,rx_dual_drops;
static StaticTask_t rx_dual_task_state;
static StackType_t rx_dual_task_stack[4096u/sizeof(StackType_t)];
static TaskHandle_t rx_dual_task_handle;
static void rx_dual_worker(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        unsigned command=atomic_exchange_explicit(&rx_dual_command,0u,memory_order_acquire);
        if(command) {
            esp_audio_err_t rc=command==1u ? c3_lc3_decoder_open_profile(&rx_dual_right,48000u,100u) :
                c3_lc3_decoder_close(&rx_dual_right);
            atomic_store_explicit(&rx_dual_ack,rc==ESP_AUDIO_ERR_OK?1u:2u,memory_order_release);
        }
        for (;;) {
            unsigned read=atomic_load_explicit(&rx_dual_read,memory_order_relaxed);
            if(read==atomic_load_explicit(&rx_dual_write,memory_order_acquire))break;
            const int16_t *pcm=NULL;size_t bytes=0;
            if(c3_lc3_decoder_decode(&rx_dual_right,rx_dual_ring[read%RX_DUAL_RING_COUNT],100u,false,&pcm,&bytes)!=C3_LC3_DECODE_OK)
                atomic_fetch_add_explicit(&rx_dual_errors,1u,memory_order_relaxed);
            else {
                unsigned peak=atomic_load_explicit(&rx_dual_peak,memory_order_relaxed);
                for(unsigned i=0;i<bytes/2u;i++){unsigned magnitude=pcm[i]<0?-(int32_t)pcm[i]:pcm[i];if(magnitude>peak)peak=magnitude;}
                atomic_store_explicit(&rx_dual_peak,peak,memory_order_relaxed);
                atomic_fetch_add_explicit(&rx_dual_decoded,1u,memory_order_relaxed);
            }
            /* Publish retirement only after decoding the borrowed ring slot. */
            atomic_store_explicit(&rx_dual_read,read+1u,memory_order_release);
        }
    }
}
static bool rx_dual_codec_command(unsigned command)
{
    if(!rx_dual_task_handle)rx_dual_task_handle=xTaskCreateStatic(rx_dual_worker,"bis2_decode",
        sizeof(rx_dual_task_stack),NULL,4u,
        rx_dual_task_stack,&rx_dual_task_state);
    if(!rx_dual_task_handle)return false;
    atomic_store_explicit(&rx_dual_ack,0u,memory_order_relaxed);
    atomic_store_explicit(&rx_dual_command,command,memory_order_release);
    xTaskNotifyGive(rx_dual_task_handle);
    int64_t deadline=esp_timer_get_time()+250000;
    while(!atomic_load_explicit(&rx_dual_ack,memory_order_acquire) && esp_timer_get_time()<deadline)vTaskDelay(1);
    return atomic_load_explicit(&rx_dual_ack,memory_order_acquire)==1u;
}
static bool rx_dual_worker_close(void)
{
    int64_t deadline=esp_timer_get_time()+250000;
    while(atomic_load_explicit(&rx_dual_read,memory_order_acquire)!=atomic_load_explicit(&rx_dual_write,memory_order_acquire) && esp_timer_get_time()<deadline)vTaskDelay(1);
    if(atomic_load_explicit(&rx_dual_read,memory_order_acquire)!=atomic_load_explicit(&rx_dual_write,memory_order_acquire))return false;
    return rx_dual_codec_command(2u);
}
#endif
#endif
#define rx_lc3_stereo rx_codec_session.decoder
#endif
#define rx_lc3_decoder rx_lc3_stereo.channel[0]
static unsigned rx_audio_channels=1;
static uint32_t rx_stereo_distinct,rx_stereo_pair_errors;
static uint32_t rx_lc3_max_us, rx_lc3_pcm_bytes, rx_lc3_peak;
#if C3_BIS_COMPONENT_ENCODED
static c3_bis_encoded_t rx_encoded;
#define rx_delivery_sequence rx_encoded.sequence
#else
static c3_bis_delivery_sequence_t rx_delivery_sequence;
#endif
static uint32_t rx_lc3_missing, rx_lc3_duplicates, rx_lc3_resync;
static uint32_t rx_lc3_gap_bursts[8], rx_lc3_stale, rx_lc3_long_gaps;
static uint32_t rx_lc3_selected_sub[3], rx_lc3_forced_recovered, rx_lc3_forced_first_hits;
static uint32_t rx_timing_samples, rx_timing_bad, rx_timing_late;
static uint64_t rx_queue_sum, rx_queue_max, rx_ready_max;
static c3_bis_sdu_task_stats_t rx_sdu_stats;
static uint32_t rx_sdu_consumed;
static c3_bis_timing_t rx_stream_timing;
#if C3_CIS_RE_DUAL_BIS_BACKEND
static c3_bis_dual_t rx_dual_router;
static c3_bis_dual_pair_t rx_dual_pair;
static uint32_t rx_dual_decode_errors;
static struct {
    int64_t pass_begin_us, last_poll_us;
    unsigned polls, ready, max_gap_us, max_drain_us, max_decode_us;
    unsigned first_reject_poll_age_us, first_reject_drain_us;
    unsigned last_decode_us, first_reject_previous_decode_us;
    bool rejected;
} rx_dual_poll_timing;
static void rx_decode_pair(const c3_bis_receiver_frame_t frame[2])
{
    int64_t begin=esp_timer_get_time();
    uint8_t mask=c3_lc3_stereo_decode(&rx_lc3_stereo,
        frame[0].payload,frame[0].length,frame[1].payload,frame[1].length);
    uint32_t elapsed=(uint32_t)(esp_timer_get_time()-begin);if(elapsed>rx_lc3_max_us)rx_lc3_max_us=elapsed;
    if(mask!=3u){++rx_dual_decode_errors;return;}
    size_t bytes=rx_lc3_stereo.samples_per_channel*4u;
    rx_lc3_pcm_bytes+=(uint32_t)bytes;rx_lc3_missing+=!frame[0].valid;
    for(unsigned i=0;i<bytes/2u;i++){int value=rx_lc3_stereo.pcm[i];uint32_t magnitude=value<0?(uint32_t)-value:(uint32_t)value;if(magnitude>rx_lc3_peak)rx_lc3_peak=magnitude;}
#if C3_CIS_RE_I2S_PLAYBACK
    (void)c3_bis_pcm_output_push_timed(rx_lc3_stereo.pcm,bytes,frame[0].event_counter,
        (frame[0].presentation_hus+2u*(uint64_t)C3_SAMPLE_I2S_EXTRA_DELAY_US)%C3_BT_CLOCK_WRAP_HUS,!frame[0].valid || !frame[1].valid);
#endif
}
static void rx_dual_consume(void)
{
    int64_t poll_us=esp_timer_get_time();
    if (rx_dual_poll_timing.last_poll_us) {
        unsigned gap=(unsigned)(poll_us-rx_dual_poll_timing.last_poll_us);
        if (gap>rx_dual_poll_timing.max_gap_us) rx_dual_poll_timing.max_gap_us=gap;
    }
    if (rx_dual_poll_timing.pass_begin_us) {
        unsigned drain=(unsigned)(poll_us-rx_dual_poll_timing.pass_begin_us);
        if (drain>rx_dual_poll_timing.max_drain_us) rx_dual_poll_timing.max_drain_us=drain;
    }
    rx_dual_poll_timing.last_poll_us=poll_us;
    rx_dual_poll_timing.last_decode_us=0;
    ++rx_dual_poll_timing.polls;
    /* One decode pair per packet-drain cycle. Catch-up must not monopolize
     * the radio owner for up to four expensive stereo decodes. */
    for(unsigned budget=0;budget<1u;budget++) {
        uint32_t coarse,fine;c3_bt_probe_time_read(&coarse,&fine);
        c3_bis_receiver_frame_t frame[2];
#if C3_BIS_COMPONENT_ENCODED
        bool available=false;
        esp_err_t delivery_rc=c3_native_receiver_encoded_pair(&rx_encoded,(uint64_t)coarse*625u+fine,
            &rx_dual_pair,frame,&available);
        if(delivery_rc!=ESP_OK){receiver_native_result(delivery_rc);break;}
        if(!available)break;
#else
        if(!c3_bis_dual_poll(&rx_dual_router,(uint64_t)coarse*625u+fine,&rx_dual_pair))break;
        esp_err_t delivery_rc=c3_native_receiver_pair(&rx_dual_pair,&rx_stream_timing,frame);
        if(delivery_rc!=ESP_OK){receiver_native_result(delivery_rc);continue;}
#endif
        ++rx_dual_poll_timing.ready;
        int64_t decode_begin_us=esp_timer_get_time();
        rx_decode_pair(frame);
        unsigned decode=(unsigned)(esp_timer_get_time()-decode_begin_us);
        rx_dual_poll_timing.last_decode_us=decode;
        if (decode>rx_dual_poll_timing.max_decode_us) rx_dual_poll_timing.max_decode_us=decode;
    }
}
#endif
static uint32_t rx_presentation_late;
static int64_t rx_presentation_min_margin=INT64_MAX;
static uint32_t rx_lc3_loss_run;
static uint8_t rx_loss_channel_map[5];
static uint32_t rx_loss_aa,rx_loss_map_bad;
static uint32_t rx_loss_channel_valid[37],rx_loss_channel_lost[37];
/* Task-only bounded diagnostic. Fingerprints identify fixture frames, not CRC validity. */
static struct {
    uint32_t before,after;
    uint16_t counter,count;
    uint8_t before_valid,after_valid;
} rx_loss_bursts[256];
static unsigned rx_loss_burst_count,rx_loss_burst_overflow;
static uint32_t rx_last_frame_fingerprint;
static bool rx_last_frame_seen;
static uint32_t rx_frame_fingerprint(const uint8_t *payload,unsigned length)
{
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<length;++i) hash=(hash^payload[i])*16777619u;
    return hash;
}
static c3_bis_frame_sink_t rx_app_sink;
#if C3_CIS_RE_APP_STOP_FRAMES > 0
static bool rx_app_stop_sent;
#endif
#if C3_CIS_RE_NATIVE_BACKEND && !(CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
static void receiver_native_poll(void)
{
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_poll(); /* Optional diagnostic foreign-task activity. */
#endif
    c3_native_receiver_service_t service;
    receiver_native_result(c3_native_receiver_service(esp_timer_get_time(),&service));
}
#endif
static void rx_application_frame(const c3_bis_receiver_frame_t *frame, void *context)
{
    (void)context;
#if C3_CIS_RE_NATIVE_BACKEND
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_frame(frame);
#endif
#if !C3_BIS_COMPONENT_ENCODED
    receiver_native_result(c3_native_receiver_frame(frame));
#endif
#endif
    (void)c3_bis_frame_sink_accept(&rx_app_sink,frame);
#if C3_CIS_RE_APP_STOP_FRAMES > 0
    if (!rx_app_stop_sent && rx_session_number==1u && rx_app_sink.valid>=C3_CIS_RE_APP_STOP_FRAMES) {
        rx_app_stop_sent=true;
#if C3_CIS_RE_NATIVE_BACKEND
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE && !C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL
        if (!c3_native_iso_probe_terminate())
#else
        if (!receiver_native_big || esp_ble_iso_big_terminate(receiver_native_big)!=ESP_OK)
#endif
            ESP_LOGE(TAG,"native BIG terminate rejected");
#else
        (void)c3_bis_receiver_request_stop();
#endif
    }
#endif
}
static void rx_decode_frame(const c3_bis_receiver_frame_t *frame)
{
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    uint64_t reference=frame->anchor_hus;
#endif
    c3_bis_channel_t channel_state;
    uint8_t first_channel;
    if(c3_bis_channel_event(&channel_state,rx_loss_channel_map,rx_loss_aa,frame->event_counter,&first_channel)) {
        if(frame->valid) ++rx_loss_channel_valid[first_channel];
        else ++rx_loss_channel_lost[first_channel];
    } else ++rx_loss_map_bad;
    if (!frame->valid) {
        if(!rx_lc3_loss_run) {
            if(rx_loss_burst_count<256u) {
                rx_loss_bursts[rx_loss_burst_count].counter=frame->event_counter;
                rx_loss_bursts[rx_loss_burst_count].before=rx_last_frame_fingerprint;
                rx_loss_bursts[rx_loss_burst_count].before_valid=rx_last_frame_seen;
            } else ++rx_loss_burst_overflow;
        }
        ++rx_lc3_missing; ++rx_lc3_loss_run;
        if(rx_loss_burst_count<256u)
            rx_loss_bursts[rx_loss_burst_count].count=rx_lc3_loss_run;
    }
    else if (rx_lc3_loss_run) {
        if(rx_loss_burst_count<256u) {
            rx_loss_bursts[rx_loss_burst_count].after=rx_frame_fingerprint(frame->payload,frame->length);
            rx_loss_bursts[rx_loss_burst_count].after_valid=1;
            ++rx_loss_burst_count;
        }
        unsigned bucket=rx_lc3_loss_run<8u ? rx_lc3_loss_run-1u : 7u;
        ++rx_lc3_gap_bursts[bucket];
        rx_lc3_loss_run=0;
    }
    if(frame->valid) {
        rx_last_frame_fingerprint=rx_frame_fingerprint(frame->payload,frame->length);
        rx_last_frame_seen=true;
    }
    if (frame->valid && frame->selected_subevent<3u) ++rx_lc3_selected_sub[frame->selected_subevent];
#if C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY
    if (frame->valid && (C3_CIS_RE_RX_GROUP_TRIPLE ?
        (frame->selected_subevent>0u && frame->selected_subevent<3u) :
        frame->selected_subevent==(C3_CIS_RE_RX_ADJACENT_PAIR ? 1u : 2u)) &&
        frame->event_counter%C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY==0u)
        ++rx_lc3_forced_recovered;
    if (frame->valid && frame->selected_subevent==0u && frame->event_counter%C3_CIS_RE_RX_PAIR_MISS_FIRST_EVERY==0u)
        ++rx_lc3_forced_first_hits;
#endif
#if C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    /* Public native SDU callback already ran above. No codec calls in this mode. */
    return;
#else
    const int16_t *pcm=NULL;
    size_t bytes=0;
    int64_t begin=esp_timer_get_time();
    c3_lc3_decode_result_t rc=c3_lc3_session_decode(&rx_codec_session,
        frame->valid ? frame->payload : NULL,frame->valid ? frame->length : 0,frame->valid,&pcm,&bytes);
    if (rx_audio_channels==2u) {
        if (rc!=C3_LC3_DECODE_OK) ++rx_stereo_pair_errors;
        else if (frame->valid) {
            for (unsigned i=0;i<rx_lc3_stereo.samples_per_channel;i++) {
                if (pcm[2*i]!=pcm[2*i+1]) { ++rx_stereo_distinct;break; }
            }
        }
    }
    uint32_t elapsed=(uint32_t)(esp_timer_get_time()-begin);
    if (elapsed>rx_lc3_max_us) rx_lc3_max_us=elapsed;
    if (rc!=C3_LC3_DECODE_OK) return;
#if C3_CIS_RE_I2S_PLAYBACK
    (void)c3_bis_pcm_output_push_timed(pcm,bytes,frame->event_counter,
        (frame->presentation_hus+2u*(uint64_t)C3_SAMPLE_I2S_EXTRA_DELAY_US)%C3_BT_CLOCK_WRAP_HUS,!frame->valid);
#endif
    uint32_t coarse,fine;
    c3_bt_probe_time_read(&coarse,&fine);
    uint64_t ready=((uint64_t)coarse*625u+fine+C3_BT_CLOCK_WRAP_HUS-reference)%C3_BT_CLOCK_WRAP_HUS;
    if (ready<200000u) {
        if (ready>rx_ready_max) rx_ready_max=ready;
        if (ready>20000u) ++rx_timing_late;
        uint64_t target=(frame->presentation_hus+C3_BT_CLOCK_WRAP_HUS-reference)%C3_BT_CLOCK_WRAP_HUS;
        int64_t margin=(int64_t)target-(int64_t)ready;
        if (margin<rx_presentation_min_margin) rx_presentation_min_margin=margin;
        if (margin<0) ++rx_presentation_late;
    } else ++rx_timing_bad;
    rx_lc3_pcm_bytes+=bytes;
    for (unsigned i=0;i<bytes/sizeof(int16_t);++i) {
        int32_t value=pcm[i];
        uint32_t magnitude=value<0 ? (uint32_t)-value : (uint32_t)value;
        if (magnitude>rx_lc3_peak) rx_lc3_peak=magnitude;
    }
#endif
}
static void rx_sdu_drain(void)
{
    c3_bis_sdu_delivery_t delivery;
    /* One decode per service call: return to the RF record drain between frames. */
    if (!c3_bis_rx_sdu_take(&delivery)) return;
#if C3_CIS_RE_RX_COMPLETION_TRACE
    c3_rx_completion_trace_sdu(delivery.sdu.counter,delivery.sdu.valid);
#endif
    ++rx_sdu_consumed;
    uint16_t missing=0;
    c3_bis_sequence_result_t sequence;
#if C3_BIS_COMPONENT_ENCODED
    bool delivery_admitted=c3_native_receiver_encoded_deliver(&rx_encoded,&delivery,&sequence,&missing)==ESP_OK;
#else
    bool delivery_admitted=c3_bis_receiver_delivery(&rx_delivery_sequence,&delivery,&sequence,&missing);
#endif
    if(!delivery_admitted) {
        ++rx_sink_bad_shape;
        return;
    }
    if (sequence==C3_BIS_SEQUENCE_DUPLICATE) { ++rx_lc3_duplicates; return; }
    if (sequence==C3_BIS_SEQUENCE_STALE) { ++rx_lc3_stale; return; }
    /* A gap here means the handoff lost records, not ordinary RF loss. */
    if (missing) { ++rx_lc3_resync; ++rx_lc3_long_gaps; }
    c3_bis_receiver_frame_t frame;
    if(!c3_bis_sdu_view(&delivery,&frame)){++rx_sink_bad_shape;return;}
    rx_decode_frame(&frame);
}
static int64_t rx_observe_min = INT64_MAX, rx_observe_max = INT64_MIN;
static uint16_t rx_anchor_uncertainty;
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
static struct {
    uint8_t payload[C3_BIS_SDU_BYTES], header, length;
    uint32_t event;
} rx_first_payloads[4];
static unsigned rx_first_count;
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
#if C3_BIS_COMPONENT_ROUTER
static c3_bis_packet_router_t rx_packet_router;
#define rx_control_watch rx_packet_router.watch
#define rx_terminate_received rx_packet_router.terminated
#define rx_termination rx_packet_router.termination
#else
static c3_big_control_watch_t rx_control_watch;
static bool rx_terminate_received;
static c3_big_terminate_ind_t rx_termination;
#endif
#if C3_CIS_RE_BIG_CONTROL_DROP_FIRST
static bool rx_drop_control_chosen;
static uint16_t rx_drop_control_instant;
#endif
#endif
static void rx_session_task_reset(void)
{
    rx_last_audio_us = 0;rx_silence_timeout=false;
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    rx_sink_count = 0;
    rx_sink_bad_time = 0;
    rx_sink_bad_shape = 0;
    rx_sink_coarse = 0;
    rx_sink_fine = 0;
    rx_lc3_max_us = 0;
    rx_lc3_pcm_bytes = 0;
    rx_lc3_peak = 0;
    rx_delivery_sequence = (c3_bis_delivery_sequence_t){0};
    rx_lc3_missing = 0;
    rx_lc3_duplicates = 0;
    rx_lc3_resync = 0;
    rx_lc3_stale = 0;
    rx_lc3_long_gaps = 0;
    rx_lc3_forced_recovered = 0;
    rx_lc3_forced_first_hits = 0;
    rx_timing_samples = 0;
    rx_timing_bad = 0;
    rx_timing_late = 0;
    rx_queue_sum = 0;
    rx_queue_max = 0;
    rx_ready_max = 0;
    rx_sdu_consumed = 0;
    rx_presentation_late = 0;
    rx_lc3_loss_run = 0;
    rx_loss_map_bad = 0;
    rx_loss_burst_count = 0;
    rx_loss_burst_overflow = 0;
    rx_last_frame_fingerprint = 0;
    rx_last_frame_seen = 0;
    memset(&rx_lc3_gap_bursts, 0, sizeof rx_lc3_gap_bursts);
    memset(&rx_lc3_selected_sub, 0, sizeof rx_lc3_selected_sub);
    memset(&rx_sdu_stats, 0, sizeof rx_sdu_stats);
    memset(&rx_loss_channel_valid, 0, sizeof rx_loss_channel_valid);
    memset(&rx_loss_channel_lost, 0, sizeof rx_loss_channel_lost);
    memset(&rx_loss_bursts, 0, sizeof rx_loss_bursts);
    rx_presentation_min_margin = rx_observe_min = INT64_MAX;
    rx_observe_max = INT64_MIN;
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    rx_first_count = 0;
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    memset(&rx_control_watch, 0, sizeof rx_control_watch);
    rx_terminate_received = false;
    rx_termination = (c3_big_terminate_ind_t){0};
#if C3_CIS_RE_BIG_CONTROL_DROP_FIRST
    rx_drop_control_chosen = false;
#endif
#endif
}
#if C3_BIS_COMPONENT_ROUTER
#if C3_CIS_RE_BIG_CONTROL_DROP_FIRST
static bool rx_admit_control_map(const c3_big_control_packet_t *control,void *context)
{
    (void)context;
    if(!rx_drop_control_chosen){rx_drop_control_chosen=true;rx_drop_control_instant=control->map.instant;}
    return !(rx_session_number==1u && control->map.instant==rx_drop_control_instant);
}
#endif
static void rx_observe_control(const c3_bis_packet_result_t *r,uint16_t counter)
{
    if(!r->control_decoded)return;
    const c3_big_control_packet_t *c=&r->control;
    if(r->kind==C3_BIS_PACKET_FILTERED) {
        ESP_LOGI("c3_big_control","injected control loss counter=%u cssn=%u instant=%u",counter,c->cssn,c->map.instant);
    } else if(r->applied==C3_BIG_CONTROL_APPLY_TERMINATE) {
        ESP_LOGI("c3_big_control","BIG termination received counter=%u cssn=%u reason=%02x instant=%u",
            counter,c->cssn,c->termination.reason,c->termination.instant);
    } else if(c->kind==C3_BIG_CONTROL_MAP) {
        if(r->applied!=C3_BIG_CONTROL_APPLY_MAP)ESP_LOGE("c3_big_control","map mailbox busy/fault counter=%u",counter);
        ESP_LOGI("c3_big_control","map counter=%u cssn=%u instant=%u map=%02x%02x%02x%02x%02x",
            counter,c->cssn,c->map.instant,c->map.channel_map[0],c->map.channel_map[1],c->map.channel_map[2],c->map.channel_map[3],c->map.channel_map[4]);
    } else if(c->kind==C3_BIG_CONTROL_REJECTED) {
        ESP_LOGI("c3_big_control","rejected control counter=%u cssn=%u result=%u",counter,c->cssn,(unsigned)c->map_result);
    }
}
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE && !C3_BIS_COMPONENT_ROUTER
static bool rx_publish_control_map(const c3_big_channel_map_ind_t *map,uint8_t cssn,void *context)
{ (void)context;return c3_rx_param_probe_publish_map(map,cssn); }
#endif
static void rx_payload_sink(const uint8_t *payload, unsigned length,
                            uint32_t event, uint32_t coarse, uint32_t fine,
                            uint8_t header, uint16_t bis_counter,
                            uint32_t anchor_coarse, uint32_t anchor_fine,
                            uint16_t uncertainty_hus, uint8_t subevent, void *context)
{
    (void)context;
#if C3_BIS_COMPONENT_ROUTER
    c3_bis_packet_result_t routed;
    esp_err_t route_rc=length<=255u?c3_native_receiver_route(&rx_packet_router,subevent,
        bis_counter,header,payload,(uint16_t)length,&routed):ESP_ERR_INVALID_ARG;
    if(route_rc!=ESP_OK){receiver_native_result(route_rc);return;}
    if(routed.kind!=C3_BIS_PACKET_AUDIO){rx_observe_control(&routed,bis_counter);return;}
#else
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    if (subevent == (C3_CIS_RE_DUAL_BIS_RECOVERY?6u:C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 3u : 2u)) {
        c3_big_control_packet_t control;
        if (c3_big_control_packet_decode(header,payload,length,bis_counter,&control)) {
            c3_bis_header_t control_header={.cssn=control.cssn};
            c3_big_terminate_ind_t termination=control.termination;
            if (control.kind==C3_BIG_CONTROL_TERMINATE) {
                c3_big_control_apply_result_t applied=c3_big_control_apply(&control,
                    &rx_control_watch,&rx_terminate_received,&rx_termination,rx_publish_control_map,NULL);
                if (applied==C3_BIG_CONTROL_APPLY_TERMINATE) {
                    ESP_LOGI("c3_big_control","BIG termination received counter=%u cssn=%u reason=%02x instant=%u",
                        bis_counter,control_header.cssn,termination.reason,termination.instant);
                }
                return;
            }
            c3_big_channel_map_ind_t update=control.map;
            c3_big_map_result_t result=control.map_result;
            if(result==C3_BIG_MAP_OK) {
#if C3_CIS_RE_BIG_CONTROL_DROP_FIRST
                if(!rx_drop_control_chosen) { rx_drop_control_chosen=true;rx_drop_control_instant=update.instant; }
                if(rx_session_number == 1u && update.instant==rx_drop_control_instant) {
                    ESP_LOGI("c3_big_control","injected control loss counter=%u cssn=%u instant=%u",bis_counter,control_header.cssn,update.instant);
                    return;
                }
#endif
                bool published=c3_big_control_apply(&control,&rx_control_watch,
                    &rx_terminate_received,&rx_termination,rx_publish_control_map,NULL)==C3_BIG_CONTROL_APPLY_MAP;
                if(!published) ESP_LOGE("c3_big_control", "map mailbox busy/fault counter=%u",bis_counter);
                ESP_LOGI("c3_big_control", "map counter=%u cssn=%u instant=%u map=%02x%02x%02x%02x%02x",
                    bis_counter,control_header.cssn,update.instant,update.channel_map[0],update.channel_map[1],
                    update.channel_map[2],update.channel_map[3],update.channel_map[4]);
            } else ESP_LOGI("c3_big_control", "control counter=%u cssn=%u opcode=%u length=%u result=%u",
                    bis_counter,control_header.cssn,length?payload[0]:255u,length,result);
        }
        return; /* Control never enters the LC3 worker or audio phase tracker. */
    }
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    if (rx_terminate_received) return;
#endif
#endif /* legacy control routing */
#if C3_CIS_RE_DUAL_BIS_BACKEND
#if !C3_BIS_COMPONENT_ROUTER
    c3_bis_header_t routed_header;
    c3_bis_header_decode((uint16_t)header|((uint16_t)length<<8),&routed_header);
#endif
    uint8_t routed_bis=c3_dtm_probe_current_bis();
#if C3_BIS_COMPONENT_ROUTER
    if(routed_bis>=1u && routed_bis<=2u) {
#else
    if(routed_bis>=1u && routed_bis<=2u && payload && length==100u && c3_bis_header_is_unframed_audio(&routed_header)) {
        c3_big_control_watch_audio(&rx_control_watch,bis_counter,routed_header.cssn);
#endif
        if(!rx_control_watch.fault) {
            uint32_t now_coarse,now_fine;c3_bt_probe_time_read(&now_coarse,&now_fine);
            rx_last_audio_us=esp_timer_get_time();
#if C3_BIS_COMPONENT_ENCODED
            c3_bis_encoded_offer_t offered;
            receiver_native_result(c3_native_receiver_encoded_offer(&rx_encoded,bis_counter,
                (uint64_t)anchor_coarse*625u+anchor_fine,(uint64_t)now_coarse*625u+now_fine,
                payload,(uint16_t)length,&offered));
#else
            (void)c3_bis_dual_offer(&rx_dual_router,routed_bis,bis_counter,
                (uint64_t)anchor_coarse*625u+anchor_fine,(uint64_t)now_coarse*625u+now_fine,
                c3_dtm_probe_current_copy(),payload,(uint8_t)length);
#endif
            if (!rx_dual_poll_timing.rejected && rx_dual_router.queue[routed_bis-1u].window_rejected) {
                rx_dual_poll_timing.rejected=true;
                int64_t now=esp_timer_get_time();
                if (rx_dual_poll_timing.last_poll_us)
                    rx_dual_poll_timing.first_reject_poll_age_us=(unsigned)(now-rx_dual_poll_timing.last_poll_us);
                if (rx_dual_poll_timing.pass_begin_us)
                    rx_dual_poll_timing.first_reject_drain_us=(unsigned)(now-rx_dual_poll_timing.pass_begin_us);
                rx_dual_poll_timing.first_reject_previous_decode_us=rx_dual_poll_timing.last_decode_us;
            }
        }
    }
    return;
#endif
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
    c3_bis_header_t dual_header;
    c3_bis_header_decode((uint16_t)header|((uint16_t)length<<8),&dual_header);
    if(subevent==1u) {
        if(!payload || length!=100u || !c3_bis_header_is_unframed_audio(&dual_header)) {++rx_dual_bad;return;}
        ++rx_dual_right_packets;
        if(rx_dual_left_seen && rx_dual_left_counter==bis_counter)++rx_dual_pairs;
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
        unsigned write=atomic_load_explicit(&rx_dual_write,memory_order_relaxed);
        if(write-atomic_load_explicit(&rx_dual_read,memory_order_acquire)>=RX_DUAL_RING_COUNT)
            atomic_fetch_add_explicit(&rx_dual_drops,1u,memory_order_relaxed);
        else {
            memcpy(rx_dual_ring[write%RX_DUAL_RING_COUNT],payload,100u);
            atomic_store_explicit(&rx_dual_write,write+1u,memory_order_release);
            xTaskNotifyGive(rx_dual_task_handle);
        }
#endif
        return; /* Do not misreport BIS2 as an extra BIS1 copy through public API. */
    }
    if(subevent==0u && payload && length==100u && c3_bis_header_is_unframed_audio(&dual_header)){
        ++rx_dual_left_packets;rx_dual_left_counter=bis_counter;rx_dual_left_seen=true;
    }
#endif
    (void)subevent;
    bool header_ok;
#if C3_BIS_COMPONENT_ROUTER
    header_ok=true;
#elif C3_CIS_RE_RX_BIS_PROBE
    c3_bis_header_t bis;
    c3_bis_header_decode((uint16_t)header | ((uint16_t)length << 8), &bis);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    header_ok = c3_bis_header_is_unframed_audio(&bis);
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    if(header_ok) c3_big_control_watch_audio(&rx_control_watch,bis_counter,bis.cssn);
    if(rx_control_watch.fault) return; /* Drain native ownership without decoding untrusted audio. */
#endif
#else
    header_ok = bis.llid == 0u && bis.cssn == 0u && bis.cstf == 0u && bis.rfu == 0u;
#endif
#else
    header_ok = header == 0x12u || header == 0x1au;
#endif
    if (payload == NULL || length != rx_expected_length || event == 0u || !header_ok)
        ++rx_sink_bad_shape;
    if (coarse > 0x0fffffffu || fine > 624u) ++rx_sink_bad_time;
    if (rx_sink_count != 0u) {
        uint32_t delta = (coarse - rx_sink_coarse) & 0x0fffffffu;
        if (delta >= 0x08000000u || (delta == 0u && fine < rx_sink_fine))
            ++rx_sink_bad_time;
    }
#if C3_CIS_RE_NRF_NATIVE_SOURCE
    bool match=payload && length==155u;
    uint16_t lfsr=0x1ff;
    for (unsigned i=0; match && i<length; ++i) {
        uint8_t value=0;
        for (unsigned bit=0; bit<8; ++bit) {
            value|=(lfsr&1u)<<bit;
            unsigned feedback=(lfsr^(lfsr>>4))&1u;
            lfsr=(lfsr>>1)|(feedback<<8);
        }
        if(payload[i]!=value) match=false;
    }
    if(match) ++rx_prbs_good; else ++rx_prbs_bad;
#endif
    rx_sink_coarse = coarse;
    rx_sink_fine = fine;
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    uint32_t task_coarse, task_fine;
    c3_bt_probe_time_read(&task_coarse, &task_fine);
    uint64_t observed = (uint64_t)coarse * 625u + fine;
    uint64_t anchor = (uint64_t)anchor_coarse * 625u + anchor_fine;
    uint64_t task_time = (uint64_t)task_coarse * 625u + task_fine;
    uint64_t queued = (task_time + C3_BT_CLOCK_WRAP_HUS - observed) % C3_BT_CLOCK_WRAP_HUS;
    uint64_t offset = (observed + C3_BT_CLOCK_WRAP_HUS - anchor) % C3_BT_CLOCK_WRAP_HUS;
    int64_t signed_offset = offset < C3_BT_CLOCK_WRAP_HUS / 2 ?
                            (int64_t)offset : (int64_t)offset - C3_BT_CLOCK_WRAP_HUS;
    bool timing_ok = queued < 200000u && signed_offset > -20000 && signed_offset < 20000;
    if (timing_ok) {
        ++rx_timing_samples;
        rx_queue_sum += queued;
        if (queued > rx_queue_max) rx_queue_max = queued;
        if (signed_offset < rx_observe_min) rx_observe_min = signed_offset;
        if (signed_offset > rx_observe_max) rx_observe_max = signed_offset;
        rx_anchor_uncertainty = uncertainty_hus;
    } else ++rx_timing_bad;
    if (payload != NULL && length == rx_expected_length && header_ok &&
        (C3_CIS_RE_NATIVE_PAYLOAD_ONLY || rx_lc3_decoder.handle != NULL)) {
        /* Task-only source liveness, distinct from presentation/PLC timing.
         * A duplicate is still evidence that this broadcast is present. */
        if (coarse <= 0x0fffffffu && fine <= 624u)
            rx_last_audio_us = esp_timer_get_time();
#if C3_BIS_COMPONENT_ENCODED
        c3_bis_encoded_offer_t offered;
        receiver_native_result(c3_native_receiver_encoded_offer(&rx_encoded,bis_counter,anchor,
            task_time,payload,(uint16_t)length,&offered));
#elif C3_BIS_COMPONENT_RX_START
        (void)c3_bis_audio_offer(header,payload,length,rx_expected_length,
            bis_counter,anchor,subevent);
#else
        c3_bis_sdu_task_submit(bis_counter,anchor,subevent,payload,(uint8_t)length);
#endif

    }
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    if (rx_first_count < 4 && payload != NULL && length <= sizeof(rx_first_payloads[0].payload)) {
        unsigned index = rx_first_count++;
        memcpy(rx_first_payloads[index].payload, payload, length);
        rx_first_payloads[index].event = event;
        rx_first_payloads[index].header = header;
        rx_first_payloads[index].length = (uint8_t)length;
    }
#endif
    ++rx_sink_count;
}
#endif

#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
/* Owner publishes bounded snapshots; UART logging cannot block SDU drain. */
typedef struct {
    c3_bis_sdu_task_live_t delivery;
    c3_rx_phase_stats_t phase;
    uint32_t events,decoded,missing,errors,peak;
#if C3_CIS_RE_DUAL_BIS_BACKEND
    uint32_t dual_valid[2],dual_lost[2],dual_recovered[2],dual_duplicates[2],dual_errors,dual_late[2],dual_stale[2],dual_rejected[2];
#endif
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
    uint32_t left,right,pairs,bad;
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
    uint32_t right_decoded,right_errors,right_peak,right_drops,right_pending,right_stack;
#endif
#endif
} rx_progress_record_t;
#define RX_PROGRESS_SLOTS 4u
static rx_progress_record_t rx_progress_ring[RX_PROGRESS_SLOTS];
static atomic_uint rx_progress_head,rx_progress_tail,rx_progress_drops;
static StaticTask_t rx_progress_tcb;
static StackType_t rx_progress_stack[3072u/sizeof(StackType_t)];
static TaskHandle_t rx_progress_task;
static void rx_progress_logger(void *arg)
{
    (void)arg;
    for(;;) {
        (void)ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        for(;;) {
            unsigned tail=atomic_load_explicit(&rx_progress_tail,memory_order_relaxed);
            if(tail==atomic_load_explicit(&rx_progress_head,memory_order_acquire))break;
            rx_progress_record_t r=rx_progress_ring[tail%RX_PROGRESS_SLOTS];
            atomic_store_explicit(&rx_progress_tail,tail+1u,memory_order_release);
            ESP_LOGI(TAG,"SDU queues input=%" PRIu32 " output=%" PRIu32 " input_drops=%" PRIu32 " output_drops=%" PRIu32 " output_wait_max_us=%" PRIu32,
                r.delivery.input_depth,r.delivery.output_depth,r.delivery.input_drops,r.delivery.output_drops,r.delivery.maximum_output_wait_hus/2u);
            ESP_LOGI(TAG,"RX progress events=%" PRIu32 " decoded=%" PRIu32 " missing=%" PRIu32 " errors=%" PRIu32 " phase_hus=%" PRId32 " pcm_peak=%" PRIu32 " scheduled_skips=%" PRIu32 " skip_batches=%" PRIu32 " skip_max=%" PRIu32,
                r.events,r.decoded,r.missing,r.errors,r.phase.filtered_hus,r.peak,
                r.phase.scheduled_skips,r.phase.skip_batches,r.phase.maximum_skip_batch);
#if C3_CIS_RE_DUAL_BIS_BACKEND
            ESP_LOGI(TAG,"Stereo BIS valid=%" PRIu32 "/%" PRIu32 " lost=%" PRIu32 "/%" PRIu32 " recovered=%" PRIu32 "/%" PRIu32 " duplicate=%" PRIu32 "/%" PRIu32 " decode_errors=%" PRIu32,
                r.dual_valid[0],r.dual_valid[1],r.dual_lost[0],r.dual_lost[1],r.dual_recovered[0],r.dual_recovered[1],r.dual_duplicates[0],r.dual_duplicates[1],r.dual_errors);
            ESP_LOGI(TAG,"Stereo BIS admission late=%" PRIu32 "/%" PRIu32 " stale=%" PRIu32 "/%" PRIu32 " rejected=%" PRIu32 "/%" PRIu32,
                r.dual_late[0],r.dual_late[1],r.dual_stale[0],r.dual_stale[1],r.dual_rejected[0],r.dual_rejected[1]);
#endif
#if C3_CIS_RE_I2S_PLAYBACK
            c3_bis_pcm_output_log_progress(); /* Atomic advisory counters only. */
#endif
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
            ESP_LOGI(TAG,"BIS2 worker decoded=%" PRIu32 " errors=%" PRIu32 " peak=%" PRIu32 " drops=%" PRIu32 " pending=%" PRIu32 " stack=%" PRIu32,
                r.right_decoded,r.right_errors,r.right_peak,r.right_drops,r.right_pending,r.right_stack);
#endif
            ESP_LOGI(TAG,"Dual BIS first-copy left=%" PRIu32 " right=%" PRIu32 " pairs=%" PRIu32 " bad=%" PRIu32,r.left,r.right,r.pairs,r.bad);
#endif
        }
    }
}
static bool rx_progress_start(void)
{
    if(!rx_progress_task)rx_progress_task=xTaskCreateStatic(rx_progress_logger,"bis_progress",
        sizeof(rx_progress_stack),NULL,1u,rx_progress_stack,&rx_progress_tcb);
    return rx_progress_task!=NULL;
}
#if C3_SAMPLE_DECODE_WORKER
/* Decoder owns codec state. The receiver reads only published counters. */
static struct {
    atomic_uint decoded, missing, errors, peak, pair_errors;
} rx_worker_progress;
#endif
static void rx_progress_publish(void)
{
    unsigned head=atomic_load_explicit(&rx_progress_head,memory_order_relaxed);
    if(head-atomic_load_explicit(&rx_progress_tail,memory_order_acquire)>=RX_PROGRESS_SLOTS){
        atomic_fetch_add_explicit(&rx_progress_drops,1u,memory_order_relaxed);return;
    }
    rx_progress_record_t *r=&rx_progress_ring[head%RX_PROGRESS_SLOTS];
    memset(r,0,sizeof(*r));
    (void)c3_bis_sdu_task_observe(&r->delivery);
    c3_rx_param_probe_phase_stats(&r->phase);
    r->events=c3_rx_param_probe_event_number();
#if C3_SAMPLE_DECODE_WORKER
    r->decoded=atomic_load_explicit(&rx_worker_progress.decoded,memory_order_relaxed);
    r->missing=atomic_load_explicit(&rx_worker_progress.missing,memory_order_relaxed);
    r->errors=atomic_load_explicit(&rx_worker_progress.errors,memory_order_relaxed);
    r->peak=atomic_load_explicit(&rx_worker_progress.peak,memory_order_relaxed);
#else
    r->decoded=rx_lc3_decoder.decoded_frames;
    r->missing=rx_lc3_missing;r->errors=rx_lc3_decoder.decode_errors;r->peak=rx_lc3_peak;
#endif
#if C3_CIS_RE_DUAL_BIS_BACKEND
    for(unsigned i=0;i<2u;i++){r->dual_valid[i]=rx_dual_router.valid[i];r->dual_lost[i]=rx_dual_router.lost[i];r->dual_recovered[i]=rx_dual_router.recovered[i];r->dual_duplicates[i]=rx_dual_router.duplicates[i];}
    for(unsigned i=0;i<2u;i++){r->dual_late[i]=rx_dual_router.late[i];r->dual_stale[i]=rx_dual_router.stale[i];r->dual_rejected[i]=rx_dual_router.rejected[i];}
#if C3_SAMPLE_DECODE_WORKER
    r->dual_errors=atomic_load_explicit(&rx_worker_progress.pair_errors,memory_order_relaxed);
#else
    r->dual_errors=rx_dual_decode_errors;
#endif
#endif
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
    r->left=rx_dual_left_packets;r->right=rx_dual_right_packets;r->pairs=rx_dual_pairs;r->bad=rx_dual_bad;
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
    r->right_decoded=atomic_load(&rx_dual_decoded);r->right_errors=atomic_load(&rx_dual_errors);
    r->right_peak=atomic_load(&rx_dual_peak);r->right_drops=atomic_load(&rx_dual_drops);
    r->right_pending=atomic_load(&rx_dual_write)-atomic_load(&rx_dual_read);
    r->right_stack=(uint32_t)uxTaskGetStackHighWaterMark(rx_dual_task_handle);
#endif
#endif
    atomic_store_explicit(&rx_progress_head,head+1u,memory_order_release);
    xTaskNotifyGive(rx_progress_task);
}
#endif
typedef struct { int64_t begin_us,next_summary_us; } rx_loop_context_t;
#if !(C3_CIS_RE_NATIVE_BACKEND && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
static void rx_loop_poll(void *context)
{
    (void)context;
#if C3_CIS_RE_NATIVE_BACKEND
    receiver_native_poll();
#endif
}
#endif
#if C3_CIS_RE_NATIVE_BACKEND
static void rx_run_poll(void *context)
{
    (void)context;
#if C3_CIS_RE_DUAL_BIS_BACKEND
    rx_dual_poll_timing.pass_begin_us=esp_timer_get_time();
#endif
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_poll();
#endif
}
#endif
static void rx_loop_consume(void *context)
{
    (void)context;
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
#if C3_CIS_RE_DUAL_BIS_BACKEND
    rx_dual_consume();
#else
    rx_sdu_drain();
#endif
#endif
}
static uint32_t rx_session_timeout_ms(void)
{
#if C3_CIS_RE_NATIVE_BACKEND
    return c3_native_receiver_timeout_ms();
#else
    return C3_CIS_RE_RX_SILENCE_MS;
#endif
}
static bool rx_loop_stop(void *context)
{
    rx_loop_context_t *state=context;
    c3_bis_rx_policy_input_t policy={.begin_us=state->begin_us,
        .now_us=esp_timer_get_time(),.silence_ms=rx_session_timeout_ms()};
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    policy.application_stop=c3_bis_receiver_stop_requested();
#endif
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    policy.terminated=rx_terminate_received;
    policy.map_fault=c3_rx_param_probe_map_fault();
#endif
#if C3_CIS_RE_RX_SILENCE_MS > 0 || C3_CIS_RE_NATIVE_BACKEND
    policy.last_audio_us=rx_last_audio_us;
#endif
    c3_big_control_watch_t *watch=NULL;
    uint16_t counter=0;
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    watch=&rx_control_watch;
    counter=c3_rx_param_probe_bis_counter();
#endif
    c3_bis_rx_supervision_t supervision=c3_bis_rx_supervise(&policy,watch,counter);
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    if (supervision.control_fault) {
        ESP_LOGE(TAG,"Unheard BIG control CSSN=%u first_counter=%u now=%u; stopping owned RX",
            rx_control_watch.pending_cssn,rx_control_watch.first_counter,counter);
        c3_rx_param_probe_map_fail();
    }
#endif
    c3_bis_rx_stop_reason_t stop=supervision.reason;
    if (stop!=C3_BIS_RX_CONTINUE) {
        if (stop==C3_BIS_RX_STOP_APPLICATION) ESP_LOGI(TAG,"Application requested owned RX stop");
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
        else if (stop==C3_BIS_RX_STOP_TERMINATION)
            ESP_LOGI(TAG,"BIG termination policy reason=%02x instant=%u; stopping owned RX",
                rx_termination.reason,rx_termination.instant);
#endif
        else if (stop==C3_BIS_RX_STOP_MAP) ESP_LOGE(TAG,"BIG map instant missed/conflict; stopping owned RX");
#if C3_CIS_RE_RX_SILENCE_MS > 0 || C3_CIS_RE_NATIVE_BACKEND
        else if (stop==C3_BIS_RX_STOP_SILENCE) {
            rx_silence_timeout=true;
            int64_t reference=policy.last_audio_us ? policy.last_audio_us : policy.begin_us;
            ESP_LOGW(TAG,"BIS audio silence policy elapsed_ms=%" PRId64 "; stopping owned RX",
                (policy.now_us-reference)/1000);
        }
#endif
        else ESP_LOGE(TAG,"RX policy invalid clock; stopping owned RX");
        return true;
    }
    int64_t rx_now_us=policy.now_us;
    (void)rx_now_us;
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    if (rx_now_us >= state->next_summary_us) {
        state->next_summary_us = rx_now_us + 2000000;
        rx_progress_publish();
    }
#else
    (void)state->next_summary_us;
#endif
    return false;
}
#endif

static bool
run_dtm_rx_test(void)
{
    unsigned result = 0;
    int rc;
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    if(!rx_progress_start()){ESP_LOGE(TAG,"Progress task initialization failed");return false;}
#endif

#if C3_BIS_COMPONENT_RX_START
    /* Suppress advertising restart while any partial RX backing is retained. */
    dtm_test_active=true;
    c3_native_rx_receipt_t opened;
    esp_err_t open_rc=c3_native_receiver_start_rx(&rx_stream_timing,rx_payload_sink,NULL,
        acquisition_acl_idle,NULL,&opened);
    if(open_rc!=ESP_OK) {
        ESP_LOGE(TAG,"Native RX bootstrap refused rc=%d stage=%u worker=%u sink=%u listener=%u owner=%u event=%08" PRIx32 "; ownership retained",
            open_rc,(unsigned)opened.stage,opened.worker_started,opened.sink_installed,
            opened.open.listener_installed,opened.open.owner_installed,opened.open.start.result);
        c3_rx_owner_log();c3_radio_callback_probe_log();
        return false;
    }
    result=opened.open.start.result;
    ESP_LOGI(TAG,"Component native RX ready stage=%u",(unsigned)opened.stage);
#else
    /* The diagnostic boot never starts advertising. Wait for host sync. */
#if !CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    vTaskDelay(pdMS_TO_TICKS(8000u));
#endif
    if (!ble_hs_synced() || connection_handle != BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGW(TAG, "DTM RX skipped: host not idle and synchronized");
        return false;
    }
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
    esp_err_t probe_rc = c3_rx_param_probe_init();
    if (probe_rc != ESP_OK) {
        ESP_LOGE(TAG, "RX probe setup failed: %s", esp_err_to_name(probe_rc));
        start_advertising();
        return false;
    }
#endif
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    if (c3_bis_rx_sdu_start(&rx_stream_timing)!=ESP_OK) {
        ESP_LOGE(TAG,"SDU task start failed");
        return false;
    }
#endif
    c3_dtm_probe_set_sink(rx_payload_sink, NULL);
#endif
#if C3_CIS_RE_RX_FIXED_CHANNEL >= 0
    if(c3_dtm_probe_prepare_payload_capacity()<155u) {
        ESP_LOGE(TAG,"Fixed-channel 155-byte payload capacity unavailable");
        c3_rx_param_probe_stop_timer();
        return false;
    }
    rx_expected_length=155u;
    ESP_LOGI(TAG,"Synthetic fixed-channel source check: BLE channel=%u AA=57da3e36 CRC=9c64c0 length<=155",
        (unsigned)C3_CIS_RE_RX_FIXED_CHANNEL);
#endif
    dtm_test_active = true;

#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    c3_bis_rx_open_t open_receipt={0};
    if (!c3_bis_rx_open(19u,2u,&open_receipt)) {
        ESP_LOGE(TAG,"RX open refused listener=%d installed=%u owner=%u submit=%d confirmed=%u event=%08" PRIx32,
            open_receipt.listener_rc,open_receipt.listener_installed,open_receipt.owner_installed,
            open_receipt.start.submit_rc,open_receipt.start.confirmed,open_receipt.start.result);
        /* Retain partial setup; no blind listener teardown or advertising. */
        return false;
    }
    result=open_receipt.start.result;
#else
    rc = c3_bis_rx_host_listen_start();
    if (rc != 0) {
        dtm_test_active = false;
        ESP_LOGE(TAG, "DTM listener registration failed: %d", rc);
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
        c3_rx_param_probe_stop_timer();
#endif
        return false;
    }
#if C3_CIS_RE_RX_STATIC_OWNER
    if (!c3_rx_owner_install()) {
        ESP_LOGE(TAG, "Static RX owner installation refused");
        dtm_test_active = false;
        c3_rx_param_probe_stop_timer();
        c3_bis_rx_host_listen_stop();
        start_advertising();
        return false;
    }
#endif
    c3_bis_rx_start_t start_receipt={0};
    bool start_confirmed=c3_bis_rx_start(19u,2u,&start_receipt);
    rc=start_receipt.submit_rc;
    if (rc != 0) {
        dtm_test_active = false;
        ESP_LOGE(TAG, "DTM RX start failed: %d", rc);
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
        c3_rx_param_probe_stop_timer();
#endif
        c3_bis_rx_host_listen_stop();
        start_advertising();
        return false;
    }
    result=start_receipt.result;
    if (!start_confirmed) {
        ESP_LOGE(TAG, "DTM RX start not confirmed: event=%08x", result);
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
        c3_rx_param_probe_stop_timer();
#endif
        c3_bis_rx_host_listen_stop();
        return false;
    }
#endif
#endif
    c3_bis_receiver_receiving();
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    ESP_LOGI(TAG, "live BIS RX started: PHY=2M run_seconds=%u (0=unlimited)",
             (unsigned)C3_CIS_RE_RX_RUN_SECONDS);
    const int64_t rx_begin_us = esp_timer_get_time();
#if CONFIG_FREERTOS_HZ >= 1000
    const unsigned drain_period_ms = 1;
#else
    const unsigned drain_period_ms = 10;
#endif
#else
    ESP_LOGI(TAG, "DTM RX started: confirmed status=0 channel=19 PHY=2M window=15s");
    const unsigned iterations = 1500;
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    rx_loop_context_t loop_context={rx_begin_us,rx_begin_us+2000000};
#if C3_CIS_RE_NATIVE_BACKEND
    const c3_bis_rx_loop_hooks_t loop_hooks={rx_run_poll,rx_loop_consume,rx_loop_stop};
    c3_native_run_receipt_t run_receipt;
    bool run_clean=c3_native_receiver_run(&loop_hooks,&loop_context,rx_begin_us,
        C3_CIS_RE_RX_RUN_SECONDS,drain_period_ms,&rx_sdu_stats,rx_sdu_drain,&run_receipt);
    c3_bis_rx_session_receipt_t session_receipt=run_receipt.radio;
    receiver_native_result(run_receipt.service_rc);
#else
    const c3_bis_rx_loop_hooks_t loop_hooks={rx_loop_poll,rx_loop_consume,rx_loop_stop};
    c3_bis_rx_session_receipt_t session_receipt;
    bool run_clean=c3_bis_rx_session_run(&loop_hooks,&loop_context,rx_begin_us,
        C3_CIS_RE_RX_RUN_SECONDS,drain_period_ms,&rx_sdu_stats,rx_sdu_drain,&session_receipt);
#endif
    if(!run_clean) {
        ESP_LOGE(TAG,"Radio session refused stage=%u; retaining ownership",(unsigned)session_receipt.stage);
        return false;
    }
    c3_bis_rx_finish_t finish=session_receipt.finish;
#if C3_CIS_RE_I2S_PLAYBACK
    if(c3_bis_pcm_output_end()!=ESP_OK) {
        ESP_LOGE(TAG,"I2S drain failed; retaining session");return false;
    }
#endif
    rc=finish.end.submit_rc;result=finish.end.result;
    bool confirmed=true;
#else
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    rx_loop_context_t loop_context={rx_begin_us,rx_begin_us+2000000};
    const c3_bis_rx_loop_hooks_t loop_hooks={rx_loop_poll,rx_loop_consume,rx_loop_stop};
    if (!c3_bis_rx_loop(&loop_hooks,&loop_context,rx_begin_us,
            C3_CIS_RE_RX_RUN_SECONDS,drain_period_ms)) {
        ESP_LOGE(TAG,"Live RX loop invocation refused; retaining ownership");return false;
    }
#else
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    for (;;) {
#else
    for (unsigned i = 0; i < iterations; ++i) {
#endif
#if C3_CIS_RE_NATIVE_BACKEND
        receiver_native_poll();
#endif
        c3_dtm_probe_drain();
#if C3_CIS_RE_RX_COMPLETION_TRACE
        c3_rx_completion_trace_drain();
#endif
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
        rx_sdu_drain();
        if (c3_bis_receiver_stop_requested()) {
            ESP_LOGI(TAG,"Application requested owned RX stop");
            break;
        }
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
        if (rx_terminate_received) {
            ESP_LOGI(TAG,"BIG termination policy reason=%02x instant=%u; stopping owned RX",
                rx_termination.reason,rx_termination.instant);
            break;
        }
        if(!c3_big_control_watch_tick(&rx_control_watch,c3_rx_param_probe_bis_counter())) {
            ESP_LOGE(TAG,"Unheard BIG control CSSN=%u first_counter=%u now=%u; stopping owned RX",
                rx_control_watch.pending_cssn,rx_control_watch.first_counter,c3_rx_param_probe_bis_counter());
            c3_rx_param_probe_map_fail();
        }
        if(c3_rx_param_probe_map_fault()) {
            ESP_LOGE(TAG,"BIG map instant missed/conflict; stopping owned RX");
            break;
        }
#endif
        int64_t rx_now_us = esp_timer_get_time();
#if C3_CIS_RE_RX_SILENCE_MS > 0 || C3_CIS_RE_NATIVE_BACKEND
        int64_t live_reference_us = rx_last_audio_us ? rx_last_audio_us : rx_begin_us;
        if (rx_now_us - live_reference_us >= (int64_t)rx_session_timeout_ms() * 1000) {
            rx_silence_timeout=true;
            ESP_LOGW(TAG,"BIS audio silence policy elapsed_ms=%" PRId64 "; stopping owned RX",
                (rx_now_us-live_reference_us)/1000);
            break;
        }
#endif
        if (C3_CIS_RE_RX_RUN_SECONDS != 0u &&
            rx_now_us - rx_begin_us >= (int64_t)C3_CIS_RE_RX_RUN_SECONDS * 1000000) {
            ESP_LOGI(TAG, "RX configured time limit reached; requesting stock TestEnd");
            break;
        }
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
        if (rx_now_us >= rx_next_summary_us) {
            rx_next_summary_us = rx_now_us + 2000000;
            c3_rx_phase_stats_t phase;
            c3_rx_param_probe_phase_stats(&phase);
            ESP_LOGI(TAG, "RX progress events=%" PRIu32 " decoded=%" PRIu32
                     " missing=%" PRIu32 " errors=%" PRIu32 " phase_hus=%" PRId32 " pcm_peak=%" PRIu32
                 " scheduled_skips=%" PRIu32 " skip_batches=%" PRIu32 " skip_max=%" PRIu32,
                     c3_rx_param_probe_event_number(), rx_lc3_decoder.decoded_frames,
                     rx_lc3_missing, rx_lc3_decoder.decode_errors, phase.filtered_hus, rx_lc3_peak,
                 phase.scheduled_skips,phase.skip_batches,phase.maximum_skip_batch);
        }
#else
        (void)rx_next_summary_us;
#endif
        if (c3_rx_param_probe_completion_quota_reached()) {
            ESP_LOGI(TAG, "RX completion quota reached; requesting stock TestEnd");
            /* Stock stop branches on raw test state+42. Immediate quota
             * stop missed its completion in a queued/start transition.
             * Task-only settling experiment; not a hardware RX bound. */
            vTaskDelay(pdMS_TO_TICKS(50));
            break;
        }
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
        vTaskDelay(pdMS_TO_TICKS(drain_period_ms));
#else
        vTaskDelay(pdMS_TO_TICKS(10u));
#endif
    }
#endif
    c3_bis_receiver_stopping();
    c3_bis_rx_host_receipt_clear();
    result = 0u;
#if C3_CIS_RE_RX_OWNED_STOP
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    if (!c3_bis_rx_retire(&loop_hooks,&loop_context)) {
        ESP_LOGE(TAG,"Owned shutdown timed out; retaining receive object and ownership");
        c3_dtm_probe_log();
#if C3_CIS_RE_RX_COMPLETION_TRACE
        /* Read-only SPSC snapshot; retain all native ownership on failure. */
        c3_rx_completion_trace_log();
#endif
        return false;
    }
#else
    c3_radio_callback_probe_request_stop();
    int64_t stop_deadline_us=esp_timer_get_time()+250000;
    while (!c3_radio_callback_probe_stop_retired() && esp_timer_get_time()<stop_deadline_us) {
        /* Final callbacks can copy payloads while ownership retires. Keep the
         * producer handoff live before its8ms SDU deadline, not after HCI end. */
#if C3_CIS_RE_NATIVE_BACKEND
        receiver_native_poll();
#endif
        c3_dtm_probe_drain();
#if C3_CIS_RE_RX_COMPLETION_TRACE
        c3_rx_completion_trace_drain();
#endif
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
        rx_sdu_drain();
#endif
        vTaskDelay(pdMS_TO_TICKS(1u));
    }
    bool owned_retired = c3_radio_callback_probe_stop_retired();
    ESP_LOGI(TAG, "Owned RX shutdown: queue_retired=%u", (unsigned)owned_retired);
    if (!owned_retired) {
        ESP_LOGE(TAG, "Owned shutdown timed out; retaining receive object and ownership");
        c3_dtm_probe_log();
        return false;
    }
    /* Receipt may already have been published before entering the wait loop. */
    c3_dtm_probe_drain();
#if C3_CIS_RE_RX_COMPLETION_TRACE
    c3_rx_completion_trace_drain();
#endif
    c3_rx_param_probe_stop_timer();
#endif
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    c3_bis_rx_finish_t finish={0};
    if (!c3_bis_rx_finish(&rx_sdu_stats,rx_sdu_drain,&finish)) {
        ESP_LOGE(TAG,"RX finish refused end=%d confirmed=%u worker=%d ready=%u listener=%d; retaining state",
            finish.end.submit_rc,finish.end.confirmed,finish.worker_rc,
            finish.worker_restart_ready,finish.listener_rc);
        return false;
    }
#if C3_CIS_RE_I2S_PLAYBACK
    if(c3_bis_pcm_output_end()!=ESP_OK) {
        ESP_LOGE(TAG,"I2S drain failed; retaining session");return false;
    }
#endif
    rc=finish.end.submit_rc;result=finish.end.result;
    bool confirmed=true;
#elif CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    c3_bis_rx_end_t end_receipt={0};
    bool end_clean=c3_bis_rx_end(&end_receipt);
    rc=end_receipt.submit_rc;result=end_receipt.result;
    bool confirmed=end_receipt.confirmed && end_clean;
#else
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
    c3_rx_param_probe_begin_stop();
#endif
    rc = ble_gap_dtm_stop();
    uint32_t end_result=0;
    bool confirmed = rc == 0 && c3_bis_rx_host_wait(BLE_GAP_DTM_END_EVT,&end_result,3000u);
    result=(unsigned)end_result;
#if C3_CIS_RE_RX_STATIC_OWNER
    if (confirmed && !c3_rx_owner_idle()) {
        ESP_LOGE(TAG, "HCI end completed but static receive ownership remains");
        confirmed = false;
    }
#endif
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
    c3_rx_param_probe_stop_timer();
#endif
#endif
#endif
    ESP_LOGI(TAG, "DTM RX ended: submit_rc=%d confirmed=%u status=%u received_packets=%u",
             rc, (unsigned)confirmed, (result >> 16) & 0xffu, result & 0xffffu);
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    c3_dtm_probe_drain();
#if C3_CIS_RE_NRF_NATIVE_SOURCE
    ESP_LOGI(TAG,"nRF PRBS payloads matched=%" PRIu32 " mismatched=%" PRIu32,rx_prbs_good,rx_prbs_bad);
#endif
    c3_dtm_probe_set_sink(NULL, NULL);
#endif
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    bool sdu_restart_ready=finish.worker_restart_ready;
    esp_err_t sdu_stop=finish.worker_rc;
#else
    bool sdu_restart_ready=false;
    esp_err_t sdu_stop=c3_bis_rx_sdu_stop(&rx_sdu_stats,rx_sdu_drain,
                                          &sdu_restart_ready);
#endif
    if (rx_lc3_loss_run) {
        if(rx_loss_burst_count<256u) ++rx_loss_burst_count;
        unsigned bucket=rx_lc3_loss_run<8u ? rx_lc3_loss_run-1u : 7u;
        ++rx_lc3_gap_bursts[bucket];
        rx_lc3_loss_run=0;
    }
    ESP_LOGI(TAG,"SDU worker stop=%d consumed=%" PRIu32 " pending=%" PRIu32
        " input_drops=%" PRIu32 " output_drops=%" PRIu32,
        sdu_stop,rx_sdu_consumed,rx_sdu_stats.pending,
        rx_sdu_stats.input_drops,rx_sdu_stats.output_drops);
#endif
    c3_dtm_probe_log();
    vTaskDelay(1); /* Task-only cleanup diagnostics; let idle run between batches. */
#if C3_CIS_RE_RX_COMPLETION_TRACE
    c3_rx_completion_trace_log();
    vTaskDelay(1);
#endif
#if C3_CIS_RE_RX_STATIC_OWNER
    c3_rx_owner_log();
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    /* Task-only output after RX stops; UART writes must not stall ring drain. */
    for (unsigned i = 0; i < rx_first_count; ++i) {
        ESP_LOGI(TAG, "live BIS copied event=%" PRIu32 " header=%02x length=%u",
                 rx_first_payloads[i].event, rx_first_payloads[i].header,
                 rx_first_payloads[i].length);
        ESP_LOG_BUFFER_HEX(TAG, rx_first_payloads[i].payload, rx_first_payloads[i].length);
        vTaskDelay(1);
    }
#endif
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
    ESP_LOGI(TAG, "RX task sink delivered=%" PRIu32 " bad_time=%" PRIu32
             " bad_shape=%" PRIu32, rx_sink_count, rx_sink_bad_time, rx_sink_bad_shape);
#if C3_CIS_RE_NRF_NATIVE_SOURCE
    ESP_LOGI(TAG,"nRF PRBS payloads matched=%" PRIu32 " mismatched=%" PRIu32,rx_prbs_good,rx_prbs_bad);
#endif
    c3_dtm_probe_set_sink(NULL, NULL);

#endif
    bool clean_stop = confirmed && ((result >> 16) & 0xffu) == 0u;
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    clean_stop = clean_stop && sdu_stop == ESP_OK &&
                 rx_sdu_stats.pending == 0u && sdu_restart_ready;
#endif
    ESP_LOGI(TAG, "RX session cleanup receipt: clean=%u", (unsigned)clean_stop);
#if !(CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY))
    c3_bis_rx_host_listen_stop();
#endif
    if (clean_stop) {
        dtm_test_active = false;
        start_advertising();
    }
    return clean_stop;
}
#endif

#if CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST && !C3_CIS_RE_LEAN_BUILD
#if !C3_CIS_RE_NRF_NATIVE_SOURCE && (!C3_CIS_RE_NATIVE_BACKEND || C3_CIS_RE_APP_CANCEL_PENDING || C3_CIS_RE_APP_CANCEL_ACQUISITION)
typedef struct { bool started;uint32_t passes; } receiver_selection_wait_t;
static c3_bis_acquisition_wait_result_t receiver_selection_service(void *context)
{
    receiver_selection_wait_t *state=context;
    (void)state;
#if C3_CIS_RE_APP_CANCEL_PENDING
        if (rx_session_number==1u && atomic_load(&periodic_acquisition.owner.sync_attempts)>0u &&
            atomic_load(&periodic_acquisition.owner.sync_requested) && !atomic_load(&periodic_acquisition.owner.sync_established))
            (void)c3_bis_receiver_request_stop();
#endif
#if C3_CIS_RE_APP_CANCEL_ACQUISITION
        if (rx_session_number==1u && atomic_load(&periodic_acquisition.owner.sync_established))
            (void)c3_bis_receiver_request_stop();
#endif
        if (c3_bis_receiver_stop_requested()) return C3_BIS_ACQUISITION_CANCELLED;
#if C3_CIS_RE_RX_SESSIONS == 0 && !C3_CIS_RE_NATIVE_BACKEND
        bool acquisition_enabled = atomic_load_explicit(&periodic_acquisition.owner.enabled,memory_order_acquire);
        if (acquisition_enabled) state->started = true;
        if (state->started && !acquisition_enabled) {
            ESP_LOGE(TAG,"Acquisition service stopped by failed ownership gate"); return C3_BIS_ACQUISITION_FAILED;
        }
        if (atomic_exchange_explicit(&periodic_acquisition.owner.sync_lost_pending,false,memory_order_acquire) &&
            !service_reacquire_lost_sync()) {
            ESP_LOGE(TAG,"Lost-sync reacquisition failed; retaining controller state"); return C3_BIS_ACQUISITION_FAILED;
        }
        if (state->passes && state->passes % 1000u == 0u) ESP_LOGI(TAG,"BIS service waiting for accepted stream");
#endif
    ++state->passes;
    return C3_BIS_ACQUISITION_WAITING;
}
#endif
#if C3_CIS_RE_NATIVE_BACKEND && (C3_CIS_RE_NATIVE_CONTRACT_PROBE || !C3_BIS_COMPONENT_HANDOFF)
static bool receiver_native_handoff_request(const c3_biginfo_t *info,
    const c3_bis_rx_candidate_t *candidate,uint16_t native_pa_handle,void *context)
{
    (void)context;(void)candidate;
#if !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    esp_err_t request_rc=c3_native_receiver_discovery_request(native_pa_handle,info,&receiver_native_big);
    if(request_rc!=ESP_OK)ESP_LOGE(TAG,"Component BIG request refused rc=%d",request_rc);
    return request_rc==ESP_OK;
#else
    if (!c3_native_gap_nimble_drain_pa()) {
        ESP_LOGE(TAG,"Native PA snapshot delivery failed before handoff");return false;
    }
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED && C3_CIS_RE_NATIVE_CONTRACT_PROBE
    if (!c3_native_iso_probe_candidate(candidate)) {
        ESP_LOGE(TAG,"Native BASE observation disagrees with selected candidate");return false;
    }
#endif
    if (c3_native_receiver_announcement(native_pa_handle,info)!=ESP_OK
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        || !c3_native_iso_probe_announcement(native_pa_handle,info)
#endif
        ) {
        ESP_LOGE(TAG,"Native BIGInfo announcement refused"); return false;
    }
#if C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL || !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    esp_ble_iso_big_t *native_big=receiver_native_big;
    if((!native_big && c3_native_receiver_request_sync(native_pa_handle,&native_big)!=ESP_OK) || !native_big) {
        ESP_LOGE(TAG,"Native BIG request refused"); return false;
    }
    receiver_native_big=native_big;
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_sync_received(native_big);
#endif
#else
    /* Explicit foreign-task mailbox diagnostic, not the normal owner path. */
    if (!c3_native_iso_probe_request(native_pa_handle)) {
        ESP_LOGE(TAG,"Native BIG request refused"); return false;
    }
#endif
    return true;
#endif
}
static bool receiver_native_handoff_notify(void *context)
{
    (void)context;
    if(!c3_native_receiver_discovery_release_notify()) {
        ESP_LOGE(TAG,"Native local PA stop delivery failed");return false;
    }
    return true;
}
#endif
static bool run_bis_handoff_test(void)
{
    c3_biginfo_t info;
    c3_bis_plan_t plan;
    c3_bis_rx_candidate_t session_candidate={0};
    uint32_t coarse=0,fine=0;
#if C3_CIS_RE_NRF_NATIVE_SOURCE
    for (unsigned i=0; i<300 && !ble_hs_synced(); ++i) vTaskDelay(pdMS_TO_TICKS(10));
    if (!ble_hs_synced() || connection_handle != BLE_HS_CONN_HANDLE_NONE ||
        ble_gap_disc_active() || !c3_sync_probe_controller_idle() ||
        !c3_sync_probe_activity_released()) {
        ESP_LOGE(TAG,"Synthetic source refused: controller not exclusively idle");
        return false;
    }
    info=(c3_biginfo_t){.iso_interval=8,.max_sdu=155,.num_bis=1,.nse=3,
        .bn=1,.irc=3,.max_pdu=155,.phy=1,.sub_interval_us=994,
        .sdu_interval_us=10000,.channel_map={255,255,255,255,31}};
    plan=(c3_bis_plan_t){.access_address=0x57da3e36,.crc_init=0x9c64c0,.count=3};
    ESP_LOGI(TAG,"Synthetic nRF fixture: no BIG/codec; channels17/31/32/33, phase step50us");
#else
#if C3_BIS_COMPONENT_HANDOFF && !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_discovery_t discovery=receiver_discovery;
#if C3_CIS_RE_APP_CANCEL_PENDING || C3_CIS_RE_APP_CANCEL_ACQUISITION
    receiver_selection_wait_t selection_wait={0};
    discovery.service=receiver_selection_service;discovery.context=&selection_wait;
#endif
    const c3_native_acquire_t acquisition={.discovery=&discovery,.big=&receiver_native_big,
        .timeout_ms=C3_CIS_RE_RX_SESSIONS==0?0u:10000u,.lead_hus=40000u};
    c3_native_acquire_result_t acquired;
    esp_err_t acquisition_rc=c3_native_receiver_acquire(&acquisition,&info,&plan,
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
        &session_candidate,
#else
        NULL,
#endif
        &acquired);
    if(acquired.selection==C3_BIS_ACQUISITION_CANCELLED)return cancel_periodic_acquisition();
    if(acquisition_rc!=ESP_OK) {
        ESP_LOGE(TAG,"Component acquisition refused rc=%d selection=%u discovery=%u handoff=%u; state retained",
            acquisition_rc,(unsigned)acquired.selection,(unsigned)acquired.discovery_stage,(unsigned)acquired.handoff.stage);
        return false;
    }
    coarse=acquired.handoff.coarse;fine=acquired.handoff.fine;
#else
#if !C3_CIS_RE_NATIVE_BACKEND || C3_CIS_RE_APP_CANCEL_PENDING || C3_CIS_RE_APP_CANCEL_ACQUISITION
    receiver_selection_wait_t selection_wait={0};
#endif
#if C3_CIS_RE_NATIVE_BACKEND
    c3_native_discovery_t discovery=receiver_discovery;
#if C3_CIS_RE_APP_CANCEL_PENDING || C3_CIS_RE_APP_CANCEL_ACQUISITION
    discovery.service=receiver_selection_service;discovery.context=&selection_wait;
#endif
    c3_native_discovery_stage_t discovery_stage;
    c3_bis_acquisition_wait_result_t selected=c3_native_receiver_discovery_wait(
        &discovery,C3_CIS_RE_RX_SESSIONS==0?0u:10000u,&info,&plan,
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
        &session_candidate,
#else
        NULL,
#endif
        &discovery_stage);
    if(selected==C3_BIS_ACQUISITION_FAILED)
        ESP_LOGE(TAG,"Component discovery refused stage=%u",(unsigned)discovery_stage);
#else
    c3_bis_acquisition_wait_result_t selected=c3_bis_acquisition_wait_selected(
        &periodic_acquisition,&info,&plan,
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
        &session_candidate,
#else
        NULL,
#endif
        C3_CIS_RE_RX_SESSIONS==0 ? 0u : 10000u,receiver_selection_service,&selection_wait);
#endif
    if (selected==C3_BIS_ACQUISITION_CANCELLED) return cancel_periodic_acquisition();
    if (selected!=C3_BIS_ACQUISITION_READY) {
        ESP_LOGW(TAG,"BIS selection wait stopped result=%u",(unsigned)selected);
        return false;
    }
#if C3_BIS_COMPONENT_HANDOFF
    c3_bis_acquisition_handoff_result_t handoff_result;
#if C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    bool handoff_ok=c3_native_receiver_discovery_handoff(&discovery,&info,&plan,
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
        &session_candidate,
#else
        NULL,
#endif
        &receiver_native_big,40000u,&handoff_result);
#else
    const c3_bis_acquisition_handoff_t handoff={.acquisition=&periodic_acquisition,
        .before_release=receiver_native_handoff_request,.after_release=receiver_native_handoff_notify,
        .acl_idle=acquisition_acl_idle,.lead_hus=40000u};
    bool handoff_ok=c3_bis_acquisition_handoff_run(&handoff,&info,&plan,
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
        &session_candidate,
#else
        NULL,
#endif
        &handoff_result);
#endif
    if(!handoff_ok) {
        ESP_LOGE(TAG,"Component BIS handoff refused stage=%u; state retained",(unsigned)handoff_result.stage);
        return false;
    }
    coarse=handoff_result.coarse;fine=handoff_result.fine;
    ESP_LOGI(TAG,"Component BIS handoff ready stage=%u",(unsigned)handoff_result.stage);
#else
    /* Bounded acquisition freshness check: allow the 71.25ms fixture to
     * supply another announcement, without extending real-time callbacks. */
    (void)c3_bis_acquisition_wait_progress(&periodic_acquisition,&info,250u);
    /* Candidate publication occurs inside the logger drain, before its normal
     * scan cancellation. Stop acquisition explicitly before changing ownership. */
#if C3_CIS_RE_NATIVE_BACKEND
    if (!c3_native_gap_nimble_drain_pa()) {
        ESP_LOGE(TAG,"Native PA snapshot delivery failed before handoff");return false;
    }
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED && C3_CIS_RE_NATIVE_CONTRACT_PROBE
    if (!c3_native_iso_probe_candidate(&session_candidate)) {
        ESP_LOGE(TAG,"Native BASE observation disagrees with selected candidate");return false;
    }
#endif
    uint16_t native_pa_handle=atomic_load(&periodic_acquisition.owner.sync_handle);
    if (c3_native_receiver_announcement(native_pa_handle,&info)!=ESP_OK
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        || !c3_native_iso_probe_announcement(native_pa_handle,&info)
#endif
        ) {
        ESP_LOGE(TAG,"Native BIGInfo announcement refused"); return false;
    }
#if C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL || !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    esp_ble_iso_big_t *native_big=receiver_native_big;
    if((!native_big && c3_native_receiver_request_sync(native_pa_handle,&native_big)!=ESP_OK) || !native_big) {
        ESP_LOGE(TAG,"Native BIG request refused"); return false;
    }
    receiver_native_big=native_big;
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_sync_received(native_big);
#endif
#else
    /* Explicit foreign-task mailbox diagnostic, not the normal owner path. */
    if (!c3_native_iso_probe_request(native_pa_handle)) {
        ESP_LOGE(TAG,"Native BIG request refused"); return false;
    }
#endif
#endif
    if (!c3_bis_acquisition_release_owned(&periodic_acquisition)) return false;
#if C3_CIS_RE_NATIVE_BACKEND
    if (!c3_native_gap_nimble_drain_pa()) {
        ESP_LOGE(TAG,"Native local PA stop delivery failed");return false;
    }
#endif
    /* Refresh in the original controller time domain before any stock reset
     * translates the plan. Only accept the same BIG/transport and nonolder count. */
    c3_biginfo_t latest_info=info;
    c3_bis_plan_t latest_plan=plan;
    if(!c3_bis_handoff_refresh_selected(&latest_info,&latest_plan,
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
                                      &session_candidate
#else
                                      NULL
#endif
                                      )) {
        ESP_LOGW(TAG,"BIS handoff latest snapshot changed BIG/transport or became stale; RX skipped");
        return false;
    }
    ESP_LOGI(TAG,"BIS snapshot refresh payload_count=%" PRIu64 "->%" PRIu64
        " anchor_hus=%" PRIu64 "->%" PRIu64 " map=%02x%02x%02x%02x%02x",
        info.payload_count,latest_info.payload_count,plan.anchor_hus,latest_plan.anchor_hus,
        latest_info.channel_map[0],latest_info.channel_map[1],latest_info.channel_map[2],
        latest_info.channel_map[3],latest_info.channel_map[4]);
    info=latest_info;plan=latest_plan;
    c3_sync_probe_set_established(false);
    atomic_store_explicit(&periodic_acquisition.owner.sync_established, false, memory_order_release);
#endif
#endif /* normal/legacy acquisition */
#endif
#if C3_BIS_COMPONENT_HANDOFF
    bool planned=true;
#elif CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && !C3_CIS_RE_NRF_NATIVE_SOURCE
    bool planned=c3_bis_handoff_prepare(&info,&plan,acquisition_acl_idle,NULL,
                                        40000u,&coarse,&fine);
#else
    c3_bt_probe_time_read(&coarse, &fine);
    uint64_t now = (uint64_t)coarse * 625 + fine;
#if C3_CIS_RE_NRF_NATIVE_SOURCE
    plan.anchor_hus=(now+40000u)%C3_BT_CLOCK_WRAP_HUS;
    bool planned=true;
#else
    bool planned=c3_bis_plan_advance(&plan,&info,now,40000);
#endif
#endif
#if C3_CIS_RE_NATIVE_BACKEND && CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED && !C3_BIS_COMPONENT_PROFILE
    uint8_t selected_index=c3_native_iso_relay_bis_index();
    if(!c3_bis_rx_candidate_select(&session_candidate,selected_index) ||
       !c3_bis_plan_reselect(&info,&plan,selected_index)) {
        ESP_LOGE(TAG,"Selected BIS%u unavailable in BASE/BIG",selected_index);return false;
    }
    ESP_LOGI(TAG,"Selected BIS%u location=%08" PRIx32,selected_index,
        session_candidate.base.channel_allocation);
#endif
    ESP_LOGI(TAG, "BIS handoff released=1 future_plan=%u now=(%" PRIu32 ",%" PRIu32 ")"
             " event=%u anchor=(%" PRIu64 ",%" PRIu64 ") channel=%u AA=%08" PRIx32 " CRC=%06" PRIx32
             " uncertainty_hus=%u",
             planned, coarse, fine, plan.event_counter, plan.anchor_hus / 625,
             plan.anchor_hus % 625, plan.channel[0], plan.access_address, plan.crc_init, plan.uncertainty_hus);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
    c3_bis_profile_t profile;
#if C3_BIS_COMPONENT_PROFILE
    c3_native_profile_result_t prepared={.stage=C3_NATIVE_PROFILE_ARGUMENT,
        .radio_stage=C3_BIS_RX_PREPARE_ARGUMENT};
    if(!planned || c3_native_receiver_prepare_candidate(&info,&plan,&session_candidate,
        &profile,&prepared)!=ESP_OK) {
        ESP_LOGE(TAG,"Native profile preparation refused stage=%u radio_stage=%u; backing retained",
            (unsigned)prepared.stage,(unsigned)prepared.radio_stage);return false;
    }
    ESP_LOGI(TAG,"Component native profile ready stage=%u radio_stage=%u",
        (unsigned)prepared.stage,(unsigned)prepared.radio_stage);
#else
    c3_bis_rx_prepare_stage_t prepare_stage=C3_BIS_RX_PREPARE_ARGUMENT;
    if (!planned || !c3_bis_rx_prepare(&info,&plan,&session_candidate.base,&profile,&prepare_stage)) {
        ESP_LOGE(TAG,"BIS cold preparation refused stage=%u; retaining backing",(unsigned)prepare_stage);
        return false;
    }
#endif
#else
    if (!planned || !c3_rx_param_probe_configure_bis(&info, &plan)) {
        ESP_LOGW(TAG, "live BIS RX preparation rejected; no test started");
        return false;
    }
    if (!c3_rx_param_probe_backing_inventory()) {
        ESP_LOGW(TAG,"Read-only backing inventory rejected; RX skipped");
        return false;
    }
#if C3_CIS_RE_RX_COMPLETION_TRACE
    if (!c3_rx_completion_trace_reset()) {
        ESP_LOGE(TAG,"RX completion ring not empty before new session"); return false;
    }
#endif
#endif
    rx_session_task_reset();
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    rx_audio_channels=1;rx_stereo_distinct=rx_stereo_pair_errors=0;
#endif
    rx_expected_length = info.max_sdu;
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
    /* Maximum transport SDU and selected one-frame codec size are distinct. */
    rx_expected_length = profile.sdu_bytes;
    rx_audio_channels = profile.channels;
#if C3_CIS_RE_DUAL_BIS_BACKEND
    rx_audio_channels=2u;rx_dual_decode_errors=0;
    memset(&rx_dual_poll_timing,0,sizeof(rx_dual_poll_timing));
#if !C3_BIS_COMPONENT_ENCODED
    if(!c3_bis_dual_init(&rx_dual_router,100u,C3_CIS_RE_SDU_DELAY_US))return false;
#endif
#endif
#endif
#if C3_BIS_COMPONENT_ROUTER
    if(c3_native_receiver_router_init(&rx_packet_router,rx_expected_length,
#if C3_CIS_RE_BIG_CONTROL_DROP_FIRST
        rx_admit_control_map,
#else
        NULL,
#endif
        NULL)!=ESP_OK){ESP_LOGE(TAG,"Component packet router refused");return false;}
#endif
    if (!c3_bis_frame_sink_init(&rx_app_sink,rx_expected_length,NULL,NULL)) {
        ESP_LOGE(TAG,"Application frame sink refused");return false;
    }
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    memcpy(rx_loss_channel_map,info.channel_map,sizeof(rx_loss_channel_map));
    rx_loss_aa=plan.access_address;
#if CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST
    unsigned selected_rate = CONFIG_C3_CIS_RE_BIS_LC3_SAMPLE_RATE;
#else
    unsigned selected_rate = 0; /* Encoded receiver does not select decoder rate. */
#endif
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
    selected_rate = profile.sample_rate_hz;
#endif
#if CONFIG_C3_CIS_RE_BIS_BASE_REQUIRED
    rx_stream_timing=profile.timing;
#else
    if (!c3_bis_timing_build(&info,0,&rx_stream_timing)) {
        ESP_LOGE(TAG,"BIS presentation timing configuration rejected");
        return false;
    }
#endif
#if C3_CIS_RE_NATIVE_BACKEND && !C3_BIS_COMPONENT_PROFILE
    if (c3_native_receiver_configure(&info)!=ESP_OK
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        || !c3_native_iso_probe_configure(&info)
#endif
        ) {
        ESP_LOGE(TAG,"Native transport configuration refused"); return false;
    }
#endif
#if C3_BIS_COMPONENT_ENCODED
    if(c3_native_receiver_encoded_init(&rx_encoded,&rx_stream_timing,rx_expected_length,
#if C3_CIS_RE_DUAL_BIS_BACKEND
        &rx_dual_router
#else
        NULL
#endif
        )!=ESP_OK){ESP_LOGE(TAG,"Component encoded service refused");return false;}
#endif
    ESP_LOGI(TAG,"BIS estimated timing BIG_sync_us=%" PRIu32 " presentation_delay_us=%" PRIu32,
        rx_stream_timing.big_sync_delay_us,rx_stream_timing.presentation_delay_us);
    ESP_LOGI(TAG,"Player output trim_us=%u local_presentation_delay_us=%u; advertised BASE unchanged",
        (unsigned)C3_SAMPLE_I2S_EXTRA_DELAY_US,
        (unsigned)(rx_stream_timing.presentation_delay_us+C3_SAMPLE_I2S_EXTRA_DELAY_US));
#if C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    ESP_LOGI(TAG,"Native payload-only mode: LC3 decoder disabled rate=%u channels=%u SDU_bytes=%u",
        selected_rate,rx_audio_channels,rx_expected_length);
#else
    esp_audio_err_t open_rc=c3_lc3_session_open(&rx_codec_session,selected_rate,
        rx_audio_channels,C3_CIS_RE_DUAL_BIS_BACKEND?2u*rx_expected_length:rx_expected_length);
    if (open_rc != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "LC3 RX decoder setup rejected; radio test skipped");
        return false;
    }
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
    if(selected_rate!=48000u || rx_expected_length!=100u || rx_audio_channels!=1u) {
        (void)c3_lc3_session_close(&rx_codec_session);return false;
    }
    rx_dual_left_packets=rx_dual_right_packets=rx_dual_pairs=rx_dual_bad=0;
    rx_dual_left_seen=false;
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
    atomic_store(&rx_dual_write,0u);atomic_store(&rx_dual_read,0u);
    atomic_store(&rx_dual_decoded,0u);atomic_store(&rx_dual_errors,0u);
    atomic_store(&rx_dual_peak,0u);atomic_store(&rx_dual_drops,0u);
    if(!rx_dual_codec_command(1u)){(void)c3_lc3_session_close(&rx_codec_session);return false;}
#endif
#endif
    ESP_LOGI(TAG, "LC3 RX profile rate=%u frame_bytes=%u pcm_samples=%u",
             selected_rate,
             rx_lc3_decoder.frame_bytes, rx_lc3_decoder.pcm_samples);
    ESP_LOGI(TAG,"LC3 channel layout channels=%u SDU_bytes=%u",rx_audio_channels,rx_expected_length);
#endif
#endif
#if C3_CIS_RE_I2S_PLAYBACK
    if(c3_bis_pcm_output_begin(selected_rate,rx_audio_channels)!=ESP_OK) {
        ESP_LOGE(TAG,"I2S playback setup refused");return false;
    }
#endif
    bool rx_clean_stop = run_dtm_rx_test();

    if (!rx_clean_stop) ESP_LOGE(TAG, "BIS session cannot be reused: cleanup unconfirmed");
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    unsigned burst_records=rx_loss_burst_count;
    ESP_LOGI(TAG,"SDU loss bursts records=%u overflow=%u",burst_records,rx_loss_burst_overflow);
    for(unsigned i=0;i<burst_records;++i) {
        ESP_LOGI(TAG,"SDU loss burst counter=%u count=%u before=%08" PRIx32
            " after=%08" PRIx32 " available=%u/%u",
            rx_loss_bursts[i].counter,rx_loss_bursts[i].count,
            rx_loss_bursts[i].before,rx_loss_bursts[i].after,
            rx_loss_bursts[i].before_valid,rx_loss_bursts[i].after_valid);
        vTaskDelay(1);
    }
    ESP_LOGI(TAG,"SDU loss map failures=%" PRIu32,rx_loss_map_bad);
    for(unsigned channel=0;channel<37;++channel)
        ESP_LOGI(TAG,"SDU first-channel=%u valid=%" PRIu32 " lost=%" PRIu32,
            channel,rx_loss_channel_valid[channel],rx_loss_channel_lost[channel]);
    ESP_LOGI(TAG, "LC3 RX decoded=%" PRIu32 " errors=%" PRIu32
             " pcm_bytes=%" PRIu32 " peak=%" PRIu32 " max_decode_us=%" PRIu32
             " free_stack=%u",
             rx_lc3_decoder.decoded_frames, rx_lc3_decoder.decode_errors,
             rx_lc3_pcm_bytes, rx_lc3_peak, rx_lc3_max_us,
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if (rx_audio_channels==2u) {
        ESP_LOGI(TAG,"LC3 stereo pairs distinct=%" PRIu32 " errors=%" PRIu32,
            rx_stereo_distinct,rx_stereo_pair_errors);
#if C3_CIS_RE_DUAL_BIS_BACKEND
        ESP_LOGI(TAG,"Stereo BIS poll count=%u ready=%u max_gap_us=%u max_drain_us=%u max_decode_us=%u"
            " first_reject_poll_age_us=%u first_reject_drain_us=%u first_reject_previous_decode_us=%u",
            rx_dual_poll_timing.polls,rx_dual_poll_timing.ready,rx_dual_poll_timing.max_gap_us,
            rx_dual_poll_timing.max_drain_us,rx_dual_poll_timing.max_decode_us,
            rx_dual_poll_timing.first_reject_poll_age_us,rx_dual_poll_timing.first_reject_drain_us,
            rx_dual_poll_timing.first_reject_previous_decode_us);
#endif
        ESP_LOGI(TAG,"Stereo BIS queue rejected phase=%" PRIu32 "/%" PRIu32
            " window=%" PRIu32 "/%" PRIu32 " slot=%" PRIu32 "/%" PRIu32,
            rx_dual_router.queue[0].phase_rejected,rx_dual_router.queue[1].phase_rejected,
            rx_dual_router.queue[0].window_rejected,rx_dual_router.queue[1].window_rejected,
            rx_dual_router.queue[0].slot_rejected,rx_dual_router.queue[1].slot_rejected);
        for (unsigned i=0;i<2u;++i) {
            const c3_bis_sdu_queue_t *queue=&rx_dual_router.queue[i];
            if (!queue->window_rejected) continue;
            const c3_bis_sdu_window_receipt_t *receipts[]={
                &queue->first_window_reject,&queue->worst_window_reject
            };
            for (unsigned j=0;j<2u;++j) {
                const c3_bis_sdu_window_receipt_t *r=receipts[j];
                ESP_LOGI(TAG,"Stereo BIS window bis=%u sample=%u offered=%u cursor=%u delta=%u copy=%u"
                    " anchor_hus=%" PRIu64 " cursor_hus=%" PRIu64 " now_hus=%" PRIu64,
                    i+1u,j,r->offered,r->cursor,(uint16_t)(r->offered-r->cursor),r->copy,
                    r->anchor_hus,r->cursor_hus,r->now_hus);
            }
        }
        ESP_LOGI(TAG,"LC3 stereo right decoded=%" PRIu32 " concealed=%" PRIu32 " errors=%" PRIu32,
            rx_lc3_stereo.channel[1].decoded_frames,rx_lc3_stereo.channel[1].concealed_frames,
            rx_lc3_stereo.channel[1].decode_errors);
    }
#if C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    int close_rc=0; /* No codec dependency in encoded-only builds. */
#else
#if C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY && !C3_CIS_RE_DUAL_BIS_BACKEND
#if C3_CIS_RE_RX_DUAL_BIS_DECODE_RIGHT
    if(rx_clean_stop && !rx_dual_worker_close()) {
        rx_clean_stop=false;
        ESP_LOGE(TAG,"BIS2 decoder retirement failed; retaining codec and refusing reuse");
    }
#endif
#endif
    esp_audio_err_t close_rc = rx_clean_stop ? c3_lc3_session_close(&rx_codec_session) :
        ESP_AUDIO_ERR_INVALID_PARAMETER;
#endif
    if (!rx_clean_stop) ESP_LOGE(TAG,"Decoder retained: radio cleanup unconfirmed");
    ESP_LOGI(TAG, "LC3 RX decoder close rc=%d", (int)close_rc);
    ESP_LOGI(TAG, "LC3 RX missing=%" PRIu32 " concealed=%" PRIu32
             " duplicates=%" PRIu32 " resync=%" PRIu32,
             rx_lc3_missing, rx_lc3_decoder.concealed_frames,
             rx_lc3_duplicates, rx_lc3_resync);
    ESP_LOGI(TAG, "SDU deadline delivery valid=%" PRIu32 " lost=%" PRIu32
             " late=%" PRIu32 " rejected=%" PRIu32 " duplicate=%" PRIu32
             " stale=%" PRIu32 " max_lateness_us=%" PRIu64,
             rx_sdu_stats.valid,rx_sdu_stats.lost,rx_sdu_stats.late,rx_sdu_stats.rejected,
             rx_sdu_stats.duplicate,rx_sdu_stats.stale,rx_sdu_stats.maximum_lateness_hus/2u);
    ESP_LOGI(TAG,"SDU late duplicates=%" PRIu32,rx_sdu_stats.late_duplicate);
    ESP_LOGI(TAG,"PCM estimated presentation late=%" PRIu32 " min_margin_us=%" PRId64,
        rx_presentation_late,rx_presentation_min_margin==INT64_MAX ? 0 : rx_presentation_min_margin/2);
    ESP_LOGI(TAG, "LC3 sequence stale=%" PRIu32 " long_gaps=%" PRIu32,
             rx_lc3_stale, rx_lc3_long_gaps);
    ESP_LOGI(TAG, "LC3 loss bursts len1..7/8plus=%" PRIu32 "/%" PRIu32 "/%" PRIu32
             "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32,
             rx_lc3_gap_bursts[0], rx_lc3_gap_bursts[1], rx_lc3_gap_bursts[2],
             rx_lc3_gap_bursts[3], rx_lc3_gap_bursts[4], rx_lc3_gap_bursts[5],
             rx_lc3_gap_bursts[6], rx_lc3_gap_bursts[7]);
    ESP_LOGI(TAG, "LC3 selected copies1/2/3=%" PRIu32 "/%" PRIu32 "/%" PRIu32
             " forced-first-miss recovered=%" PRIu32 " unexpected-first=%" PRIu32,
             rx_lc3_selected_sub[0], rx_lc3_selected_sub[1], rx_lc3_selected_sub[2],
             rx_lc3_forced_recovered, rx_lc3_forced_first_hits);
    ESP_LOGI(TAG, "LC3 timing samples=%" PRIu32 " bad=%" PRIu32
             " queue_mean_us=%" PRIu64 " queue_max_us=%" PRIu64
             " observed_anchor_hus=%" PRId64 "/%" PRId64
             " ready_max_us=%" PRIu64 " over10ms=%" PRIu32 " uncertainty_hus=%u",
             rx_timing_samples, rx_timing_bad,
             rx_timing_samples ? rx_queue_sum / rx_timing_samples / 2 : 0,
             rx_queue_max / 2, rx_observe_min, rx_observe_max,
             rx_ready_max / 2, rx_timing_late, rx_anchor_uncertainty);
#endif
#else
    if (planned) ESP_LOGI(TAG, "BIS handoff preparation complete; no radio activity inserted");
#endif
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if (CONFIG_C3_CIS_RE_BIS_LC3_RX_TEST || C3_CIS_RE_NATIVE_PAYLOAD_ONLY)
    return rx_clean_stop && close_rc == 0;
#else
    return rx_clean_stop;
#endif
#else
    return false;
#endif

}
#endif

#if CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST && !C3_CIS_RE_LEAN_BUILD
static void receiver_application_lifecycle(const c3_bis_receiver_status_t *status,void *context)
{
    (void)context;
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    c3_native_iso_probe_lifecycle(status);
#endif
    ESP_LOGI(TAG,"Application lifecycle state=%u valid=%" PRIu32 " missing=%" PRIu32,
        (unsigned)status->state,status->valid_frames,status->missing_frames);
}
#if C3_CIS_RE_NATIVE_BACKEND
#endif
static bool receiver_backend_prepare(uint32_t session,void *context)
{
    (void)context;
#if C3_SAMPLE_BAP_FRONTEND
    if(!c3_bap_receiver_prepare(C3_CIS_RE_DUAL_BIS_BACKEND?2u:1u,
        C3_CIS_RE_DUAL_BIS_BACKEND?6u:(1u<<C3_SAMPLE_BIS_INDEX),1000u))return false;
#endif
    rx_app_sink=(c3_bis_frame_sink_t){0};
#if C3_CIS_RE_APP_STOP_FRAMES > 0
    rx_app_stop_sent=false;
#endif
#if C3_CIS_RE_NATIVE_BACKEND
    receiver_native_big=NULL;
#if !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    receiver_native_path_error=ESP_OK;
#endif
    receiver_native_valid=receiver_native_missing=receiver_native_errors=0;
    receiver_native_connections=receiver_native_disconnections=0;
#if !C3_BIS_COMPONENT_OWNER
    const c3_native_session_start_t startup={
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        .client=&receiver_native_client,
#else
        .info=&receiver_native_application.info,
#endif
        .acquisition=&periodic_acquisition,
        .observers=&periodic_observers,.observation=&periodic_observation,
        .tick=periodic_metrics,.own_addr_type=own_addr_type,
        .duplicates=CONFIG_C3_CIS_RE_PERIODIC_SCAN_DUP_FILTER,.host_wait_ms=3000u,
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        .after_attach=c3_native_iso_probe_begin,
#endif
    };
    c3_native_session_stage_t stage=C3_NATIVE_SESSION_ATTACH;int discovery_status=0;
    bool receiver_native_ready=c3_native_receiver_discovery_begin(&startup,
        C3_CIS_RE_RX_SESSIONS==0,acquisition_acl_idle,NULL,&receiver_discovery,
        &stage,&discovery_status)==ESP_OK;
    if(!receiver_native_ready)
        ESP_LOGE(TAG,"Native session startup refused stage=%u discovery_rc=%d",(unsigned)stage,discovery_status);
#endif
#endif
#if C3_SAMPLE_STREAM_ADAPTER
    if(!rx_progress_start())return false;
#endif
    rx_session_number=session;
    ESP_LOGI(TAG,"BIS session begin=%" PRIu32,session);
#if C3_CIS_RE_NATIVE_BACKEND && !C3_BIS_COMPONENT_OWNER
    return receiver_native_ready;
#else
    return true;
#endif
}
#if C3_SAMPLE_STREAM_ADAPTER
static int64_t receiver_stream_next_progress_us, receiver_stream_last_poll_us;
static uint32_t receiver_stream_poll_count, receiver_stream_max_gap_us;

static void receiver_stream_decode(const c3_bis_receiver_frame_t *frames,uint8_t channels)
{
#if C3_CIS_RE_DUAL_BIS_BACKEND
    if(channels==2u)rx_decode_pair(frames);
    else
#endif
    if(channels==1u)rx_decode_frame(frames);
#if C3_SAMPLE_DECODE_WORKER
    atomic_store_explicit(&rx_worker_progress.decoded,rx_lc3_decoder.decoded_frames,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.missing,rx_lc3_missing,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.errors,rx_lc3_decoder.decode_errors,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.peak,rx_lc3_peak,memory_order_relaxed);
#if C3_CIS_RE_DUAL_BIS_BACKEND
    atomic_store_explicit(&rx_worker_progress.pair_errors,rx_dual_decode_errors,memory_order_relaxed);
#endif
#endif
}
static esp_err_t receiver_stream_output(const c3_bis_profile_t *profile,uint8_t channels,void *context)
{
    (void)context;
    rx_session_task_reset();
    rx_expected_length=profile->sdu_bytes;
    rx_stream_timing=profile->timing;
    rx_audio_channels=channels==2u?2u:profile->channels;
    rx_stereo_distinct=rx_stereo_pair_errors=0;
#if C3_CIS_RE_DUAL_BIS_BACKEND
    rx_dual_decode_errors=0;
#endif
    memcpy(rx_loss_channel_map,receiver_stream.info.channel_map,sizeof(rx_loss_channel_map));
    rx_loss_aa=receiver_stream.plan.access_address;
    if(!c3_bis_frame_sink_init(&rx_app_sink,rx_expected_length,NULL,NULL))return ESP_ERR_INVALID_STATE;
    if(c3_lc3_session_open(&rx_codec_session,profile->sample_rate_hz,rx_audio_channels,
        channels==2u?2u*rx_expected_length:rx_expected_length)!=ESP_AUDIO_ERR_OK)return ESP_FAIL;
#if C3_CIS_RE_I2S_PLAYBACK
    if(c3_bis_pcm_output_begin(profile->sample_rate_hz,rx_audio_channels)!=ESP_OK)return ESP_FAIL;
#endif
#if C3_SAMPLE_DECODE_WORKER
    atomic_store_explicit(&rx_worker_progress.decoded,0,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.missing,0,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.errors,0,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.peak,0,memory_order_relaxed);
    atomic_store_explicit(&rx_worker_progress.pair_errors,0,memory_order_relaxed);
    if(!sample_decode_begin(receiver_stream_decode))return ESP_ERR_INVALID_STATE;
#endif
    /* From partial RX open onward, keep automatic advertising suppressed. */
    dtm_test_active=true;
    receiver_stream_next_progress_us=esp_timer_get_time()+2000000;
    receiver_stream_last_poll_us=0;
    receiver_stream_poll_count=receiver_stream_max_gap_us=0;
    return ESP_OK;
}
#if C3_SAMPLE_DECODE_WORKER
static bool receiver_stream_can_deliver(void *context)
{
    (void)context;
    return receiver_stream.encoded.channels!=2u || sample_decode_can_accept();
}
#endif
static void receiver_stream_frames(const c3_bis_receiver_frame_t *frames,uint8_t channels,void *context)
{
    (void)context;
#if C3_CIS_RE_DUAL_BIS_BACKEND
    if(channels==2u) {
        /* Pair dispatch already happened; update application diagnostics only. */
        rx_application_frame(&frames[0],NULL);rx_application_frame(&frames[1],NULL);
    } else
#endif
    if(channels==1u)++rx_sdu_consumed;
    else {(void)c3_bis_receiver_request_retire();return;}
#if C3_SAMPLE_DECODE_WORKER
    if(!sample_decode_offer(frames,channels))(void)c3_bis_receiver_request_retire();
#else
    receiver_stream_decode(frames,channels);
#endif
}
static void receiver_stream_poll(void *context)
{
    (void)context;
    int64_t now=esp_timer_get_time();
    if(receiver_stream_last_poll_us) {
        uint32_t gap=(uint32_t)(now-receiver_stream_last_poll_us);
        if(gap>receiver_stream_max_gap_us)receiver_stream_max_gap_us=gap;
    }
    receiver_stream_last_poll_us=now;
    ++receiver_stream_poll_count;
    if(now>=receiver_stream_next_progress_us) {
        receiver_stream_next_progress_us=now+2000000;
        rx_progress_publish();
    }
}
static void receiver_stream_control(const c3_bis_packet_result_t *packet,uint16_t counter,void *context)
{ (void)context;rx_observe_control(packet,counter); }
static bool receiver_stream_finish(bool radio_clean,void *context)
{
    (void)context;
    if(!radio_clean)return false;
    ESP_LOGI(TAG,"Stream receiver polls=%" PRIu32 " max_gap_us=%" PRIu32 " backpressure=%" PRIu32,
        receiver_stream_poll_count,receiver_stream_max_gap_us,receiver_stream.delivery_backpressure);
#if C3_CIS_RE_DUAL_BIS_BACKEND
    ESP_LOGI(TAG,"Stream stereo valid=%" PRIu32 "/%" PRIu32 " lost=%" PRIu32 "/%" PRIu32
        " window=%" PRIu32 "/%" PRIu32,
        rx_dual_router.valid[0],rx_dual_router.valid[1],
        rx_dual_router.lost[0],rx_dual_router.lost[1],
        rx_dual_router.queue[0].window_rejected,rx_dual_router.queue[1].window_rejected);
#endif
#if C3_SAMPLE_DECODE_WORKER
    if(!sample_decode_finish())return false;
#endif
#if C3_CIS_RE_I2S_PLAYBACK
    if(c3_bis_pcm_output_end()!=ESP_OK)return false;
#endif
    rx_progress_publish();
    return c3_lc3_session_close(&rx_codec_session)==ESP_AUDIO_ERR_OK;
}

#endif
static bool receiver_backend_run(void *context)
{
    (void)context;
    return run_bis_handoff_test();
}
static bool receiver_backend_complete(uint32_t session,bool clean,void *context)
{
    (void)context;
#if C3_BIS_COMPONENT_OWNER
#if !C3_SAMPLE_BAP_FRONTEND
    ESP_LOGI(TAG,"native application callbacks valid=%u missing=%u errors=%u connected=%u disconnected=%u",
        receiver_native_valid,receiver_native_missing,receiver_native_errors,
        receiver_native_connections,receiver_native_disconnections);
#endif
    if(receiver_native_owner.startup_rc!=ESP_OK)
        ESP_LOGE(TAG,"Native startup refused rc=%d stage=%u discovery_rc=%d",
            receiver_native_owner.startup_rc,(unsigned)receiver_native_owner.startup_stage,
            receiver_native_owner.discovery_status);
    if(receiver_native_owner.retire_rc!=ESP_OK || receiver_native_owner.path_rc!=ESP_OK || receiver_native_errors) {
        clean=false;
        ESP_LOGE(TAG,"Native completion failed retire=%d path=%d; service stopped",
            receiver_native_owner.retire_rc,receiver_native_owner.path_rc);
    }
#if C3_SAMPLE_BAP_FRONTEND
    clean=c3_bap_receiver_complete(clean);
    ESP_LOGI(TAG,"BAP frontend completion clean=%u",(unsigned)clean);
#endif
#elif C3_CIS_RE_NATIVE_BACKEND
    if (clean) {
        uint8_t reason=rx_terminate_received ? rx_termination.reason : (rx_silence_timeout ? 0x08u : 0x1fu);
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        esp_err_t path_error=receiver_native_client.last_path_error;
        esp_err_t receipt=c3_native_receiver_client_retire(&receiver_native_client,clean,reason);
#else
        esp_err_t path_error=receiver_native_path_error;
        esp_err_t receipt=path_error==ESP_OK ? c3_native_receiver_retire(clean,reason) : path_error;
#endif
        bool observer_clean=true;
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
        observer_clean=c3_native_iso_probe_end(receipt);
#else
        ESP_LOGI(TAG,"native application callbacks valid=%u missing=%u errors=%u connected=%u disconnected=%u",
            receiver_native_valid,receiver_native_missing,receiver_native_errors,
            receiver_native_connections,receiver_native_disconnections);
#endif
        if (receipt!=ESP_OK || !observer_clean || receiver_native_errors || path_error!=ESP_OK) {
            clean=false;
            ESP_LOGE(TAG,"Native attachment retirement failed; ownership retained");
        }
    } else ESP_LOGE(TAG,"Native channel retained: cleanup unconfirmed");
#endif
#if C3_SAMPLE_STREAM_ADAPTER
    ESP_LOGI(TAG,"Player stream receipt rc=%d stage=%u radio=%u clean=%u SDUs=%" PRIu32,
        receiver_native_owner.stream_rc,(unsigned)receiver_stream.stage,
        (unsigned)receiver_stream.run.radio.stage,receiver_stream.clean,receiver_stream.delivered_sdus);
    if(clean) {
        rx_sdu_stats=receiver_stream.sdu_stats;
        /* Native owner completion confirmed detach before advertising resumes. */
        dtm_test_active=false;start_advertising();
    }
#endif
    ESP_LOGI(TAG,"Application frames valid=%" PRIu32 " missing=%" PRIu32,
        rx_app_sink.valid,rx_app_sink.missing);
    ESP_LOGI(TAG,"Application frame sink rejected=%" PRIu32,rx_app_sink.rejected);
    ESP_LOGI(TAG,"BIS session end=%" PRIu32 " clean=%u",session,(unsigned)clean);
    return clean;
}
#if !C3_BIS_COMPONENT_OWNER
static void receiver_backend_disable(void *context)
{
    (void)context;
    (void)c3_bis_acquisition_disable(&periodic_acquisition);
}
#if !C3_CIS_RE_NATIVE_BACKEND
static bool receiver_restart_scan(void *context)
{
    (void)context;
    if(!c3_bis_acquisition_prepare_rescan(&periodic_acquisition)) return false;
    start_periodic_sync_probe();
    return ble_gap_disc_active();
}
#endif
#if C3_CIS_RE_RX_SESSIONS == 0 && !C3_CIS_RE_APP_CANCEL_PENDING && !C3_CIS_RE_APP_CANCEL_ACQUISITION
static bool receiver_wait_application_start(void *context)
{
    (void)context;
    ESP_LOGI(TAG,"Receiver idle; waiting for application start");
    for (;;) {
        c3_bis_receiver_status_t status;
        c3_bis_receiver_get_status(&status);
        if (status.state==C3_BIS_RECEIVER_START_PENDING) return true;
        if (status.state!=C3_BIS_RECEIVER_IDLE) return false;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
#endif
static bool receiver_backend_rearm(void *context)
{
#if C3_CIS_RE_NATIVE_BACKEND
    (void)context;
    return c3_native_receiver_session_rearm(&periodic_acquisition,0,
        connection_handle==BLE_HS_CONN_HANDLE_NONE);
#else
    return c3_bis_acquisition_rearm_advertising_owned(&periodic_acquisition,0,
        connection_handle==BLE_HS_CONN_HANDLE_NONE,receiver_restart_scan,context);
#endif
 }
#endif /* legacy lifecycle hooks */

#endif

#if CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST && !C3_CIS_RE_LEAN_BUILD
static bool receiver_application_initialize(void *context)
{
    (void)context;
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    if (!c3_native_iso_probe_test()) {
        ESP_LOGE(TAG,"Native contract probe FAILED; holding app task in safe idle");
        while (1) vTaskDelay(pdMS_TO_TICKS(1000u));
    }
#endif
#if C3_CIS_RE_NATIVE_BACKEND
#if C3_CIS_RE_NATIVE_CONTRACT_PROBE
    esp_ble_iso_init_info_t native_info;
    esp_ble_iso_chan_ops_t native_ops;
    if(!c3_native_iso_probe_callbacks(&native_info,&native_ops)) return false;
    if(c3_native_receiver_client_init(&receiver_native_client,native_info.gap_cb,&native_ops,0)!=ESP_OK ||
       !c3_native_iso_probe_observe_application(&receiver_native_application)) {
        ESP_LOGE(TAG,"Diagnostic native initialization refused");return false;
    }
    if(esp_ble_iso_common_init(&receiver_native_application.info)!=ESP_OK) {
        ESP_LOGE(TAG,"Native common GAP initialization refused");return false;
    }
#else
#if C3_SAMPLE_BAP_FRONTEND
    receiver_native_application.info=(esp_ble_iso_init_info_t){.gap_cb=c3_bap_receiver_gap};
    if(esp_ble_iso_common_init(&receiver_native_application.info)!=ESP_OK)return false;
#else
    if(native_bis_app_init(&receiver_native_application)!=ESP_OK) {
        ESP_LOGE(TAG,"Official-header application initialization refused");return false;
    }
#endif
#endif
    ESP_LOGI(TAG,"Application-owned native receiver initialized; common GAP persistent");
#endif
#if C3_CIS_RE_I2S_PLAYBACK
    vTaskPrioritySet(NULL,5);
#if C3_SAMPLE_DECODE_WORKER
    ESP_LOGI(TAG,"Playback priorities owner=5 decode=%u I2S=6 SDU=7",SAMPLE_DECODE_TASK_PRIORITY);
#else
    ESP_LOGI(TAG,"Playback priorities owner/decode=5 I2S=6 SDU=7; BLE controller unchanged");
#endif
#endif
#if C3_CIS_RE_APP_RESTART_PROBE
    extern void c3_bis_application_restart_probe_start(void);
    c3_bis_application_restart_probe_start();
#endif
    return true;
}
#if C3_BIS_COMPONENT_OWNER
static esp_err_t receiver_application_path_status(void *context)
{
    (void)context;
#if C3_SAMPLE_BAP_FRONTEND
    return c3_bap_receiver_error();
#else
    return receiver_native_path_error;
#endif
}
static uint8_t receiver_application_reason(void *context)
{
    (void)context;
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    if(rx_terminate_received)return rx_termination.reason;
#endif
    return rx_silence_timeout?0x08u:0x1fu;
}
#endif
static bool receiver_service_entry(void *context)
{
#if C3_BIS_COMPONENT_OWNER
    const c3_native_owner_config_t config={
        .startup={.info=&receiver_native_application.info,.acquisition=&periodic_acquisition,
            .observers=&periodic_observers,.observation=&periodic_observation,.tick=periodic_metrics,
            .own_addr_type=own_addr_type,.duplicates=CONFIG_C3_CIS_RE_PERIODIC_SCAN_DUP_FILTER,.host_wait_ms=3000u},
        .recover_lost_sync=C3_CIS_RE_RX_SESSIONS==0,.advertising_instance=0,
        .acl_idle=acquisition_acl_idle,.initialize=receiver_application_initialize,
        .prepare=receiver_backend_prepare,.run=C3_SAMPLE_STREAM_ADAPTER?NULL:receiver_backend_run,
#if C3_SAMPLE_STREAM_ADAPTER
        .stream=&receiver_stream,.stream_config={.big=&receiver_native_big,
#if C3_SAMPLE_BAP_FRONTEND
            .acquire=c3_bap_receiver_acquire,
#endif
            .selection_timeout_ms=C3_CIS_RE_RX_SESSIONS==0?0u:10000u,.lead_hus=40000,
            .run_seconds=C3_CIS_RE_RX_RUN_SECONDS,.drain_period_ms=1,
            .delivery_budget=1u, /* Return to packet draining between frame offers. */
#if C3_CIS_RE_DUAL_BIS_BACKEND
            .dual_storage=&rx_dual_router,
#endif
            .prepare_output=receiver_stream_output,.finish_output=receiver_stream_finish,
#if C3_SAMPLE_DECODE_WORKER
            .can_deliver=receiver_stream_can_deliver,
#endif
            .frames=receiver_stream_frames,.poll=receiver_stream_poll,.control=receiver_stream_control},
#endif
        .complete=receiver_backend_complete,.path_status=receiver_application_path_status,
        .reason=C3_SAMPLE_STREAM_ADAPTER?NULL:receiver_application_reason,
        .frame=rx_application_frame,.lifecycle=receiver_application_lifecycle,.context=context,
#if C3_CIS_RE_RX_SESSIONS == 0 && !C3_CIS_RE_APP_CANCEL_PENDING && !C3_CIS_RE_APP_CANCEL_ACQUISITION
        .mode=C3_BIS_OWNER_CONTROLLED,.max_sessions=0,
#elif C3_CIS_RE_APP_STOP_FRAMES > 0 && !C3_CIS_RE_APP_CANCEL_PENDING && !C3_CIS_RE_APP_CANCEL_ACQUISITION
        .mode=C3_BIS_OWNER_UNTIL_STOP,.max_sessions=C3_CIS_RE_RX_SESSIONS,
#else
        .mode=C3_BIS_OWNER_AUTOMATIC,.max_sessions=C3_CIS_RE_RX_SESSIONS,
#endif
    };
    c3_bis_receiver_start_stage_t stage;
    bool clean=c3_native_receiver_owner_start(&receiver_native_owner,&config,&stage);
#else
    const c3_bis_receiver_owner_ops_t ops={
        .prepare=receiver_backend_prepare,.run=receiver_backend_run,
        .rearm=receiver_backend_rearm,.complete=receiver_backend_complete,
        .disable=receiver_backend_disable,
    };
    const c3_bis_receiver_start_t start={.ops=&ops,.frame=rx_application_frame,
        .lifecycle=receiver_application_lifecycle,.context=context,
        .initialize=receiver_application_initialize,
#if C3_CIS_RE_RX_SESSIONS == 0 && !C3_CIS_RE_APP_CANCEL_PENDING && !C3_CIS_RE_APP_CANCEL_ACQUISITION
        .mode=C3_BIS_OWNER_CONTROLLED,.max_sessions=0,.wait_start=receiver_wait_application_start,
#elif C3_CIS_RE_APP_STOP_FRAMES > 0 && !C3_CIS_RE_APP_CANCEL_PENDING && !C3_CIS_RE_APP_CANCEL_ACQUISITION
        .mode=C3_BIS_OWNER_UNTIL_STOP,.max_sessions=C3_CIS_RE_RX_SESSIONS,
#else
        .mode=C3_BIS_OWNER_AUTOMATIC,.max_sessions=C3_CIS_RE_RX_SESSIONS,
#endif
    };
    c3_bis_receiver_start_stage_t stage;
    bool clean=c3_bis_receiver_start(&start,&stage);
#endif
    if(!clean) ESP_LOGE(TAG,"Receiver service stopped stage=%u; ownership retained",(unsigned)stage);
    return clean;
}

#endif

#if C3_SAMPLE_SCHED_STARTUP_TIMERS && !CONFIG_BT_CTRL_MODEM_SLEEP
static bool sample_scheduler_startup(void)
{
    static portMUX_TYPE startup_timer_mux = portMUX_INITIALIZER_UNLOCKED;
    c3_sched_timer_readback_t hus = {0};
    c3_sched_alarm_readback_t hs = {0};
    portENTER_CRITICAL(&startup_timer_mux);
    uint32_t matrix_status_before = *(volatile const uint32_t *)INTERRUPT_CORE0_INTR_STATUS_0_REG;
    uint32_t irq_before = c3_sched_startup_ble_irq_status();
    bool hus_ok = c3_sched_timer_native_readback(NULL, &hus);
    bool hs_ok = c3_sched_alarm_native_readback(NULL, &hs);
    uint8_t program_indices[3] = {0};
    bool program_ok = c3_sched_program_indices_capture(program_indices);
    _Alignas(4) uint16_t controls[16] = {0};
    bool controls_ok = c3_sched_startup_program_controls(controls);
    uint32_t roots[9] = {0};
    bool roots_ok = c3_sched_startup_roots(roots);
    c3_sched_startup_image_t startup_image;
    bool image_ok = c3_sched_startup_image_capture(&startup_image);
    bool image_verified = image_ok && c3_sched_startup_image_verify(
        NULL, startup_image.arbiter, &startup_image.auxiliary);
    c3_sched_clock_routes_t clock_routes = {0};
    bool clock_routes_ok = c3_sched_startup_clock_routes(&clock_routes);
    uint32_t irq_after = c3_sched_startup_ble_irq_status();
    uint32_t matrix_status_after = *(volatile const uint32_t *)INTERRUPT_CORE0_INTR_STATUS_0_REG;
    portEXIT_CRITICAL(&startup_timer_mux);
    ESP_LOGI(TAG, "Scheduler startup interrupt matrix status0 before=%08lx after=%08lx",
             (unsigned long)matrix_status_before, (unsigned long)matrix_status_after);
    const uint32_t bt_sources = (1u << ETS_BT_MAC_INTR_SOURCE) |
        (1u << ETS_BT_BB_INTR_SOURCE) | (1u << ETS_BT_BB_NMI_SOURCE) |
        (1u << ETS_RWBT_INTR_SOURCE) | (1u << ETS_RWBT_NMI_SOURCE) |
        (1u << ETS_RWBLE_INTR_SOURCE) | (1u << ETS_RWBLE_NMI_SOURCE);
    bool roots_empty = roots_ok;
    for (unsigned i = 0; i < sizeof roots / sizeof roots[0]; ++i) {
        roots_empty = roots_empty && roots[i] == 0;
    }
    bool controls_match_init = controls_ok;
    for (unsigned i = 0; i < sizeof controls / sizeof controls[0]; ++i) {
        controls_match_init = controls_match_init && controls[i] == 0x0018;
    }
    bool hs_disabled = hs_ok && c3_sched_alarm_readback_matches(&hs, UINT32_MAX);
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};
    bool hus_disabled = hus_ok && c3_sched_timer_readback_matches(&hus, disabled);
    bool irqs_clear = (irq_before | irq_after) == 0 &&
        ((matrix_status_before | matrix_status_after) & bt_sources) == 0;
    bool queue_empty = program_ok && program_indices[2] == 0 &&
        program_indices[0] == program_indices[1];
    bool snapshot_idle = roots_empty && controls_match_init && hs_disabled &&
        hus_disabled && irqs_clear && queue_empty;
    ESP_LOGI(TAG, "Scheduler startup idle snapshot=%d roots=%d controls=%d HS=%d HUS=%d IRQ=%d queue=%d",
             snapshot_idle, roots_empty, controls_match_init, hs_disabled,
             hus_disabled, irqs_clear, queue_empty);
    ESP_LOGI(TAG, "Scheduler startup matrix BT=%08lx/%08lx UART0=%d/%d",
             (unsigned long)(matrix_status_before & bt_sources),
             (unsigned long)(matrix_status_after & bt_sources),
             (int)((matrix_status_before >> ETS_UART0_INTR_SOURCE) & 1u),
             (int)((matrix_status_after >> ETS_UART0_INTR_SOURCE) & 1u));
    ESP_LOGI(TAG, "Scheduler startup clock routes valid=%d getter=%08lx disable=%08lx restore=%08lx",
             clock_routes_ok, (unsigned long)clock_routes.getter,
             (unsigned long)clock_routes.disable, (unsigned long)clock_routes.restore);
    ESP_LOGI(TAG, "Scheduler startup publication image valid=%d verified=%d", image_ok, image_verified);
    if (image_ok) {
        ESP_LOGI(TAG, "Scheduler startup auxiliary msb=%u conflict=%08lx",
                 startup_image.auxiliary.msb, (unsigned long)startup_image.auxiliary.conflict);
        ESP_LOG_BUFFER_HEX_LEVEL(TAG, startup_image.auxiliary.slice,
                                 sizeof startup_image.auxiliary.slice, ESP_LOG_INFO);
        ESP_LOG_BUFFER_HEX_LEVEL(TAG, startup_image.auxiliary.params,
                                 sizeof startup_image.auxiliary.params, ESP_LOG_INFO);
    }
    ESP_LOGI(TAG, "Scheduler startup roots valid=%d", roots_ok);
    if (roots_ok) {
        ESP_LOG_BUFFER_HEX_LEVEL(TAG, roots, sizeof roots, ESP_LOG_INFO);
    }
    ESP_LOGI(TAG, "Scheduler startup programmer hardware valid=%d", controls_ok);
    if (controls_ok) {
        for (unsigned i = 0; i < 16; i += 4) {
            ESP_LOGI(TAG, "Programmer controls %u: %04x %04x %04x %04x",
                     i, controls[i], controls[i+1], controls[i+2], controls[i+3]);
        }
    }
    ESP_LOGI(TAG, "Scheduler startup BLE IRQ before=%08lx after=%08lx",
             (unsigned long)irq_before, (unsigned long)irq_after);
    ESP_LOGI(TAG, "Scheduler startup programmer valid=%d indices=%u/%u count=%u",
             program_ok, program_indices[0], program_indices[1], program_indices[2]);
    ESP_LOGI(TAG, "Scheduler startup timers HS valid=%d control=%08lx mirror=%08lx compare=%08lx",
             hs_ok, (unsigned long)hs.control, (unsigned long)hs.sleep_coarse,
             (unsigned long)hs.coarse);
    ESP_LOGI(TAG, "Scheduler startup timers HUS valid=%d control=%08lx mirror=%08lx compare=%08lx fine=%lu",
             hus_ok, (unsigned long)hus.control, (unsigned long)hus.sleep_coarse,
             (unsigned long)hus.coarse, (unsigned long)hus.fine_raw);
    return snapshot_idle && image_verified && clock_routes_ok;
}
#endif

void
app_main(void)
{
    ESP_LOGI(TAG, "reset reason=%d", (int)esp_reset_reason());
#if C3_CIS_RE_ISO_SCHED_PROBE
    if(!c3_iso_scheduler_probe_start())return;
#endif
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
    if (!c3_bis_acquisition_init(&periodic_acquisition)) {
        ESP_LOGE(TAG,"Acquisition storage initialization refused");return;
    }
#endif
#if C3_CIS_RE_FIRST_BROADCAST
    if(!c3_bis_receiver_select_first()) {
        ESP_LOGE(TAG,"First-broadcast selection refused");return;
    }
    ESP_LOGI(TAG,"Selecting first periodic broadcast; transport admission still required");
#elif C3_CIS_RE_BROADCAST_ID >= 0
    c3_broadcast_source_t default_source;
    bool filter=C3_CIS_RE_BROADCAST_ADDRESS[0]!='\0';
    if ((filter && !c3_broadcast_source_parse(C3_CIS_RE_BROADCAST_ADDRESS,
            C3_CIS_RE_BROADCAST_ADDRESS_TYPE,C3_CIS_RE_BROADCAST_SID,&default_source)) ||
        !c3_bis_receiver_select(C3_CIS_RE_BROADCAST_ID,filter ? &default_source : NULL)) {
        ESP_LOGE(TAG,"Default broadcast selection invalid");return;
    }
#endif

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

#if C3_SAMPLE_BLE_CONSOLE
    ble_console_init(console_status_cb);
#endif
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_ACL_STREAM_SECONDS == 0
    if (esp_reset_reason() == ESP_RST_SW && s_recovery_rtc.magic == C3_RECOVERY_RTC_MAGIC) {
        ESP_LOGW(TAG, "recovered restart=#%" PRIu32 " reason=%" PRIu32 " clean=%" PRIu32
                 " prev_frames=%" PRIu32 " prev_rx_ev=%" PRIu32 " noop=%08" PRIx32 " rx=%08" PRIx32,
                 s_recovery_rtc.restarts, s_recovery_rtc.reason, s_recovery_rtc.clean,
                 s_recovery_rtc.frames, s_recovery_rtc.rx_ev,
                 s_recovery_rtc.noop_flags, s_recovery_rtc.rx_flags);
    } else {
        memset(&s_recovery_rtc, 0, sizeof(s_recovery_rtc));
        s_recovery_rtc.magic = C3_RECOVERY_RTC_MAGIC;
    }
#endif

#if CONFIG_C3_CIS_RE_LC3_SMOKE_TEST && !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    run_lc3_decoder_smoke_test();
    extern void c3_lc3_stereo_probe_run(void);
    c3_lc3_stereo_probe_run();
#endif

    ESP_ERROR_CHECK(nimble_port_init());
#if C3_SAMPLE_SCHED_NO_RADIO
    static c3_sched_route_capture_t first_routes, last_routes;
    bool first_capture = c3_sched_route_table_capture(&first_routes);
    bool initial_idle = sample_scheduler_startup();
    vTaskDelay(pdMS_TO_TICKS(500));
    bool delayed_idle = sample_scheduler_startup();
    bool routes_stable = first_capture && c3_sched_route_table_capture(&last_routes) &&
        first_routes.ip_table == last_routes.ip_table &&
        memcmp(first_routes.image.words, last_routes.image.words,
               sizeof first_routes.image.words) == 0;
    uint32_t vhci = __atomic_load_n(&startup_vhci_sends, __ATOMIC_RELAXED);
    ESP_LOGI(TAG, "Scheduler no-radio baseline initial=%d delayed=%d routes_stable=%d vhci=%lu",
             initial_idle, delayed_idle, routes_stable, (unsigned long)vhci);
    return;
#elif C3_SAMPLE_SCHED_STARTUP_TIMERS && !CONFIG_BT_CTRL_MODEM_SLEEP
    (void)sample_scheduler_startup();
#endif

#if C3_SAMPLE_SCHED_STARTUP_CAPTURE
    static c3_sched_route_capture_t startup_routes;
    static c3_sched_entry_catalog_t startup_catalog;
    bool captured = c3_sched_route_table_capture(&startup_routes);
    bool decoded = captured && c3_sched_entry_catalog_decode(
        startup_routes.image.words, C3_SCHED_ROUTE_IMAGE_WORDS, &startup_catalog);
    ESP_LOGI(TAG, "Scheduler startup capture table=%08lx captured=%d catalog=%d insert6b0=%08lx hook860=%08lx",
             (unsigned long)startup_routes.ip_table, captured, decoded,
             (unsigned long)(captured ? startup_routes.image.words[0x6b0u / 4u] : 0),
             (unsigned long)(captured ? startup_routes.image.words[0x860u / 4u] : 0));
    /* Probe only the pinned ROM address previously observed on ECO3+. */
    if (decoded && startup_routes.image.words[0x860u / 4u] == 0x40001ce0u) {
        const volatile uint8_t *hook = (const volatile uint8_t *)0x40001ce0u;
        uint8_t bytes[4];
        bool stable = true;
        for (unsigned i = 0; i < sizeof bytes; ++i) {
            bytes[i] = hook[i];
        }
        for (unsigned i = 0; i < sizeof bytes; ++i) {
            stable = stable && bytes[i] == hook[i];
        }
        ESP_LOGI(TAG, "Scheduler hook860 bytes=%02x %02x %02x %02x stable=%d",
                 bytes[0], bytes[1], bytes[2], bytes[3], stable);
    }

#endif

#if C3_CIS_RE_SDU_LIFECYCLE_PROBE
    extern bool c3_bis_sdu_lifecycle_probe(void);
    if(!c3_bis_sdu_lifecycle_probe()) {
        ESP_LOGE(TAG,"SDU lifecycle check failed; radio experiment skipped");
        return;
    }
#endif
#if CONFIG_C3_CIS_RE_TASK_HANDOFF_PROBE
    c3_task_handoff_probe_start();
#endif
    ESP_ERROR_CHECK(ble_gatts_count_cfg(test_gatt_services));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(test_gatt_services));
#if C3_SAMPLE_BLE_CONSOLE
    ESP_ERROR_CHECK(ble_gatts_count_cfg(ble_console_gatt_svcs));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(ble_console_gatt_svcs));
#endif
    c3_bt_probe_start();
#if CONFIG_C3_CIS_RE_ACL_TRACE
    c3_acl_trace_task_start();
#endif
#if CONFIG_C3_CIS_RE_LLCP_WRAP
    c3_llcp_trace_task_start();
#endif
    ble_hs_cfg.sync_cb = on_sync;
#if C3_SAMPLE_SCHED_STARTUP_TIMERS
    ESP_LOGI(TAG, "Scheduler VHCI submissions before host start=%lu",
             (unsigned long)__atomic_load_n(&startup_vhci_sends, __ATOMIC_RELAXED));
#endif
    nimble_port_freertos_init(host_task);
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    xTaskCreateStatic(controller_source_task,"c3_src",sizeof(controller_source_stack),NULL,
        tskIDLE_PRIORITY+2,controller_source_stack,&controller_source_tcb);
#endif
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    xTaskCreateStatic(single_bis_task,"c3_single",sizeof(single_stack),NULL,
        tskIDLE_PRIORITY+(C3_CIS_RE_ACL_BIS_AUDIO_PROBE?8:2),single_stack,&single_tcb);
#endif
#if CONFIG_C3_CIS_RE_DTM_RX_TEST && !CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST && !C3_CIS_RE_LEAN_BUILD
    run_dtm_rx_test();
#endif
#if CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST && !C3_CIS_RE_ACL_IDENTITY_PROBE && !C3_CIS_RE_LEAN_BUILD
#if C3_CIS_RE_NATIVE_BACKEND && !C3_CIS_RE_NATIVE_CONTRACT_PROBE
    if(!c3_bis_owner_task_start(receiver_service_entry,NULL,tskIDLE_PRIORITY+1))
        ESP_LOGE(TAG,"Static receiver owner launch refused");
    else ESP_LOGI(TAG,"Static receiver owner launched; stack_bytes=4096");
#else
    (void)receiver_service_entry(NULL);
#endif
#endif
}
