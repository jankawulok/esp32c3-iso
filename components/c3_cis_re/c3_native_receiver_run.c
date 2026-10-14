#include "c3_native_receiver_rx.h"
#include "c3_bis_receiver.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
typedef struct {
    const c3_bis_rx_loop_hooks_t *hooks;
    void *context;
    c3_native_run_receipt_t *receipt;
} native_run_t;
static void native_poll(void *context)
{
    native_run_t *run=context;
    c3_native_receiver_service_t service;
    esp_err_t rc=c3_native_receiver_service(esp_timer_get_time(),&service);
    if(rc!=ESP_OK && run->receipt->service_rc==ESP_OK) {
        run->receipt->service_rc=rc;
        (void)c3_bis_receiver_request_retire();
    }
    if(run->hooks->poll)run->hooks->poll(run->context);
}
static void native_consume(void *context)
{
    native_run_t *run=context;
    run->hooks->consume(run->context);
}
static bool native_stop(void *context)
{
    native_run_t *run=context;
    /* Call the application policy even on error: it may capture diagnostics. */
    bool stop=run->hooks->stop(run->context);
    return run->receipt->service_rc!=ESP_OK || stop;
}
bool c3_native_receiver_run(const c3_bis_rx_loop_hooks_t *hooks,void *context,
    int64_t begin,uint32_t seconds,uint32_t period,c3_bis_sdu_task_stats_t *stats,
    void (*consume)(void),c3_native_run_receipt_t *out)
{
    if(!out)return false;
    *out=(c3_native_run_receipt_t){.radio.stage=C3_BIS_RX_SESSION_ARGUMENT,.service_rc=ESP_OK};
    if(!hooks || !hooks->consume || !hooks->stop || !stats || !consume || !period ||
       begin<0 || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_RECEIVING)return false;
    /* Admission before running any loop or shutdown controller operations. */
    c3_native_receiver_service_t service;
    out->service_rc=c3_native_receiver_service(esp_timer_get_time(),&service);
    if(out->service_rc!=ESP_OK)return false;
    native_run_t run={.hooks=hooks,.context=context,.receipt=out};
    const c3_bis_rx_loop_hooks_t bridge={native_poll,native_consume,native_stop};
    bool clean=c3_bis_rx_session_run(&bridge,&run,begin,seconds,period,stats,consume,&out->radio);
    return clean && out->service_rc==ESP_OK;
}
