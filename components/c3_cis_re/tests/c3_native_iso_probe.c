#include "c3_bis_sdu_queue.h"
#include "c3_rx_param_probe.h"
#include "c3_native_iso_relay.h"
#include "c3_native_iso_probe.h"
#include "c3_native_gap.h"
#include "c3_native_receiver.h"
#include "c3_native_receiver_session.h"
#include "c3_native_scan.h"
#include "c3_base.h"
#include "c3_adv_reassembly.h"
#include "c3_broadcast_select.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <limits.h>
#include <inttypes.h>
static uint32_t valid,missing,bad;
static uint16_t expected_sequence;
static bool gap_expected;
static uint32_t gated_frames, pending_gated_frames, intentional_sequence_skips;
static unsigned connections,disconnections;
static uint16_t expected_max_pdu=155, expected_sdu_bytes=155;
static unsigned gap_calls;
static bool gap_bridge_ok;
static unsigned live_announcements, live_announcement_bad;
static unsigned live_pa_sync,live_pa_lost,live_pa_reports,live_pa_base;
static c3_adv_reassembly_t live_pa_assembly;
static uint32_t live_pa_sequence,live_pa_drop_start;
static unsigned live_scan_reports,live_source_checks,live_base_checks;
static bool live_base_ready;
static c3_base_selection_t live_base;
static bool live_source_ready;
static c3_broadcast_source_t live_source;
static uint32_t live_scan_drop_start;
static unsigned scan_copy_calls;
static bool scan_copy_ok;
static void scan_copy_callback(esp_ble_iso_gap_app_event_t *event)
{
    ++scan_copy_calls;
    if (event->type!=ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV ||
        event->ext_scan_recv.data_len!=7 || !event->ext_scan_recv.data ||
        event->ext_scan_recv.data[0]!=6 || event->ext_scan_recv.sid!=3) {
        scan_copy_ok=false;return;
    }
    event->ext_scan_recv.data[0]=0;
}
static unsigned report_calls;
static bool report_ok;
static uint8_t report_last_status;
static void report_copy_callback(esp_ble_iso_gap_app_event_t *event)
{
    ++report_calls;report_last_status=event->pa_sync_recv.data_status;
    if (event->type!=BT_LE_GAP_APP_EVENT_PA_SYNC_RECV ||
        event->pa_sync_recv.data_len!=255 || !event->pa_sync_recv.data ||
        event->pa_sync_recv.data[0]!=42 || event->pa_sync_recv.data[254]!=77) {
        report_ok=false;return;
    }
    event->pa_sync_recv.data[0]=0;
}
static void live_gap_callback(esp_ble_iso_gap_app_event_t *event)
{
    if (event->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) {
        ++live_scan_reports;
        uint32_t id;
        c3_broadcast_source_t source={.address_type=event->ext_scan_recv.addr.type,
                                     .sid=event->ext_scan_recv.sid};
        memcpy(source.address,event->ext_scan_recv.addr.val,6);
        if (c3_broadcast_find_ad(event->ext_scan_recv.data,event->ext_scan_recv.data_len,
                &id)==C3_BASE_OK) {
            if (!c3_bis_receiver_source_matches(id,&source)) return;
            live_source=source;live_source_ready=true;
        }
        return;
    }
    if (event->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC) {
        ++live_pa_sync;
        if (!event->pa_sync.status && live_source_ready) {
            if (event->pa_sync.addr.type!=live_source.address_type ||
                event->pa_sync.sid!=live_source.sid ||
                memcmp(event->pa_sync.addr.val,live_source.address,6)!=0)
                ++live_announcement_bad;
            else ++live_source_checks;
        }
        live_pa_assembly=(c3_adv_reassembly_t){0};live_pa_sequence=0;
        live_base_ready=false;
        ESP_LOGI("c3_native_iso","native GAP PA sync handle=%u status=%u sid=%u phy=%u interval=%u",
            event->pa_sync.sync_handle,event->pa_sync.status,event->pa_sync.sid,
            event->pa_sync.adv_phy,event->pa_sync.per_adv_itvl);
        return;
    }
    if (event->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST) {
        ++live_pa_lost;
        live_pa_assembly=(c3_adv_reassembly_t){0};live_pa_sequence=0;
        ESP_LOGI("c3_native_iso","native GAP PA lost handle=%u reason=%u",
            event->pa_sync_lost.sync_handle,event->pa_sync_lost.reason);
        return;
    }
    if (event->type==BT_LE_GAP_APP_EVENT_PA_SYNC_RECV) {
        ++live_pa_reports;
        if (event->pa_sync_recv.data_len && !event->pa_sync_recv.data)
            ++live_announcement_bad;
        const uint8_t *assembled,*base;size_t length,base_length;
        if (c3_adv_reassembly_feed(&live_pa_assembly,event->pa_sync_recv.sync_handle,
                ++live_pa_sequence,(uint64_t)esp_timer_get_time(),
                event->pa_sync_recv.data_status,event->pa_sync_recv.data,
                event->pa_sync_recv.data_len,&assembled,&length)==C3_ADV_COMPLETE &&
            c3_base_find_ad(assembled,length,&base,&base_length)==C3_BASE_OK) {
            ++live_pa_base;
            c3_base_selection_t selected;
            if (c3_base_select_receiver(base,base_length,1,&selected)==C3_BASE_OK) {
                live_base=selected;live_base_ready=true;
            }
        }
        return;
    }
    ++live_announcements;
    if (event->type!=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV ||
        event->biginfo_recv.num_bis!=1 || event->biginfo_recv.nse!=3 ||
        event->biginfo_recv.bn!=1 || event->biginfo_recv.irc!=3 ||
        event->biginfo_recv.sdu_interval!=10000 || event->biginfo_recv.phy!=1 ||
        event->biginfo_recv.encryption || event->biginfo_recv.framing)
        ++live_announcement_bad;
}
static void gap_bridge_callback(esp_ble_iso_gap_app_event_t *event)
{
    ++gap_calls;
    if (event->type!=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV ||
        event->biginfo_recv.max_pdu!=200 ||
        c3_native_gap_emit(event)!=ESP_ERR_INVALID_STATE ||
        c3_native_gap_clear()!=ESP_ERR_INVALID_STATE) gap_bridge_ok=false;
    event->biginfo_recv.max_pdu=0; /* Must not mutate the producer's event. */
}
static esp_ble_iso_big_t *requested_big;
static uint8_t last_reason;
static unsigned big_started_calls,big_stopped_calls;
static void big_started(esp_ble_iso_big_t *big)
{
    if(!big || !connections || esp_ble_iso_big_terminate(big)!=ESP_ERR_INVALID_STATE) ++bad;
    ++big_started_calls;
}
static void big_stopped(esp_ble_iso_big_t *big,uint8_t reason)
{
    if(!big || !disconnections || reason!=last_reason ||
        esp_ble_iso_big_terminate(big)!=ESP_ERR_INVALID_STATE) ++bad;
    ++big_stopped_calls;
}
static esp_ble_iso_big_cb_t big_listener={.started=big_started,.stopped=big_stopped};
static esp_ble_iso_big_cb_t empty_listeners[4];
static void receive(esp_ble_iso_chan_t *chan,const esp_ble_iso_recv_info_t *info,
                    const uint8_t *payload,uint16_t length);
