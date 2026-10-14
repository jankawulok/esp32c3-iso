#include "c3_native_gap.h"
#include "c3_native_gap_nimble.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>

static _Atomic(TaskHandle_t) owner;
static bt_le_gap_app_cb registered;
static bool dispatching;
typedef struct {
    uint8_t type;
    union {
        struct bt_le_gap_app_event_pa_sync sync;
        struct bt_le_gap_app_event_pa_sync_lost lost;
        struct bt_le_gap_app_event_pa_sync_recv recv;
        struct bt_le_gap_app_event_ext_scan_recv scan;
    };
    uint8_t data[255];
} pa_record_t;
static pa_record_t pa_ring[8];
static atomic_uint pa_head,pa_tail,pa_dropped,pa_report_dropped,scan_report_dropped;
static atomic_bool pa_report_gap;
static atomic_uint public_post_failures;

static bool normal_task(void)
{ return !xPortInIsrContext() && xTaskGetCurrentTaskHandle()!=NULL; }

esp_err_t c3_native_gap_register(bt_le_gap_app_cb callback)
{
    if (!callback) return ESP_ERR_INVALID_ARG;
    if (!normal_task()) return ESP_ERR_INVALID_STATE;
    TaskHandle_t expected=NULL;
    if (!atomic_compare_exchange_strong(&owner,&expected,xTaskGetCurrentTaskHandle()))
        return ESP_ERR_INVALID_STATE;
    registered=callback;
    dispatching=false;
    return ESP_OK;
}

bool c3_native_gap_matches(bt_le_gap_app_cb callback)
{
    return normal_task() && atomic_load(&owner)==xTaskGetCurrentTaskHandle() &&
        registered==callback && !dispatching;
}

esp_err_t c3_native_gap_emit(const esp_ble_iso_gap_app_event_t *event)
{
    if (!event) return ESP_ERR_INVALID_ARG;
    if (!normal_task() || atomic_load(&owner)!=xTaskGetCurrentTaskHandle() ||
        !registered || dispatching) return ESP_ERR_INVALID_STATE;
    if (event->type!=ESP_BLE_ISO_GAP_EVENT_PA_SYNC &&
        event->type!=ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST &&
        event->type!=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV &&
        event->type!=BT_LE_GAP_APP_EVENT_PA_SYNC_RECV &&
        event->type!=ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV)
        return ESP_ERR_NOT_SUPPORTED;
    uint8_t payload[255];
    esp_ble_iso_gap_app_event_t copy=*event;
    if (event->type==BT_LE_GAP_APP_EVENT_PA_SYNC_RECV) {
        if (event->pa_sync_recv.data_len && !event->pa_sync_recv.data)
            return ESP_ERR_INVALID_ARG;
        if (event->pa_sync_recv.data_len)
            memcpy(payload,event->pa_sync_recv.data,event->pa_sync_recv.data_len);
        copy.pa_sync_recv.data=event->pa_sync_recv.data_len ? payload : NULL;
    }
    if (event->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) {
        if ((event->ext_scan_recv.event_type>>5)&3u) return ESP_ERR_NOT_SUPPORTED;
        if (event->ext_scan_recv.data_len && !event->ext_scan_recv.data)
            return ESP_ERR_INVALID_ARG;
        if (event->ext_scan_recv.data_len)
            memcpy(payload,event->ext_scan_recv.data,event->ext_scan_recv.data_len);
        copy.ext_scan_recv.data=event->ext_scan_recv.data_len ? payload : NULL;
    }
    dispatching=true;
    registered(&copy);
    dispatching=false;
    return ESP_OK;
}

esp_err_t c3_native_gap_clear(void)
{
    if (!normal_task() || atomic_load(&owner)!=xTaskGetCurrentTaskHandle() || dispatching)
        return ESP_ERR_INVALID_STATE;
    registered=NULL;
    atomic_store(&owner,NULL);
    return ESP_OK;
}

esp_err_t c3_native_gap_biginfo(uint16_t handle, const c3_biginfo_t *info)
{
    if (!info) return ESP_ERR_INVALID_ARG;
    esp_ble_iso_gap_app_event_t event={.type=ESP_BLE_ISO_GAP_EVENT_BIGINFO_RECV,
        .biginfo_recv={.sync_handle=handle,.num_bis=info->num_bis,.nse=info->nse,
            .iso_interval=info->iso_interval,.bn=info->bn,.pto=info->pto,
            .irc=info->irc,.max_pdu=info->max_pdu,.sdu_interval=info->sdu_interval_us,
            .max_sdu=info->max_sdu,.phy=info->phy,.framing=info->framed,.encryption=0}};
    /* c3_biginfo_decode rejects encrypted announcements; only accepted snapshots
     * may reach this boundary. This helper does not validate synchronization. */
    return c3_native_gap_emit(&event);
}

