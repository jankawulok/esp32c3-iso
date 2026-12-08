#include "sdkconfig.h"
#include "c3_bis_acquisition_task.h"
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#include "host/ble_gap.h"
static void acquisition_task(void *context)
{
    c3_bis_acquisition_task_t *task=context;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        if (!c3_bis_acquisition_drain_poll(task->drain)) goto failed;
        if (task->tick) task->tick(task->context);
        if (!c3_bis_acquisition_drain_records(task->drain,&task->observers,task->context)) goto failed;
    }
failed:
    atomic_store_explicit(&task->failed,true,memory_order_release);
    atomic_store_explicit(&task->drain->gap->owner->enabled,false,memory_order_release);
    vTaskSuspend(NULL);
    for (;;) vTaskDelay(portMAX_DELAY);
}
bool c3_bis_acquisition_task_start(c3_bis_acquisition_task_t *task,
    c3_bis_acquisition_drain_t *drain,const c3_bis_acquisition_observers_t *observers,
    void *context,void (*tick)(void *))
{
    if (!task || !drain || !drain->gap || !drain->gap->owner || !drain->gap->reports ||
        !drain->gap->announcements || !drain->assembly || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    if (task->handle) return task->drain==drain && task->context==context && task->tick==tick && !atomic_load_explicit(&task->failed,memory_order_acquire);
    task->drain=drain;
    task->observers=observers ? *observers : (c3_bis_acquisition_observers_t){0};
    task->context=context;task->tick=tick;
    task->handle=xTaskCreateStatic(acquisition_task,"c3_pa_log",2048,task,
        tskIDLE_PRIORITY+1,task->stack,&task->tcb);
    return task->handle!=NULL;
}

static int scan_event(struct ble_gap_event *event,void *context)
{ return c3_bis_gap_scan_event(context,event); }
int c3_bis_acquisition_start(c3_bis_acquisition_task_t *task,
    c3_bis_acquisition_drain_t *drain,const c3_bis_acquisition_observers_t *observers,
    void *context,void (*tick)(void *),uint8_t own_addr_type,bool duplicates)
{
    if (!task || !drain || !drain->gap || !drain->gap->owner ||
        own_addr_type>BLE_OWN_ADDR_RPA_RANDOM_DEFAULT) return BLE_HS_EINVAL;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !ble_hs_synced())
        return BLE_HS_ENOTSYNCED;
    atomic_store_explicit(&drain->gap->owner->enabled,true,memory_order_release);
    if (!c3_bis_acquisition_task_start(task,drain,observers,context,tick)) {
        atomic_store_explicit(&drain->gap->owner->enabled,false,memory_order_release);
        return BLE_HS_EOS;
    }
    if (task->scan_started) return 0;
#if C3_CIS_RE_SCHED_ROUTE_HANDOFF || C3_CIS_RE_RT_SCHED
    const struct ble_gap_ext_disc_params uncoded={.itvl=0x60,.window=0x20,.passive=1};
#else
    const struct ble_gap_ext_disc_params uncoded={.itvl=0x20,.window=0x10,.passive=1};
#endif
    int rc=ble_gap_ext_disc(own_addr_type,0,0,duplicates,BLE_HCI_SCAN_FILT_NO_WL,
        0,&uncoded,NULL,scan_event,drain->gap);
    task->scan_started=rc==0;
    return rc;
}
#endif