static void on_connected(esp_ble_iso_chan_t *chan);
static void on_disconnected(esp_ble_iso_chan_t *chan,uint8_t reason);
static c3_native_receiver_application_t test_application;
static c3_native_receiver_application_t *observed_application=&test_application;
static bool observer_attached;
#define application (*observed_application)
static void receive(esp_ble_iso_chan_t *chan,const esp_ble_iso_recv_info_t *info,
                    const uint8_t *payload,uint16_t length)
{
    if (chan!=&application.channel || !info || (info->flags & BT_ISO_FLAGS_TS)) { ++bad;return; }
    if (info->seq_num!=expected_sequence) {
        uint16_t advance=(uint16_t)(info->seq_num-expected_sequence);
        if (gap_expected && advance<0x8000u && advance==pending_gated_frames)
            intentional_sequence_skips+=advance;
        else ++bad;
    } else if (gap_expected && pending_gated_frames) ++bad;
    gap_expected=false;pending_gated_frames=0;
    expected_sequence=(uint16_t)(info->seq_num+1u);
    if ((info->flags & ~ESP_BLE_ISO_FLAGS_TS)==BT_ISO_FLAGS_VALID && payload && length==expected_sdu_bytes) ++valid;
    else if ((info->flags & ~ESP_BLE_ISO_FLAGS_TS)==BT_ISO_FLAGS_LOST && !payload && !length) ++missing;
    else ++bad;
}
static void check_info(esp_ble_iso_chan_t *chan)
{
    esp_ble_iso_info_t info;
    if (esp_ble_iso_chan_get_info(chan,&info)!=ESP_OK ||
        info.type!=BT_ISO_CHAN_TYPE_SYNC_RECEIVER || info.iso_interval!=8 ||
        info.max_subevent!=3 || info.can_send || !info.can_recv ||
        info.sync_receiver.bis_number!=1 || info.sync_receiver.max_pdu!=expected_max_pdu ||
        info.sync_receiver.bn!=1 || info.sync_receiver.irc!=3 || info.sync_receiver.pto)
        ++bad;
}
static void on_connected(esp_ble_iso_chan_t *chan)
{
    ++connections;check_info(chan);
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    /* Fixture owns path setup; live production adapter already opened it. */
    if(chan->ops->connected==on_connected &&
       esp_ble_iso_setup_data_path(chan,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)!=ESP_OK) ++bad;
}
static void on_disconnected(esp_ble_iso_chan_t *chan,uint8_t reason)
{
    ++disconnections;last_reason=reason;check_info(chan);
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    if (esp_ble_iso_remove_data_path(chan,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)!=ESP_ERR_INVALID_STATE ||
        esp_ble_iso_setup_data_path(chan,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)!=ESP_ERR_INVALID_STATE) ++bad;
    ESP_LOGI("c3_native_iso","native disconnected reason=0x%02x",reason);
}
static StaticTask_t foreign_task_storage;
static StackType_t foreign_stack[1024];
static atomic_bool foreign_done,foreign_ok;
static void foreign_calls(void *argument)
{
    esp_ble_iso_info_t info;
    bool ok=esp_ble_iso_chan_get_info(&application.channel,&info)==ESP_OK &&
        info.type==BT_ISO_CHAN_TYPE_SYNC_RECEIVER && info.sync_receiver.max_pdu==155 &&
        esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_INPUT)==ESP_ERR_NOT_SUPPORTED &&
        esp_ble_iso_big_terminate(argument)==ESP_OK &&
        esp_ble_iso_big_terminate(argument)==ESP_ERR_INVALID_STATE &&
        c3_native_iso_relay_poll(esp_timer_get_time())==ESP_ERR_INVALID_STATE;
    c3_native_iso_relay_unbind(); /* Must leave owner's binding intact. */
    atomic_store(&foreign_ok,ok);atomic_store_explicit(&foreign_done,true,memory_order_release);
    vTaskDelete(NULL);
}
static bool foreign_task_test(esp_ble_iso_big_t *big)
{
    atomic_store(&foreign_done,false);atomic_store(&foreign_ok,false);
    if (!xTaskCreateStatic(foreign_calls,"iso_foreign",sizeof(foreign_stack),big,1,foreign_stack,&foreign_task_storage)) return false;
    for (unsigned i=0;i<200 && !atomic_load_explicit(&foreign_done,memory_order_acquire);++i)
        vTaskDelay(1);
    return atomic_load_explicit(&foreign_done,memory_order_acquire) && atomic_load(&foreign_ok);
}
static void foreign_path_calls(void *argument)
{
    (void)argument;
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    bool ok=esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_OK &&
        esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_ERR_INVALID_STATE &&
        esp_ble_iso_setup_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_OK &&
        esp_ble_iso_setup_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_ERR_INVALID_STATE;
    atomic_store(&foreign_ok,ok);atomic_store_explicit(&foreign_done,true,memory_order_release);
    vTaskDelete(NULL);
}
static bool foreign_path_test(void)
{
    atomic_store(&foreign_done,false);atomic_store(&foreign_ok,false);
    if (!xTaskCreateStatic(foreign_path_calls,"iso_path",sizeof(foreign_stack),NULL,1,
        foreign_stack,&foreign_task_storage)) return false;
    for (unsigned i=0;i<200 && !atomic_load_explicit(&foreign_done,memory_order_acquire);++i) {
        (void)c3_native_iso_relay_poll(esp_timer_get_time());vTaskDelay(1);
    }
    bool ok=atomic_load_explicit(&foreign_done,memory_order_acquire) && atomic_load(&foreign_ok);
    vTaskDelay(10); /* Let idle reap the static test task before storage reuse. */
    return ok;
}
static void foreign_path_timeout(void *argument)
{
    (void)argument;
    esp_err_t result=esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT);
    bool ok=result==ESP_ERR_TIMEOUT;
    if (!ok) ESP_LOGE("c3_native_iso","remove-data-path timeout expected=0x%x got=0x%x",
                      ESP_ERR_TIMEOUT,result);
    atomic_store(&foreign_ok,ok);atomic_store_explicit(&foreign_done,true,memory_order_release);
    vTaskDelete(NULL);
}
static bool foreign_timeout_test(void)
{
    atomic_store(&foreign_done,false);atomic_store(&foreign_ok,false);
    if (!xTaskCreateStatic(foreign_path_timeout,"iso_timeout",sizeof(foreign_stack),NULL,1,
        foreign_stack,&foreign_task_storage)) {
        ESP_LOGE("c3_native_iso","timeout probe static task creation failed");return false;
    }
    for (unsigned i=0;i<200 && !atomic_load_explicit(&foreign_done,memory_order_acquire);++i)
        vTaskDelay(1); /* Deliberately do not service owner mailbox. */
    bool ok=atomic_load_explicit(&foreign_done,memory_order_acquire) && atomic_load(&foreign_ok);
    if (!ok) ESP_LOGE("c3_native_iso","timeout probe completion=%u result_ok=%u",
        (unsigned)atomic_load(&foreign_done),(unsigned)atomic_load(&foreign_ok));
    vTaskDelay(10);return ok;
}
static atomic_bool cancel_entered;
static void foreign_path_cancel(void *argument)
{
    (void)argument;
    atomic_store_explicit(&cancel_entered,true,memory_order_release);
    esp_err_t result=esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT);
    ESP_LOGI("c3_native_iso","cancelled foreign path result=0x%x",result);
    bool ok=result==ESP_ERR_INVALID_STATE;
    atomic_store(&foreign_ok,ok);atomic_store_explicit(&foreign_done,true,memory_order_release);
    vTaskDelete(NULL);
}
static StaticTask_t cancel_task_storage[2];
static StackType_t cancel_stack[2][1024];
static unsigned cancel_task_index;
static bool start_foreign_path_cancel(void)
{
    if (cancel_task_index>=2) return false;
    unsigned slot=cancel_task_index++;
    atomic_store(&cancel_entered,false);
    atomic_store(&foreign_done,false);atomic_store(&foreign_ok,false);
    if (!xTaskCreateStatic(foreign_path_cancel,"iso_cancel",sizeof(cancel_stack[slot]),NULL,1,
        cancel_stack[slot],&cancel_task_storage[slot])) return false;
    for (unsigned i=0;i<200 && !atomic_load_explicit(&cancel_entered,memory_order_acquire);++i) vTaskDelay(1);
    vTaskDelay(2); /* Run requester into its bounded wait without owner polling. */
    return atomic_load(&cancel_entered) && !atomic_load_explicit(&foreign_done,memory_order_acquire);
}
static bool finish_foreign_path_cancel(void)
{
    for (unsigned i=0;i<200 && !atomic_load_explicit(&foreign_done,memory_order_acquire);++i)
        vTaskDelay(1);
    bool ok=atomic_load_explicit(&foreign_done,memory_order_acquire) && atomic_load(&foreign_ok);
    vTaskDelay(2);return ok;
}
static StaticTask_t sync_task_storage[3];
static StackType_t sync_stack[3][1024];
static unsigned sync_task_index;
static atomic_bool sync_entered,sync_done,sync_ok;
static esp_err_t expected_sync_result;
static esp_ble_iso_big_t *foreign_sync_big;
static void foreign_sync_call(void *argument)
{
    (void)argument;
    esp_ble_iso_chan_t *channels[]={&application.channel};
    esp_ble_iso_big_sync_param_t p={.bis_channels=channels,.num_bis=1,.bis_bitfield=1,
        .sync_timeout=100,.mse=3};
    esp_ble_iso_big_t *big=NULL;
    bool ok=esp_ble_iso_big_sync(8,&p,&big)==ESP_ERR_NOT_FOUND && big==NULL;
    atomic_store_explicit(&sync_entered,true,memory_order_release);
    esp_err_t rc=esp_ble_iso_big_sync(7,&p,&big);
    ok=ok && rc==expected_sync_result && ((rc==ESP_OK)==(big!=NULL));
    foreign_sync_big=big;
    atomic_store(&sync_ok,ok);atomic_store_explicit(&sync_done,true,memory_order_release);
    vTaskDelete(NULL);
}
static bool foreign_sync_test(esp_err_t expected)
{
    if (sync_task_index>=3) return false;
    unsigned slot=sync_task_index++;
    expected_sync_result=expected;foreign_sync_big=NULL;
    atomic_store(&sync_entered,false);atomic_store(&sync_done,false);atomic_store(&sync_ok,false);
    if (!xTaskCreateStatic(foreign_sync_call,"iso_sync",sizeof(sync_stack[slot]),NULL,1,
        sync_stack[slot],&sync_task_storage[slot])) return false;
    for (unsigned i=0;i<200 && !atomic_load_explicit(&sync_entered,memory_order_acquire);++i) vTaskDelay(1);
    vTaskDelay(2);
    if (!atomic_load(&sync_entered) || atomic_load(&sync_done)) return false;
    if (expected==ESP_ERR_INVALID_STATE) c3_native_iso_relay_publish_sync(7); /* Same handle, new generation. */
    for (unsigned i=0;i<200 && !atomic_load_explicit(&sync_done,memory_order_acquire);++i) {
        if (expected==ESP_OK) (void)c3_native_iso_relay_poll(esp_timer_get_time());
        vTaskDelay(1);
    }
    bool ok=atomic_load_explicit(&sync_done,memory_order_acquire) && atomic_load(&sync_ok);
    vTaskDelay(2);return ok;
}
bool c3_native_iso_probe_test(void)
{
    c3_native_receiver_capabilities_t capabilities;
    if(c3_native_receiver_get_capabilities(NULL)!=ESP_ERR_INVALID_ARG ||
       c3_native_receiver_get_capabilities(&capabilities)!=ESP_OK ||
       capabilities.max_bis!=1 || capabilities.max_channels!=2 ||
       capabilities.phy!=BT_GAP_LE_PHY_2M || capabilities.num_subevents!=3 ||
       capabilities.encrypted || capabilities.framed) return false;
    ESP_LOGI("c3_native_iso","receiver capabilities max_sdu=%u long_spacing_us=%u diagnostic=%u",
        capabilities.max_sdu_bytes,capabilities.long_pdu_min_subinterval_us,
        capabilities.timing_diagnostic);

    esp_ble_iso_chan_ops_t application_ops={.recv=receive,.connected=on_connected,
                                          .disconnected=on_disconnected};
    application.rx.sdu=42;
    if (c3_native_receiver_application_init(NULL,live_gap_callback,&application_ops,0)!=ESP_ERR_INVALID_ARG ||
        c3_native_receiver_application_init(&application,live_gap_callback,&application_ops,201)!=ESP_ERR_NOT_SUPPORTED ||
        application.rx.sdu!=42 ||
        c3_native_receiver_application_init(&application,live_gap_callback,&application_ops,0)!=ESP_OK ||
        application.channel.qos!=&application.qos || application.qos.rx!=&application.rx ||
        application.channel.ops!=&application.ops || application.rx.sdu!=C3_BIS_SDU_BYTES ||
        application.qos.num_subevents!=3) return false;
    application_ops.recv=NULL; /* Constructor owns its callback-vector copy. */
    if (application.ops.recv!=receive) return false;
    ESP_LOGI("c3_native_iso","native application constructor/copy/profile tests PASS");
#if C3_CIS_RE_RX_LONG_PDU_PROBE
    if (!c3_rx_param_probe_select_payload_timing(200) ||
        c3_rx_param_probe_window_us()!=930 || c3_rx_param_probe_deadline_us()!=900 ||
        c3_rx_param_probe_select_payload_timing(201) ||
        c3_rx_param_probe_window_us()!=930 ||
        !c3_rx_param_probe_select_payload_timing(155) ||
        c3_rx_param_probe_window_us()!=780 || c3_rx_param_probe_deadline_us()!=750)
        return false;
    ESP_LOGI("c3_native_iso","cold payload timing switch/refusal tests PASS");
#endif

    struct bt_le_scan_param scan_param={.type=0,.interval=0x20,.window=0x10};
    if (c3_native_scan_validate(NULL)!=BLE_HS_EINVAL ||
        c3_native_scan_validate(&scan_param)!=0) return false;
    scan_param.window=0x21;
    if (c3_native_scan_validate(&scan_param)!=BLE_HS_EINVAL) return false;
    scan_param.window=0x10;scan_param.timeout=1;
    if (c3_native_scan_validate(&scan_param)!=BLE_HS_ENOTSUP) return false;
    scan_param.timeout=0;scan_param.options=1;
    if (c3_native_scan_validate(&scan_param)!=BLE_HS_ENOTSUP) return false;
    scan_param.options=0;scan_param.interval_coded=0x20;
    if (c3_native_scan_validate(&scan_param)!=BLE_HS_ENOTSUP) return false;
    ESP_LOGI("c3_native_iso","native scan parameter refusal tests PASS");

    esp_ble_iso_chan_t *channels[]={&application.channel};
    esp_ble_iso_big_sync_param_t p={.bis_channels=channels,.num_bis=1,.bis_bitfield=1,
        .sync_timeout=100,.mse=3};
#define CHECK(expr) do { if (!(expr)) { ESP_LOGE("c3_native_iso","probe failed line=%d",__LINE__); return false; } } while(0)
    esp_ble_iso_gap_app_event_t gap_event={.type=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV,
        .biginfo_recv={.max_pdu=200}};
    gap_calls=0;gap_bridge_ok=true;
    CHECK(c3_native_gap_register(NULL)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_register(gap_bridge_callback)==ESP_OK);
    CHECK(c3_native_gap_register(gap_bridge_callback)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_gap_emit(NULL)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_emit(&gap_event)==ESP_OK);
    CHECK(gap_calls==1 && gap_bridge_ok && gap_event.biginfo_recv.max_pdu==200);
    gap_event.type=ESP_BLE_ISO_GAP_EVENT_ACL_CONNECT;
    CHECK(c3_native_gap_emit(&gap_event)==ESP_ERR_NOT_SUPPORTED);
    CHECK(c3_native_gap_clear()==ESP_OK);
    CHECK(c3_native_gap_emit(&gap_event)==ESP_ERR_INVALID_STATE);
    const esp_ble_iso_init_info_t attachment={.gap_cb=gap_bridge_callback};
    static c3_bis_acquisition_t uninitialized_acquisition;
    const c3_native_session_start_t invalid_discovery={.info=&attachment,
        .acquisition=&uninitialized_acquisition};
    c3_native_session_stage_t invalid_stage=C3_NATIVE_SESSION_READY;
    int invalid_status=42;
    CHECK(c3_native_receiver_session_begin(&invalid_discovery,&invalid_stage,&invalid_status)==ESP_ERR_INVALID_ARG);
    CHECK(invalid_stage==C3_NATIVE_SESSION_ARGUMENT && invalid_status==0);
    CHECK(!c3_native_receiver_session_rearm(&uninitialized_acquisition,0,true));
    CHECK(c3_native_receiver_attach(NULL,&application.channel)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_receiver_attach(&attachment,NULL)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_register(gap_bridge_callback)==ESP_OK);
    CHECK(c3_native_receiver_attach(&attachment,&application.channel)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_gap_clear()==ESP_OK); /* Failed attach rolled relay back. */
    CHECK(c3_native_receiver_attach(&attachment,&application.channel)==ESP_OK);
    CHECK(c3_native_receiver_attach(&attachment,&application.channel)==ESP_ERR_INVALID_STATE);
    CHECK(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    CHECK(c3_native_receiver_detach()==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_retire(false,0x16)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_retire(true,0x16)==ESP_ERR_INVALID_STATE);
    application_ops.recv=receive;
    CHECK(c3_native_receiver_application_init(&application,live_gap_callback,&application_ops,0)==ESP_ERR_INVALID_STATE);
    c3_bis_receiver_finish(true);
    CHECK(c3_native_receiver_retire(false,0x16)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_retire(true,0x16)==ESP_OK);
    CHECK(c3_native_receiver_detach()==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_attach(&attachment,&application.channel)==ESP_OK);
    CHECK(c3_native_receiver_detach()==ESP_OK);
    ESP_LOGI("c3_native_iso","native attachment rollback/active-refusal/reuse tests PASS");
    esp_ble_iso_big_t *unbound_big=NULL;
    CHECK(c3_native_receiver_request_sync(7,&unbound_big)==ESP_ERR_INVALID_STATE && !unbound_big);
    CHECK(c3_native_receiver_poll(0)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_disconnected(0)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_frame(NULL)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_configure(NULL)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_receiver_announcement(7,NULL)==ESP_ERR_INVALID_STATE);
    ESP_LOGI("c3_native_iso","native session unbound refusal tests PASS");
    uint8_t report_data[255]={42};report_data[254]=77;
    esp_ble_iso_gap_app_event_t report={.type=BT_LE_GAP_APP_EVENT_PA_SYNC_RECV,
        .pa_sync_recv={.sync_handle=7,.data_len=255,.data=report_data}};
    report_calls=0;report_ok=true;
    CHECK(c3_native_gap_register(report_copy_callback)==ESP_OK);
    CHECK(c3_native_gap_emit(&report)==ESP_OK && report_data[0]==42);
    CHECK(c3_native_gap_queue_pa(&report)==ESP_OK);
    report_data[0]=99; /* Source memory expires/changes before drain. */
    CHECK(c3_native_gap_drain()==ESP_OK);
    CHECK(report_calls==2 && report_ok && report_data[0]==99);
    report_data[0]=42;
    for (unsigned i=0;i<6u;++i) CHECK(c3_native_gap_queue_pa(&report)==ESP_OK);
    CHECK(c3_native_gap_queue_pa(&report)==ESP_ERR_NO_MEM);
    CHECK(c3_native_gap_report_dropped()==1 && c3_native_gap_dropped()==0);
    CHECK(c3_native_gap_drain()==ESP_OK && report_ok);
    CHECK(c3_native_gap_queue_pa(&report)==ESP_OK);
    CHECK(c3_native_gap_drain()==ESP_OK && report_last_status==2);
    report.pa_sync_recv.data=NULL;
    CHECK(c3_native_gap_queue_pa(&report)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_emit(&report)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_clear()==ESP_OK);
    report.pa_sync_recv.data=report_data;
    CHECK(c3_native_gap_queue_pa(&report)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_gap_dropped()==0);
    ESP_LOGI("c3_native_iso","native GAP payload255 deep-copy/lifetime tests PASS");
    ESP_LOGI("c3_native_iso","native GAP copy/reentrancy/lifetime tests PASS");
    uint8_t scan_data[]={6,0x16,0x52,0x18,0x56,0x34,0x12};
    esp_ble_iso_gap_app_event_t scan={.type=ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV,
        .ext_scan_recv={.sid=3,.data_len=sizeof(scan_data),.data=scan_data}};
    scan_copy_calls=0;scan_copy_ok=true;
    CHECK(c3_native_gap_register(scan_copy_callback)==ESP_OK);
    CHECK(c3_native_gap_emit(&scan)==ESP_OK && scan_data[0]==6);
    CHECK(c3_native_gap_queue_pa(&scan)==ESP_OK);
    scan_data[0]=99;
    CHECK(c3_native_gap_drain()==ESP_OK && scan_copy_calls==2 && scan_copy_ok);
    scan.ext_scan_recv.event_type=1u<<5;
    CHECK(c3_native_gap_emit(&scan)==ESP_ERR_NOT_SUPPORTED);
    CHECK(c3_native_gap_queue_pa(&scan)==ESP_ERR_NOT_SUPPORTED);
    scan.ext_scan_recv.event_type=0;scan.ext_scan_recv.data=NULL;
    CHECK(c3_native_gap_emit(&scan)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_queue_pa(&scan)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_gap_clear()==ESP_OK);
    ESP_LOGI("c3_native_iso","native scan copy/status/lifetime tests PASS");
    /* Unsupported official entry points must reject without changing output
     * storage or consuming the receiver's channel. These run on target only. */
    CHECK(esp_ble_iso_chan_disconnect(NULL)==ESP_ERR_INVALID_ARG);
    CHECK(esp_ble_iso_chan_disconnect(&application.channel)==ESP_ERR_NOT_SUPPORTED);
    CHECK(esp_ble_iso_chan_send(&application.channel,NULL,1,0)==ESP_ERR_INVALID_ARG);
    CHECK(esp_ble_iso_chan_send(&application.channel,NULL,0,0)==ESP_ERR_NOT_SUPPORTED);
    CHECK(esp_ble_iso_chan_send_ts(&application.channel,NULL,0,0,0)==ESP_ERR_NOT_SUPPORTED);
    esp_ble_iso_tx_info_t tx_info,tx_before;
    memset(&tx_info,0xa5,sizeof tx_info);memcpy(&tx_before,&tx_info,sizeof tx_info);
    CHECK(esp_ble_iso_chan_get_tx_sync(&application.channel,&tx_info)==ESP_ERR_NOT_SUPPORTED);
    CHECK(!memcmp(&tx_before,&tx_info,sizeof tx_info));
    CHECK(c3_native_iso_validate_big_sync(NULL)==ESP_ERR_INVALID_ARG);
    CHECK(c3_native_iso_validate_big_sync(&p)==ESP_OK);
    uint16_t saved_max_pdu=application.rx.max_pdu;
    application.rx.max_pdu=200;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_OK);
    application.rx.max_pdu=100;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_OK);
    application.rx.max_pdu=251;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_OK);
    application.rx.max_pdu=252;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);
    application.rx.max_pdu=saved_max_pdu;
    p.bis_bitfield=ESP_BLE_ISO_BIS_INDEX_BIT(2);CHECK(c3_native_iso_validate_big_sync(&p)==ESP_OK);
    p.bis_bitfield=3;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);p.bis_bitfield=1;
    uint16_t saved_request_sdu=application.rx.sdu;
    application.rx.sdu=100;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_OK);
    application.rx.sdu=201;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);
    application.rx.sdu=saved_request_sdu;
    p.encryption=true;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);p.encryption=false;
    p.num_bis=2;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);p.num_bis=1;
    p.mse=2;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);p.mse=3;
    p.sync_timeout=9;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_INVALID_ARG);p.sync_timeout=100;
    application.qos.tx=&application.rx;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);application.qos.tx=NULL;
    application.rx.phy=BT_GAP_LE_PHY_1M;CHECK(c3_native_iso_validate_big_sync(&p)==ESP_ERR_NOT_SUPPORTED);application.rx.phy=BT_GAP_LE_PHY_2M;
    CHECK(esp_ble_iso_big_register_cb(NULL)==ESP_ERR_INVALID_ARG);
    CHECK(esp_ble_iso_big_register_cb(&big_listener)==ESP_OK);
    CHECK(esp_ble_iso_big_register_cb(&big_listener)==ESP_FAIL);
    for(unsigned i=0;i<3;++i) CHECK(esp_ble_iso_big_register_cb(&empty_listeners[i])==ESP_OK);
    CHECK(esp_ble_iso_big_register_cb(&empty_listeners[3])==ESP_ERR_NO_MEM);
    big_started_calls=big_stopped_calls=0;
    valid=missing=bad=0;expected_sequence=0;connections=disconnections=0;
    CHECK(c3_native_iso_relay_bind(&application.channel)==ESP_OK);
    CHECK(c3_native_iso_relay_bind(&application.channel)==ESP_ERR_INVALID_STATE);
    c3_biginfo_t transport={.num_bis=1,.phy=1,.bn=1,.nse=3,.irc=3,
        .iso_interval=8,.sdu_interval_us=10000,.max_pdu=155,.max_sdu=155,.sub_interval_us=994};
    esp_ble_iso_info_t output;
    CHECK(esp_ble_iso_chan_get_info(&application.channel,&output)==ESP_ERR_INVALID_STATE);
    expected_max_pdu=transport.max_pdu;
    uint16_t saved_sdu=application.rx.sdu;
    application.rx.sdu=155;
    c3_biginfo_t larger_transport=transport;
    larger_transport.max_sdu=200;larger_transport.max_pdu=200;
    CHECK(c3_native_iso_relay_check_transport(&larger_transport)==ESP_ERR_NOT_SUPPORTED);
    CHECK(c3_native_iso_relay_configure(&larger_transport)==ESP_ERR_NOT_SUPPORTED);
    CHECK(esp_ble_iso_chan_get_info(&application.channel,&output)==ESP_ERR_INVALID_STATE);
    application.rx.sdu=saved_sdu;
    application.qos.rx=NULL;
    CHECK(c3_native_iso_relay_check_transport(&transport)==ESP_ERR_INVALID_ARG);
    application.qos.rx=&application.rx;
    larger_transport.max_sdu=201;larger_transport.max_pdu=201;
    CHECK(c3_native_iso_relay_check_transport(&larger_transport)==ESP_ERR_NOT_SUPPORTED);
    larger_transport.max_sdu=251;larger_transport.max_pdu=251;larger_transport.sub_interval_us=1198;
    CHECK(c3_native_iso_relay_check_transport_size(&larger_transport,200)==ESP_OK);
    CHECK(c3_native_iso_relay_check_transport_size(&larger_transport,201)==ESP_ERR_NOT_SUPPORTED);
    CHECK(c3_native_iso_relay_check_transport(&transport)==ESP_OK);
    CHECK(esp_ble_iso_chan_get_info(&application.channel,&output)==ESP_ERR_INVALID_STATE);
    CHECK(c3_native_iso_relay_configure(&transport)==ESP_OK);
    CHECK(c3_native_iso_relay_timeout_ms()==C3_CIS_RE_RX_SILENCE_MS);
    c3_native_iso_relay_publish_sync(7);
    esp_ble_iso_big_t *big=NULL;
    CHECK(esp_ble_iso_big_sync(8,&p,&big)==ESP_ERR_NOT_FOUND && big==NULL);
    CHECK(foreign_sync_test(ESP_ERR_TIMEOUT));
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time())==ESP_OK);
    CHECK(foreign_sync_test(ESP_ERR_INVALID_STATE));
    CHECK(foreign_sync_test(ESP_OK));big=foreign_sync_big;
    CHECK(c3_native_iso_relay_timeout_ms()==1000u);
    CHECK(big!=NULL);
    ESP_LOGI("c3_native_iso","foreign BIG sync acceptance/timeout/generation tests PASS");
    CHECK(esp_ble_iso_big_sync(7,&p,&big)==ESP_ERR_INVALID_STATE);
    CHECK(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    uint8_t payload[155]={0};
    c3_bis_receiver_frame_t f={.valid=false,.payload=payload,.length=155,.event_counter=65534};
    c3_native_iso_relay_frame(&f);
    CHECK(connections==0 && valid==0 && missing==0);
    f.valid=true;f.event_counter=65535;c3_native_iso_relay_frame(&f);
    CHECK(connections==1 && valid==1 && big_started_calls==1 && !big_stopped_calls);
    c3_native_iso_relay_frame(&f); /* duplicate valid */
    CHECK(valid==1 && bad==0);
    f.event_counter=65534;c3_native_iso_relay_frame(&f); /* stale */
    CHECK(valid==1 && bad==0);
    f.event_counter=0;f.payload=NULL;c3_native_iso_relay_frame(&f);
    CHECK(valid==1 && bad==0);
    f.payload=payload;
    CHECK(foreign_path_test());
    CHECK(foreign_timeout_test());
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time())==ESP_OK);
    CHECK(c3_native_iso_relay_connected()==ESP_ERR_INVALID_STATE);
    CHECK(connections==1 && bad==0);
    CHECK(esp_ble_iso_chan_get_info(&application.channel,&output)==ESP_OK && output.sync_receiver.latency==2652u);
    f.valid=false;f.event_counter=0;c3_native_iso_relay_frame(&f);
    CHECK(valid==1 && missing==1 && bad==0);
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    CHECK(esp_ble_iso_setup_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_ERR_INVALID_STATE);
    CHECK(esp_ble_iso_setup_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_INPUT,&path)==ESP_ERR_NOT_SUPPORTED);
    CHECK(esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_OK);
    f.event_counter=1;c3_native_iso_relay_frame(&f);
    CHECK(missing==1);
    CHECK(esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_ERR_INVALID_STATE);
    CHECK(esp_ble_iso_setup_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_OK);
    gap_expected=true;pending_gated_frames=1;
    f.valid=true;f.event_counter=2;c3_native_iso_relay_frame(&f);
    CHECK(valid==2 && missing==1 && bad==0);
    CHECK(foreign_task_test(big));
    CHECK(!c3_bis_receiver_stop_requested()); /* Foreign task only queues. */
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time())==ESP_OK);
    CHECK(c3_bis_receiver_stop_requested());
    CHECK(esp_ble_iso_big_terminate(big)==ESP_ERR_INVALID_STATE && c3_bis_receiver_stop_requested());
    c3_native_iso_relay_disconnected(0x16);
    CHECK(disconnections==1 && bad==0);
    CHECK(esp_ble_iso_big_terminate(big)==ESP_ERR_INVALID_STATE);
    c3_native_iso_relay_unbind();c3_native_iso_relay_frame(&f);CHECK(missing==1);
    CHECK(esp_ble_iso_chan_get_info(&application.channel,&output)==ESP_ERR_INVALID_STATE);
    c3_bis_receiver_finish(true);
    CHECK(c3_native_iso_relay_bind(&application.channel)==ESP_OK);
    CHECK(c3_native_iso_relay_configure(&transport)==ESP_OK);
    c3_native_iso_relay_publish_sync(7);
    CHECK(esp_ble_iso_big_sync(7,&p,&big)==ESP_OK);
    CHECK(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    CHECK(esp_ble_iso_big_terminate(big)==ESP_OK);
    CHECK(c3_native_iso_relay_connected()==ESP_ERR_INVALID_STATE);
    c3_native_iso_relay_disconnected(0x16);
    c3_native_iso_relay_disconnected(0x16);
    CHECK(connections==1 && disconnections==2 && bad==0);
    c3_native_iso_relay_unbind();
    c3_bis_receiver_finish(true);
    CHECK(last_reason==BT_HCI_ERR_LOCALHOST_TERM_CONN);
    CHECK(c3_native_iso_relay_bind(&application.channel)==ESP_OK);
    CHECK(c3_native_iso_relay_configure(&transport)==ESP_OK);
    c3_native_iso_relay_publish_sync(7);
    CHECK(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    p.sync_timeout=200;
    CHECK(esp_ble_iso_big_sync(7,&p,&big)==ESP_OK);
    CHECK(c3_native_iso_relay_timeout_ms()==2000u);
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time()+1100000)==ESP_OK);
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time()+2100000)==ESP_ERR_TIMEOUT);
    p.sync_timeout=100;
    CHECK(c3_bis_receiver_stop_requested());
    CHECK(c3_native_iso_relay_connected()==ESP_ERR_TIMEOUT);
    CHECK(connections==1 && disconnections==2);
    c3_native_iso_relay_disconnected(0x1f);
    c3_native_iso_relay_disconnected(0x1f);
    CHECK(disconnections==3 && last_reason==BT_HCI_ERR_CONN_TIMEOUT && bad==0);
    CHECK(esp_ble_iso_big_terminate(big)==ESP_ERR_INVALID_STATE);
    c3_native_iso_relay_unbind();c3_bis_receiver_finish(true);
    CHECK(c3_native_iso_relay_bind(&application.channel)==ESP_OK);
    CHECK(c3_native_iso_relay_configure(&transport)==ESP_OK);
    c3_native_iso_relay_publish_sync(7);
    CHECK(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    p.sync_timeout=200;
    CHECK(esp_ble_iso_big_sync(7,&p,&big)==ESP_OK);
    expected_sequence=0;f.valid=true;f.event_counter=1;
    c3_native_iso_relay_frame(&f);
    CHECK(connections==2 && bad==0);
    CHECK(start_foreign_path_cancel());
    CHECK(c3_native_iso_relay_timeout_ms()==2000u);
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time()+1100000)==ESP_OK);
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time()+2100000)==ESP_ERR_TIMEOUT);
    p.sync_timeout=100;
    CHECK(c3_bis_receiver_stop_requested());
    c3_native_iso_relay_disconnected(0x1f);
    CHECK(finish_foreign_path_cancel());
    CHECK(disconnections==4 && last_reason==BT_HCI_ERR_CONN_TIMEOUT && bad==0);
    c3_native_iso_relay_unbind();c3_bis_receiver_finish(true);
    CHECK(c3_native_iso_relay_bind(&application.channel)==ESP_OK);
    CHECK(c3_native_iso_relay_configure(&transport)==ESP_OK);
    c3_native_iso_relay_publish_sync(7);
    CHECK(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    CHECK(esp_ble_iso_big_sync(7,&p,&big)==ESP_OK);
    expected_sequence=0;f.valid=true;f.event_counter=1;
    c3_native_iso_relay_frame(&f);
    CHECK(start_foreign_path_cancel());
    c3_native_iso_relay_disconnected(0x16);
    CHECK(finish_foreign_path_cancel());
    CHECK(!c3_native_iso_relay_path_enabled());
    CHECK(c3_native_iso_relay_poll(esp_timer_get_time())==ESP_OK);
    CHECK(!c3_native_iso_relay_path_enabled() && bad==0);
    c3_native_iso_relay_unbind();c3_bis_receiver_finish(true);
    ESP_LOGI("c3_native_iso","pending path cancellation on timeout/disconnect PASS");
    CHECK(big_started_calls==connections && big_stopped_calls==disconnections);
    ESP_LOGI("c3_native_iso","BIG callback registration/order/once/capacity tests PASS");
    ESP_LOGI("c3_native_iso","native parameter/relay/lifecycle/BIG/timeout tests PASS");
    return true;
}
bool c3_native_iso_probe_callbacks(esp_ble_iso_init_info_t *info,esp_ble_iso_chan_ops_t *ops)
{
    if(!info || !ops) return false;
    *info=(esp_ble_iso_init_info_t){.gap_cb=live_gap_callback};
    *ops=(esp_ble_iso_chan_ops_t){.recv=receive,.connected=on_connected,.disconnected=on_disconnected};
    return true;
}
bool c3_native_iso_probe_observe_application(c3_native_receiver_application_t *app)
{
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if(!app || observer_attached || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       status.state!=C3_BIS_RECEIVER_IDLE ||
       app->channel.state!=BT_ISO_STATE_DISCONNECTED ||
       app->channel.qos!=&app->qos || app->qos.rx!=&app->rx ||
       app->channel.ops!=&app->ops || !app->ops.recv || !app->info.gap_cb) return false;
    observed_application=app;
    return true;
}

