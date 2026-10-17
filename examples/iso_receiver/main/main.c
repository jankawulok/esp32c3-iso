#include "esp_ble_iso_common_api.h"
#include "c3_native_receiver_owner.h"
#include "c3_native_receiver_stream.h"
#include "c3_native_receiver_stats.h"
#include "c3_dtm_probe.h"
#include "c3_bis_owner_task.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/util/util.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <inttypes.h>
#if C3_ISO_RECEIVER_BAP_STREAMS
#include "bap_frontend.h"
#endif
static c3_bis_acquisition_t acquisition;
static c3_native_receiver_owner_t owner;
static c3_native_receiver_stream_t stream;
static esp_ble_iso_big_t *big;
#if !C3_ISO_RECEIVER_BAP_STREAMS
static esp_ble_iso_chan_t channels[C3_ISO_RECEIVER_CHANNELS];
#endif
static esp_ble_iso_chan_t *channel_at(unsigned i)
{
#if C3_ISO_RECEIVER_BAP_STREAMS
    return example_bap_channel(i);
#else
    return &channels[i];
#endif
}
/* Owner publishes one fixed snapshot; logger never queries owner-only stats.
 * Overwrite coalesces diagnostics without blocking the receive task. */
typedef struct {
    c3_native_receiver_rx_stats_t bis[C3_ISO_RECEIVER_CHANNELS];
    bool available[C3_ISO_RECEIVER_CHANNELS];
    uint32_t session;
} receiver_snapshot_t;
static StaticQueue_t stats_queue_control;
static uint8_t stats_queue_storage[sizeof(receiver_snapshot_t)];
static QueueHandle_t stats_queue;
static uint32_t session_id;
static int64_t next_snapshot_us;
static void publish_stats(void)
{
    receiver_snapshot_t snapshot={.session=session_id};
    for(unsigned i=0;i<C3_ISO_RECEIVER_CHANNELS;i++)
        snapshot.available[i]=c3_native_receiver_get_rx_stats(channel_at(i),&snapshot.bis[i])==ESP_OK;
    (void)xQueueOverwrite(stats_queue,&snapshot);
}
static atomic_uint last_stage;
#if C3_ISO_RECEIVER_CHANNELS == 2
static c3_bis_dual_t dual_storage;
#endif
static atomic_int path_status,terminal_rc,api_error;
#if !C3_ISO_RECEIVER_BAP_STREAMS
static void receive(esp_ble_iso_chan_t *channel,const esp_ble_iso_recv_info_t *info,
    const uint8_t *payload,uint16_t length)
{
    /* Payload is borrowed for this callback only. A consumer can copy it into
     * fixed storage here. Component statistics already count this delivery. */
    (void)channel;(void)info;(void)payload;(void)length;
}
static void connected(esp_ble_iso_chan_t *channel)
{
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    esp_err_t rc=esp_ble_iso_setup_data_path(channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path);
    atomic_store(&path_status,rc);
    if(rc!=ESP_OK){atomic_store(&api_error,rc);(void)c3_bis_receiver_request_retire();}
}
static void disconnected(esp_ble_iso_chan_t *channel,uint8_t reason)
{ (void)channel;(void)reason;publish_stats(); }
static esp_ble_iso_chan_io_qos_t rx={.sdu=200,.phy=ESP_BLE_ISO_PHY_2M};
static esp_ble_iso_chan_qos_t qos={.rx=&rx,.num_subevents=3};
static esp_ble_iso_chan_ops_t ops={.recv=receive,.connected=connected,.disconnected=disconnected};

