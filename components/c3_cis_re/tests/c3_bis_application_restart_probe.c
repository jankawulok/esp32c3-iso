#include "c3_bis_receiver.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
static StaticTask_t task_state;
static StackType_t stack[1024/sizeof(StackType_t)];
static void probe(void *context)
{
    (void)context;
    c3_bis_receiver_status_t status;
    for (;;) {
        c3_bis_receiver_get_status(&status);
        if (status.state==C3_BIS_RECEIVER_FAILED) goto failed;
        if (status.state==C3_BIS_RECEIVER_RECEIVING && status.valid_frames>=200) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!c3_bis_receiver_request_stop()) goto failed;
    for (unsigned i=0;i<500;++i) {
        c3_bis_receiver_get_status(&status);
        if (status.state==C3_BIS_RECEIVER_IDLE) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (status.state!=C3_BIS_RECEIVER_IDLE) goto failed;
    vTaskDelay(pdMS_TO_TICKS(1500));
    c3_bis_receiver_get_status(&status);
    if (status.state!=C3_BIS_RECEIVER_IDLE) goto failed;
    c3_bis_receiver_selection_t saved,changed;
    if (!c3_bis_receiver_get_selection(&saved) ||
        !c3_bis_receiver_select(saved.broadcast_id^1u,saved.source_filtered ? &saved.source : NULL) ||
        !c3_bis_receiver_get_selection(&changed) || changed.broadcast_id!=(saved.broadcast_id^1u) ||
        !(saved.first_available ? c3_bis_receiver_select_first() :
          c3_bis_receiver_select(saved.broadcast_id,saved.source_filtered ? &saved.source : NULL))) goto failed;
    ESP_LOGI("c3_app_restart","runtime source selection copied/restored PASS");
    if (!c3_bis_receiver_request_start()) goto failed;
    ESP_LOGI("c3_app_restart","foreign stop/idle1500ms/start request PASS");
    vTaskDelete(NULL);
    return;
failed:
    ESP_LOGE("c3_app_restart","foreign stop/idle/start request FAILED");
    vTaskDelete(NULL);
}
void c3_bis_application_restart_probe_start(void)
{
    if (!xTaskCreateStatic(probe,"bis_app_test",sizeof(stack),NULL,1,stack,&task_state))
        ESP_LOGE("c3_app_restart","probe task creation failed");
}