bool c3_native_iso_probe_begin(void)
{
    valid=missing=bad=0;expected_sequence=0;connections=disconnections=0;
    requested_big=NULL;last_reason=0;gap_expected=false;gated_frames=pending_gated_frames=intentional_sequence_skips=0;
    live_announcements=live_announcement_bad=live_pa_sync=live_pa_lost=live_pa_reports=live_pa_base=0;
    live_pa_assembly=(c3_adv_reassembly_t){0};live_pa_sequence=0;
    live_pa_drop_start=c3_native_gap_report_dropped();
    live_scan_reports=live_source_checks=live_base_checks=0;live_source_ready=false;
    live_base_ready=false;
    live_scan_drop_start=c3_native_gap_scan_dropped();
    observer_attached=true; /* Application already confirmed attachment. */
    return true;
}
bool c3_native_iso_probe_candidate(const c3_bis_rx_candidate_t *candidate)
{
    if (!candidate) return false;
    expected_sdu_bytes=candidate->base.frame_bytes*(candidate->base.channel_allocation==3u?2u:1u);
    if (!live_base_ready) {
        ESP_LOGI("c3_native_iso","native candidate BASE unobserved");
        return true; /* Optional observation cannot invent missing evidence. */
    }
    const c3_base_selection_t *base=&candidate->base;
    bool same=base->presentation_delay_us==live_base.presentation_delay_us &&
        base->sample_rate_hz==live_base.sample_rate_hz &&
        base->channel_allocation==live_base.channel_allocation &&
        base->frame_bytes==live_base.frame_bytes && base->bis_index==live_base.bis_index &&
        base->total_bis==live_base.total_bis && base->subgroup_index==live_base.subgroup_index;
    if (same) {
        ++live_base_checks;
        expected_sdu_bytes=base->frame_bytes*(base->channel_allocation==3u?2u:1u);
    } else ++live_announcement_bad;
    ESP_LOGI("c3_native_iso","native candidate BASE match=%u rate=%" PRIu32 " bytes=%u",same,
        live_base.sample_rate_hz,live_base.frame_bytes);
    return same;
}
bool c3_native_iso_probe_announcement(uint16_t handle,const c3_biginfo_t *info)
{
    if(!info) return false; /* Application already delivered BIGInfo. */
    ESP_LOGI("c3_native_iso","native GAP BIGInfo handle=%u announcements=%u bad=%u",
        handle,live_announcements,live_announcement_bad);
    return live_announcement_bad==0;
}
void c3_native_iso_probe_frame(const c3_bis_receiver_frame_t *frame)
{
    if (connections && !c3_native_iso_relay_path_enabled()) {
        ++gated_frames;++pending_gated_frames;gap_expected=true;
    }
    (void)frame; /* Application forwards the frame after this observation. */
}
bool c3_native_iso_probe_end(esp_err_t detach_receipt)
{
    /* Detach already drained GAP on the application owner task. */
    esp_err_t drain_rc=detach_receipt;
    ESP_LOGI("c3_native_iso","native GAP PA drain rc=0x%x sync=%u lost=%u dropped=%" PRIu32,
        drain_rc,live_pa_sync,live_pa_lost,c3_native_gap_dropped());
    esp_err_t gap_rc=detach_receipt;
    if(gap_rc==ESP_OK) observer_attached=false;
    ESP_LOGI("c3_native_iso","native GAP close rc=0x%x announcements=%u bad=%u",
        gap_rc,live_announcements,live_announcement_bad);
    ESP_LOGI("c3_native_iso","native intentional gating frames=%" PRIu32 " sequence_skips=%" PRIu32,gated_frames,intentional_sequence_skips);
    ESP_LOGI("c3_native_iso","native scan reports=%u source_verified=%u base_verified=%u scan_drops=%" PRIu32,live_scan_reports,live_source_checks,live_base_checks,c3_native_gap_scan_dropped()-live_scan_drop_start);
    ESP_LOGI("c3_native_iso","native PA reports=%u complete_BASE=%u report_drops=%" PRIu32,live_pa_reports,live_pa_base,c3_native_gap_report_dropped()-live_pa_drop_start);
    ESP_LOGI("c3_native_iso","native recv callback valid=%" PRIu32 " missing=%" PRIu32 " bad=%" PRIu32 " connected=%u disconnected=%u",valid,missing,bad,connections,disconnections);
    return drain_rc==ESP_OK && gap_rc==ESP_OK && live_announcement_bad==0 && bad==0;
}

