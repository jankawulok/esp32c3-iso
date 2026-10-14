#include "sdkconfig.h"
#include "c3_bis_periodic_reports.h"
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#include "host/ble_gap.h"
#include <string.h>
bool c3_bis_periodic_reports_publish(c3_bis_periodic_reports_t *queue,
    const struct ble_gap_event *event,uint32_t sequence,uint32_t epoch,int64_t timestamp_us)
{
    if (!queue || !event || event->type!=BLE_GAP_EVENT_PERIODIC_REPORT) return false;
    unsigned head=atomic_load_explicit(&queue->head,memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&queue->tail,memory_order_acquire);
    if (head-tail>=4u) {
        atomic_fetch_add_explicit(&queue->dropped,1u,memory_order_relaxed);
        return false;
    }
    c3_bis_periodic_report_t *record=&queue->records[head&3u];
    unsigned copied=event->periodic_report.data_length;
    if (copied>sizeof record->data) copied=sizeof record->data;
    record->sequence=sequence;record->epoch=epoch;
    record->handle=event->periodic_report.sync_handle;
    record->timestamp_us=timestamp_us;record->rssi=event->periodic_report.rssi;
    record->status=event->periodic_report.data_status;
    record->length=event->periodic_report.data_length;
    record->copied=(uint8_t)copied;
    memset(record->data,0,4);
    if(copied && event->periodic_report.data)
        memcpy(record->data,event->periodic_report.data,copied);
    else if(copied) record->copied=0;
    atomic_store_explicit(&queue->head,head+1u,memory_order_release);
    return true;
}
bool c3_bis_announcements_publish(c3_bis_announcements_t *queue,
                                  const struct ble_gap_event *event)
{
    if (!queue || !event || event->type!=BLE_GAP_EVENT_EXT_DISC) return false;
    unsigned head=atomic_load_explicit(&queue->head,memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&queue->tail,memory_order_acquire);
    if (head-tail>=4u) {
        atomic_fetch_add_explicit(&queue->dropped,1u,memory_order_relaxed);
        return false;
    }
    c3_bis_announcement_t *record=&queue->records[head&3u];
    memcpy(record->address,event->ext_disc.addr.val,sizeof record->address);
    record->address_type=event->ext_disc.addr.type;record->sid=event->ext_disc.sid;
    record->periodic_interval=event->ext_disc.periodic_adv_itvl;
    record->primary_phy=event->ext_disc.prim_phy;record->secondary_phy=event->ext_disc.sec_phy;
    record->rssi=event->ext_disc.rssi;record->status=event->ext_disc.data_status;
    record->copied=0;
    if (record->status==BLE_GAP_EXT_ADV_DATA_STATUS_COMPLETE &&
        event->ext_disc.length_data<=sizeof record->data && event->ext_disc.data) {
        record->copied=event->ext_disc.length_data;
        memcpy(record->data,event->ext_disc.data,record->copied);
    }
    atomic_store_explicit(&queue->head,head+1u,memory_order_release);
    return true;
}
#endif