esp_err_t c3_native_gap_queue_pa(const esp_ble_iso_gap_app_event_t *event)
{
    if (!event) return ESP_ERR_INVALID_ARG;
    if (!normal_task() || !atomic_load_explicit(&owner,memory_order_acquire))
        return ESP_ERR_INVALID_STATE;
    if (event->type!=ESP_BLE_ISO_GAP_EVENT_PA_SYNC &&
        event->type!=ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST &&
        event->type!=BT_LE_GAP_APP_EVENT_PA_SYNC_RECV &&
        event->type!=ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) return ESP_ERR_NOT_SUPPORTED;
    if (event->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) {
        if ((event->ext_scan_recv.event_type>>5)&3u) return ESP_ERR_NOT_SUPPORTED;
        if (event->ext_scan_recv.data_len && !event->ext_scan_recv.data) return ESP_ERR_INVALID_ARG;
    }
    if (event->type==BT_LE_GAP_APP_EVENT_PA_SYNC_RECV &&
        event->pa_sync_recv.data_len && !event->pa_sync_recv.data)
        return ESP_ERR_INVALID_ARG;
    unsigned head=atomic_load_explicit(&pa_head,memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&pa_tail,memory_order_acquire);
    /* Repeated payload reports must leave two slots for sync/lost receipts.
     * Report loss invalidates the next fragment chain; lifecycle loss is fatal. */
    if (event->type==BT_LE_GAP_APP_EVENT_PA_SYNC_RECV && head-tail>=6u) {
        atomic_fetch_add_explicit(&pa_report_dropped,1u,memory_order_relaxed);
        atomic_store_explicit(&pa_report_gap,true,memory_order_relaxed);
        return ESP_ERR_NO_MEM;
    }
    if (event->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV && head-tail>=6u) {
        atomic_fetch_add_explicit(&scan_report_dropped,1u,memory_order_relaxed);
        return ESP_ERR_NO_MEM; /* Complete advertisements only: no chain to join. */
    }
    if (head-tail>=8u) {
        atomic_fetch_add_explicit(&pa_dropped,1u,memory_order_relaxed);
        return ESP_ERR_NO_MEM;
    }
    pa_record_t *record=&pa_ring[head&7u];
    record->type=event->type;
    if (event->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC) record->sync=event->pa_sync;
    else if (event->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST) record->lost=event->pa_sync_lost;
    else if (event->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) {
        record->scan=event->ext_scan_recv;
        if (record->scan.data_len) memcpy(record->data,event->ext_scan_recv.data,record->scan.data_len);
        record->scan.data=NULL;
    } else {
        record->recv=event->pa_sync_recv;
        if (atomic_exchange_explicit(&pa_report_gap,false,memory_order_relaxed))
            record->recv.data_status=2u; /* HCI truncated: discard broken chain. */
        if (record->recv.data_len) memcpy(record->data,event->pa_sync_recv.data,record->recv.data_len);
        record->recv.data=NULL; /* No retained producer pointer. */
    }
    atomic_store_explicit(&pa_head,head+1u,memory_order_release);
    return ESP_OK;
}

esp_err_t c3_native_gap_drain(void)
{
    if (!normal_task() || atomic_load(&owner)!=xTaskGetCurrentTaskHandle() || dispatching)
        return ESP_ERR_INVALID_STATE;
    unsigned tail=atomic_load_explicit(&pa_tail,memory_order_relaxed);
    const unsigned head=atomic_load_explicit(&pa_head,memory_order_acquire);
    while (tail!=head) {
        const pa_record_t *record=&pa_ring[tail&7u];
        esp_ble_iso_gap_app_event_t event={.type=record->type};
        if (record->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC) event.pa_sync=record->sync;
        else if (record->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST) event.pa_sync_lost=record->lost;
        else if (record->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) {
            event.ext_scan_recv=record->scan;
            event.ext_scan_recv.data=record->scan.data_len ? (uint8_t *)record->data : NULL;
        } else {
            event.pa_sync_recv=record->recv;
            event.pa_sync_recv.data=record->recv.data_len ? (uint8_t *)record->data : NULL;
        }
        esp_err_t rc=c3_native_gap_emit(&event);
        if (rc!=ESP_OK) return rc;
        atomic_store_explicit(&pa_tail,++tail,memory_order_release);
    }
    return ESP_OK;
}
uint32_t c3_native_gap_dropped(void)
{ return atomic_load_explicit(&pa_dropped,memory_order_relaxed); }
uint32_t c3_native_gap_report_dropped(void)
{ return atomic_load_explicit(&pa_report_dropped,memory_order_relaxed); }