bool c3_native_iso_probe_configure(const c3_biginfo_t *info)
{
    if (!info) return false; /* Application already configured transport. */
    expected_max_pdu=info->max_pdu;
    ESP_LOGI("c3_native_iso","native info source Max_PDU=%u Max_SDU=%u",info->max_pdu,info->max_sdu);
    return true;
}
void c3_native_iso_probe_lifecycle(const c3_bis_receiver_status_t *status)
{
    (void)status; /* Native connection requires the first validated BIS frame. */
}

static StaticTask_t live_sync_task_storage;
static StackType_t live_sync_stack[1024];
static uint16_t live_sync_handle;
static esp_ble_iso_big_t *live_sync_big;
static atomic_bool live_sync_done;
static esp_err_t live_sync_result;
static bool live_sync_used;
static void live_sync_worker(void *argument)
{
    (void)argument;
    esp_ble_iso_chan_t *channels[]={&application.channel};
    esp_ble_iso_big_sync_param_t p={.bis_channels=channels,.num_bis=1,.bis_bitfield=1,
        .sync_timeout=100,.mse=3};
    live_sync_result=esp_ble_iso_big_sync(live_sync_handle,&p,&live_sync_big);
    atomic_store_explicit(&live_sync_done,true,memory_order_release);
    vTaskDelete(NULL);
}
bool c3_native_iso_probe_request(uint16_t handle)
{
    esp_ble_iso_big_t *big=NULL;
    if (!C3_CIS_RE_NATIVE_OWNER_SYNC_CONTROL && !live_sync_used) {
        c3_native_iso_relay_publish_sync(handle); /* Foreign mailbox diagnostic. */
        live_sync_used=true;live_sync_handle=handle;live_sync_big=NULL;
        atomic_store(&live_sync_done,false);
        if (!xTaskCreateStatic(live_sync_worker,"iso_live_sync",sizeof(live_sync_stack),NULL,1,
            live_sync_stack,&live_sync_task_storage)) return false;
        for (unsigned i=0;i<200 && !atomic_load_explicit(&live_sync_done,memory_order_acquire);++i) {
            if (c3_native_receiver_poll(esp_timer_get_time())!=ESP_OK) ++bad;
            vTaskDelay(1);
        }
        if (!atomic_load_explicit(&live_sync_done,memory_order_acquire)) return false;
        ESP_LOGI("c3_native_iso","live foreign BIG sync result=0x%x",live_sync_result);
        if (live_sync_result!=ESP_OK || !live_sync_big) return false;
        big=live_sync_big;
    } else {
        if (c3_native_receiver_request_sync(handle,&big)!=ESP_OK || !big) return false;
        ESP_LOGI("c3_native_iso","live owner BIG sync result=0x0");
    }
    requested_big=big;
    return true;
}