#endif
static void gap(esp_ble_iso_gap_app_event_t *event)
{
#if C3_ISO_RECEIVER_BAP_STREAMS
    example_bap_gap(event);
#else
    if(!event || event->type!=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV || big)return;
    esp_ble_iso_chan_t *requested[C3_ISO_RECEIVER_CHANNELS];
    for(unsigned i=0;i<C3_ISO_RECEIVER_CHANNELS;i++)requested[i]=&channels[i];
    esp_ble_iso_big_sync_param_t param={.bis_channels=requested,.num_bis=C3_ISO_RECEIVER_CHANNELS,
        .bis_bitfield=C3_ISO_RECEIVER_CHANNELS==2?3u:ESP_BLE_ISO_BIS_INDEX_BIT(1),.sync_timeout=100,
        .mse=event->biginfo_recv.nse,.encryption=event->biginfo_recv.encryption};
    esp_err_t rc=esp_ble_iso_big_sync(event->biginfo_recv.sync_handle,&param,&big);
    if(rc!=ESP_OK)atomic_store(&api_error,rc);
#endif
}
static esp_ble_iso_init_info_t init_info={.gap_cb=gap};
static bool initialize(void *context)
{ (void)context;return esp_ble_iso_common_init(&init_info)==ESP_OK; }
static bool prepare(uint32_t session,void *context)
{
    (void)context;
#if C3_ISO_RECEIVER_BAP_STREAMS
    if(!example_bap_prepare())return false;
#endif
    big=NULL;session_id=session;next_snapshot_us=0;
    /* Publish an unavailable marker until this session configures its channels. */
    receiver_snapshot_t snapshot={.session=session_id};
    (void)xQueueOverwrite(stats_queue,&snapshot);
    atomic_store(&path_status,ESP_OK);atomic_store(&api_error,ESP_OK);
    return true;
}
static bool acl_idle(void *context)
{
    (void)context;
    /* This example never advertises or initiates ACL; existing controller
     * ownership/backing checks still reject any nonidle activity. */
    return !ble_gap_conn_active();
}
static bool complete(uint32_t session,bool clean,void *context)
{
    (void)session;(void)context;
    atomic_store(&last_stage,stream.stage);atomic_store(&terminal_rc,owner.stream_rc);
#if C3_ISO_RECEIVER_BAP_STREAMS
    return example_bap_complete(clean);
#else
    return clean;
#endif
}
static esp_err_t path_result(void *context)
{
    (void)context;
#if C3_ISO_RECEIVER_BAP_STREAMS
    return example_bap_error();
#else
    return atomic_load(&api_error)!=ESP_OK?atomic_load(&api_error):atomic_load(&path_status);
#endif
}
static void poll_stats(void *context)
{
    (void)context;
    int64_t now=esp_timer_get_time();
    if(now<next_snapshot_us)return;
    next_snapshot_us=now+2000000;
#if C3_ISO_RECEIVER_BAP_STREAMS
    atomic_store(&api_error,example_bap_error());
#endif
    publish_stats();
}
static bool entry(void *context)
{
    (void)context;
    const c3_native_owner_config_t config={
        .startup={.info=&init_info,.acquisition=&acquisition,.own_addr_type=BLE_OWN_ADDR_PUBLIC,
            .duplicates=true,.host_wait_ms=3000},
        .recover_lost_sync=true,.mode=C3_BIS_OWNER_CONTROLLED,
        .max_sessions=C3_ISO_RECEIVER_TEST_SECONDS?1u:0u,
        .initialize=initialize,.prepare=prepare,.complete=complete,.acl_idle=acl_idle,
        .stream=&stream,.stream_config={.big=&big,.lead_hus=40000,.drain_period_ms=1,.poll=poll_stats,
            .selection_timeout_ms=C3_ISO_RECEIVER_TEST_SECONDS?10000u:0u,
            .run_seconds=C3_ISO_RECEIVER_TEST_SECONDS,
#if C3_ISO_RECEIVER_BAP_STREAMS
            .acquire=example_bap_acquire,
#endif
#if C3_ISO_RECEIVER_CHANNELS == 2
            .dual_storage=&dual_storage,
#endif
        },.path_status=path_result};
    c3_bis_receiver_start_stage_t stage;
    bool clean=c3_native_receiver_owner_start(&owner,&config,&stage);
    if(!clean && atomic_load(&terminal_rc)==ESP_OK)atomic_store(&terminal_rc,ESP_ERR_INVALID_STATE);
    ESP_LOGI("iso_receiver","owner returned clean=%u stage=%u startup=%d discovery=%d stream=%d path=%d retire=%d disable=%u stack_free=%u",
        (unsigned)clean,(unsigned)stage,owner.startup_rc,owner.discovery_status,owner.stream_rc,
        owner.path_rc,owner.retire_rc,(unsigned)owner.disable_ok,
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
    ESP_LOGI("iso_receiver","receipts stream_stage=%u acquire=%u handoff=%u profile=%u radio=%u rx=%u probe=%d worker=%d",
        (unsigned)stream.stage,(unsigned)stream.acquisition.selection,
        (unsigned)stream.acquisition.handoff.stage,(unsigned)stream.preparation.stage,
        (unsigned)stream.preparation.radio_stage,(unsigned)stream.opened.stage,
        stream.opened.probe_rc,stream.opened.worker_rc);
    if(C3_ISO_RECEIVER_TEST_SECONDS && clean) {
        c3_dtm_probe_log();
    }
    ESP_LOGI("iso_receiver","RX result stop=%u packets=%" PRIu32 " delivered=%" PRIu32 " service=%d",
        (unsigned)stream.stop_reason,stream.audio_packets,stream.delivered_sdus,stream.run.service_rc);
    return clean;
}
static void synchronized(void)
{ (void)ble_hs_util_ensure_addr(0); }
static void host(void *context)
{ (void)context;nimble_port_run();nimble_port_freertos_deinit(); }
static StaticTask_t logger_tcb;
static StackType_t logger_stack[2048/sizeof(StackType_t)];
static void logger(void *context)
{
    (void)context;
    for(;;) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
        receiver_snapshot_t snapshot;
        if(xQueuePeek(stats_queue,&snapshot,0)!=pdTRUE)continue;
        for(unsigned i=0;i<C3_ISO_RECEIVER_CHANNELS;i++) {
            if(!snapshot.available[i]) {
                ESP_LOGI("iso_receiver","session=%" PRIu32 " BIS=%u stats_available=0 state=%u rc=%d api=%d",
                    snapshot.session,i+1u,(unsigned)status.state,atomic_load(&terminal_rc),atomic_load(&api_error));
                continue;
            }
            const c3_native_receiver_rx_stats_t *s=&snapshot.bis[i];
            ESP_LOGI("iso_receiver","session=%" PRIu32 " BIS=%u valid=%" PRIu32 " lost=%" PRIu32
                " recovered=%" PRIu32 " seq_rejected=%" PRIu32 " callbacks=%" PRIu32 " bytes=%" PRIu32
                " last_seq=%u ts=%" PRIu32 " ts_valid=%u state=%u last_end_stage=%u rc=%d api=%d",
                snapshot.session,i+1u,s->valid_sdus,s->lost_sdus,s->recovered_sdus,s->sequence_rejections,
                s->callback_sdus,s->callback_bytes,(unsigned)s->last_info.seq_num,s->last_info.ts,
                (unsigned)(s->have_info && (s->last_info.flags & ESP_BLE_ISO_FLAGS_TS)),
                (unsigned)status.state,atomic_load(&last_stage),atomic_load(&terminal_rc),atomic_load(&api_error));
        }
    }
}
void app_main(void)
{
    esp_err_t rc=nvs_flash_init();
    if(rc==ESP_ERR_NVS_NO_FREE_PAGES || rc==ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());rc=nvs_flash_init();
    }
    ESP_ERROR_CHECK(rc);
    stats_queue=xQueueCreateStatic(1,sizeof(receiver_snapshot_t),stats_queue_storage,&stats_queue_control);
    if(!stats_queue)return;
    if(!c3_bis_acquisition_init(&acquisition) || !c3_bis_receiver_select_first())return;
#if !C3_ISO_RECEIVER_BAP_STREAMS
    for(unsigned i=0;i<C3_ISO_RECEIVER_CHANNELS;i++)channels[i]=(esp_ble_iso_chan_t){.qos=&qos,.ops=&ops};
#endif
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb=synchronized;
    nimble_port_freertos_init(host);
    if(!xTaskCreateStatic(logger,"iso_logger",sizeof(logger_stack)/sizeof(StackType_t),
        NULL,1,logger_stack,&logger_tcb))return;
    if(!c3_bis_owner_task_start(entry,NULL,5))ESP_LOGE("iso_receiver","Owner launch refused");
}