uint32_t c3_native_gap_scan_dropped(void)
{ return atomic_load_explicit(&scan_report_dropped,memory_order_relaxed); }

esp_err_t c3_native_gap_nimble_queue_pa(const struct ble_gap_event *event)
{
    if (!event) return ESP_ERR_INVALID_ARG;
    esp_ble_iso_gap_app_event_t snapshot={0};
    if(event->type==BLE_GAP_EVENT_EXT_DISC) {
        if (!event->ext_disc.periodic_adv_itvl ||
            event->ext_disc.data_status!=BLE_GAP_EXT_ADV_DATA_STATUS_COMPLETE)
            return ESP_ERR_NOT_SUPPORTED;
        snapshot.type=ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV;
        snapshot.ext_scan_recv.event_type=(event->ext_disc.data_status<<5)|event->ext_disc.props;
        snapshot.ext_scan_recv.addr.type=event->ext_disc.addr.type;
        memcpy(snapshot.ext_scan_recv.addr.val,event->ext_disc.addr.val,6);
        snapshot.ext_scan_recv.rssi=event->ext_disc.rssi;
        snapshot.ext_scan_recv.tx_power=event->ext_disc.tx_power;
        snapshot.ext_scan_recv.sid=event->ext_disc.sid;
        snapshot.ext_scan_recv.pri_phy=event->ext_disc.prim_phy;
        snapshot.ext_scan_recv.sec_phy=event->ext_disc.sec_phy;
        snapshot.ext_scan_recv.per_adv_itvl=event->ext_disc.periodic_adv_itvl;
        snapshot.ext_scan_recv.data_len=event->ext_disc.length_data;
        snapshot.ext_scan_recv.data=(uint8_t *)event->ext_disc.data;
    } else if(event->type==BLE_GAP_EVENT_PERIODIC_SYNC) {
        snapshot.type=ESP_BLE_ISO_GAP_EVENT_PA_SYNC;
        snapshot.pa_sync.status=event->periodic_sync.status;
        if(!event->periodic_sync.status) {
            snapshot.pa_sync.sync_handle=event->periodic_sync.sync_handle;
            snapshot.pa_sync.addr.type=event->periodic_sync.adv_addr.type;
            memcpy(snapshot.pa_sync.addr.val,event->periodic_sync.adv_addr.val,6);
            snapshot.pa_sync.sid=event->periodic_sync.sid;
            snapshot.pa_sync.adv_phy=event->periodic_sync.adv_phy;
            snapshot.pa_sync.per_adv_itvl=event->periodic_sync.per_adv_ival;
            snapshot.pa_sync.adv_ca=event->periodic_sync.adv_clk_accuracy;
        }
    } else if(event->type==BLE_GAP_EVENT_PERIODIC_SYNC_LOST) {
        snapshot.type=ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST;
        snapshot.pa_sync_lost.sync_handle=event->periodic_sync_lost.sync_handle;
        snapshot.pa_sync_lost.reason=(uint8_t)event->periodic_sync_lost.reason;
    } else if(event->type==BLE_GAP_EVENT_PERIODIC_REPORT) {
        snapshot.type=BT_LE_GAP_APP_EVENT_PA_SYNC_RECV;
        snapshot.pa_sync_recv.sync_handle=event->periodic_report.sync_handle;
        snapshot.pa_sync_recv.tx_power=event->periodic_report.tx_power;
        snapshot.pa_sync_recv.rssi=event->periodic_report.rssi;
        snapshot.pa_sync_recv.data_status=event->periodic_report.data_status;
        snapshot.pa_sync_recv.data_len=(uint8_t)event->periodic_report.data_length;
        snapshot.pa_sync_recv.data=(uint8_t *)event->periodic_report.data;
    } else return ESP_ERR_NOT_SUPPORTED;
    return c3_native_gap_queue_pa(&snapshot);
}
bool c3_native_gap_nimble_drain_pa(void)
{ return c3_native_gap_drain()==ESP_OK && c3_native_gap_dropped()==0; }

/* Same NimBLE parameter contract as stock: type is advisory, param is the
 * actual ble_gap_event. Our fixed queue copies it before returning. */
void esp_ble_iso_gap_app_post_event(uint8_t type,void *param)
{
    (void)type;
    if(c3_native_gap_nimble_queue_pa(param)!=ESP_OK)
        atomic_fetch_add_explicit(&public_post_failures,1,memory_order_relaxed);
}
uint32_t c3_native_gap_post_failures(void)
{ return atomic_load_explicit(&public_post_failures,memory_order_relaxed); }