void c3_native_iso_probe_sync_received(esp_ble_iso_big_t *big)
{
    if(!big) { ++bad;return; }
    requested_big=big;
    ESP_LOGI("c3_native_iso","live owner BIG sync result=0x0");
}
void c3_native_iso_probe_result(esp_err_t receipt)
{
    if(receipt!=ESP_OK) ++bad;
}

static atomic_int live_terminate_result=ATOMIC_VAR_INIT(INT_MIN);
static void live_terminate_worker(void *big)
{
    esp_ble_iso_info_t info;
    esp_err_t rc=esp_ble_iso_chan_get_info(&application.channel,&info);
    if (rc==ESP_OK && info.type==BT_ISO_CHAN_TYPE_SYNC_RECEIVER && info.can_recv)
        rc=esp_ble_iso_big_terminate(big);
    else rc=ESP_FAIL;
    atomic_store_explicit(&live_terminate_result,rc,memory_order_release);
    vTaskDelete(NULL);
}
bool c3_native_iso_probe_terminate(void)
{
    if (!requested_big) return false;
    atomic_store(&live_terminate_result,INT_MIN);
    /* Diagnostic only: static task; callback returns without waiting. */
    return xTaskCreateStatic(live_terminate_worker,"iso_app_stop",sizeof(foreign_stack),requested_big,
        1,foreign_stack,&foreign_task_storage)!=NULL;
}

