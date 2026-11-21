#include "c3_bis_rx_loop.h"
#include "c3_bis_receiver.h"
#if C3_CIS_RE_SPLIT_RESERVATIONS
#include "c3_radio_callback_probe.h"
#include "esp_log.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
bool c3_bis_rx_session_run(const c3_bis_rx_loop_hooks_t *hooks,void *context,
    int64_t begin_us,uint32_t seconds,uint32_t period,c3_bis_sdu_task_stats_t *stats,
    void (*consume)(void),c3_bis_rx_session_receipt_t *out)
{
    if(!out)return false;
    *out=(c3_bis_rx_session_receipt_t){.stage=C3_BIS_RX_SESSION_ARGUMENT};
    if(!hooks || !hooks->poll || !hooks->consume || !hooks->stop || !stats ||
        !consume || !period || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return false;
    out->stage=C3_BIS_RX_SESSION_LOOP;
    if(!c3_bis_rx_loop(hooks,context,begin_us,seconds,period))return false;
    c3_bis_receiver_stopping();
    c3_bis_rx_host_receipt_clear();
    out->stage=C3_BIS_RX_SESSION_RETIRE;
    if(!c3_bis_rx_retire(hooks,context))return false;
    out->stage=C3_BIS_RX_SESSION_FINISH;
    if(!c3_bis_rx_finish(stats,consume,&out->finish))return false;
    out->stage=C3_BIS_RX_SESSION_CLEAN;
#if C3_CIS_RE_SPLIT_RESERVATIONS
    c3_radio_callback_probe_control_log();
    c3_radio_callback_probe_queue_log();
    ESP_LOGI("c3_bis_rx_loop","RX session cleanup receipt: clean=1");
#endif
    return true;
}
