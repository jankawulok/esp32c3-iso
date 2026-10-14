#include "esp_ble_iso_common_api.h"
#include "c3_native_receiver_owner.h"
#include "c3_native_receiver_stream.h"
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
#include <stdatomic.h>
#include <inttypes.h>
static c3_bis_acquisition_t acquisition;
static c3_native_receiver_owner_t owner;
static c3_native_receiver_stream_t stream;
static esp_ble_iso_big_t *big;
static atomic_uint valid,lost,bytes,last_ts,last_sequence,last_stage;
static atomic_int path_status,terminal_rc,api_error;
static void receive(esp_ble_iso_chan_t *channel,const esp_ble_iso_recv_info_t *info,
    const uint8_t *payload,uint16_t length)
{
    (void)channel;
    /* Callback is bounded; production consumers copy into their fixed queue. */
    if(!info)return;
    if((info->flags & ~ESP_BLE_ISO_FLAGS_TS)==ESP_BLE_ISO_FLAGS_VALID && payload && length) {
        atomic_fetch_add(&valid,1u);atomic_fetch_add(&bytes,length);
    } else if((info->flags & ~ESP_BLE_ISO_FLAGS_TS)==ESP_BLE_ISO_FLAGS_LOST)atomic_fetch_add(&lost,1u);
    if(info->flags & ESP_BLE_ISO_FLAGS_TS)atomic_store(&last_ts,info->ts);
    atomic_store(&last_sequence,info->seq_num);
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
{ (void)channel;(void)reason; }
static esp_ble_iso_chan_io_qos_t rx={.sdu=200,.phy=ESP_BLE_ISO_PHY_2M};
static esp_ble_iso_chan_qos_t qos={.rx=&rx,.num_subevents=3};
static esp_ble_iso_chan_ops_t ops={.recv=receive,.connected=connected,.disconnected=disconnected};
static esp_ble_iso_chan_t channel={.qos=&qos,.ops=&ops};
static void gap(esp_ble_iso_gap_app_event_t *event)
{
    if(!event || event->type!=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV || big)return;
    esp_ble_iso_chan_t *channels[]={&channel};
    esp_ble_iso_big_sync_param_t param={.bis_channels=channels,.num_bis=1,
        .bis_bitfield=ESP_BLE_ISO_BIS_INDEX_BIT(1),.sync_timeout=100,
        .mse=event->biginfo_recv.nse,.encryption=event->biginfo_recv.encryption};
    esp_err_t rc=esp_ble_iso_big_sync(event->biginfo_recv.sync_handle,&param,&big);
    if(rc!=ESP_OK)atomic_store(&api_error,rc);
}
static esp_ble_iso_init_info_t init_info={.gap_cb=gap};
static bool initialize(void *context)
{ (void)context;return esp_ble_iso_common_init(&init_info)==ESP_OK; }
static bool prepare(uint32_t session,void *context)
{
    (void)session;(void)context;big=NULL;atomic_store(&path_status,ESP_OK);atomic_store(&api_error,ESP_OK);
    return true;
}
static bool acl_idle(void *context)
{
    (void)context;
    /* This example never advertises or initiates ACL; existing controller
     * ownership/backing checks still reject any nonidle activity. */
    return !ble_gap_conn_active();
}
static bool run(void *context)
{
    (void)context;
    const c3_native_stream_config_t config={.discovery=&owner.discovery,.big=&big,
        .lead_hus=40000,.drain_period_ms=1};
    esp_err_t rc=c3_native_receiver_stream_run(&stream,&config);
    atomic_store(&last_stage,stream.stage);atomic_store(&terminal_rc,rc);
    return rc==ESP_OK && stream.clean;
}
static esp_err_t path_result(void *context)
{ (void)context;return atomic_load(&api_error)!=ESP_OK?atomic_load(&api_error):atomic_load(&path_status); }
static uint8_t reason(void *context)
{ (void)context;return c3_native_receiver_stream_reason(&stream); }
static bool entry(void *context)
{
    (void)context;
    const c3_native_owner_config_t config={
        .startup={.info=&init_info,.acquisition=&acquisition,.own_addr_type=BLE_OWN_ADDR_PUBLIC,
            .duplicates=true,.host_wait_ms=3000},
        .recover_lost_sync=true,.mode=C3_BIS_OWNER_CONTROLLED,
        .initialize=initialize,.prepare=prepare,.run=run,.acl_idle=acl_idle,
        .path_status=path_result,.reason=reason};
    c3_bis_receiver_start_stage_t stage;
    bool clean=c3_native_receiver_owner_start(&owner,&config,&stage);
    if(!clean)atomic_store(&terminal_rc,ESP_ERR_INVALID_STATE);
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
        ESP_LOGI("iso_receiver","valid=%u lost=%u bytes=%u last_seq=%u ts=%" PRIu32 " state=%u last_end_stage=%u rc=%d api=%d",
            atomic_load(&valid),atomic_load(&lost),atomic_load(&bytes),atomic_load(&last_sequence),
            atomic_load(&last_ts),(unsigned)status.state,atomic_load(&last_stage),atomic_load(&terminal_rc),atomic_load(&api_error));
    }
}
void app_main(void)
{
    esp_err_t rc=nvs_flash_init();
    if(rc==ESP_ERR_NVS_NO_FREE_PAGES || rc==ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());rc=nvs_flash_init();
    }
    ESP_ERROR_CHECK(rc);
    if(!c3_bis_acquisition_init(&acquisition) || !c3_bis_receiver_select_first())return;
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb=synchronized;
    nimble_port_freertos_init(host);
    if(!xTaskCreateStatic(logger,"iso_logger",sizeof(logger_stack)/sizeof(StackType_t),
        NULL,1,logger_stack,&logger_tcb))return;
    if(!c3_bis_owner_task_start(entry,NULL,5))ESP_LOGE("iso_receiver","Owner launch refused");
}