#if C3_CIS_RE_NATIVE_PATH_TOGGLE_TEST
static bool toggle_started;
static atomic_int toggle_result=ATOMIC_VAR_INIT(INT_MIN);
static void live_path_toggle(void *argument)
{
    (void)argument;
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    esp_err_t rc=esp_ble_iso_remove_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT);
    if (rc==ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(100));
        rc=esp_ble_iso_setup_data_path(&application.channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path);
    }
    atomic_store_explicit(&toggle_result,rc,memory_order_release);
    vTaskDelete(NULL);
}
#endif
void c3_native_iso_probe_poll(void)
{
#if C3_CIS_RE_NATIVE_PATH_TOGGLE_TEST
    if (!toggle_started && connections && valid>=200) {
        toggle_started=true;
        if (!xTaskCreateStatic(live_path_toggle,"iso_path_live",sizeof(foreign_stack),NULL,
            1,foreign_stack,&foreign_task_storage)) atomic_store(&toggle_result,ESP_FAIL);
    }
    int path_result=atomic_exchange_explicit(&toggle_result,INT_MIN,memory_order_acq_rel);
    if (path_result!=INT_MIN)
        ESP_LOGI("c3_native_iso","foreign live path toggle result=%d",path_result);
#endif
    int result=atomic_exchange_explicit(&live_terminate_result,INT_MIN,memory_order_acq_rel);
    if (result!=INT_MIN)
        ESP_LOGI("c3_native_iso","foreign info query/terminate result=%d",result);
}
