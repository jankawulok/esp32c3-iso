#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "c3_sched_alarm.h"

static const char *TAG = "scheduler_alarm_probe";
static c3_sched_alarm_t alarm_model;
static uint8_t alarm_identity[3];
static TaskHandle_t waiter;

static bool IRAM_ATTR notify_alarm(gptimer_handle_t timer,
                                  const gptimer_alarm_event_data_t *event,
                                  void *context)
{
    (void)timer;
    (void)event;
    (void)context;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(waiter, &woken);
    return woken == pdTRUE;
}

bool c3_scheduler_alarm_probe(void)
{
    const uint32_t deadlines[] = {64, 128, 192};
    uint32_t ids[3], target;
    bool rearm;
    uint8_t status;
    c3_sched_alarm_node_t due;
    if (!c3_sched_alarm_init(&alarm_model, 1)) {
        return false;
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (!c3_sched_alarm_set(&alarm_model, (uintptr_t)&alarm_identity[i],
                deadlines[i], 1, 0, 0, &ids[i], &rearm)) {
            return false;
        }
    }
    if (!c3_sched_alarm_clear(&alarm_model, (uintptr_t)&alarm_identity[1],
            &status, &rearm) || status != 0 || rearm ||
        c3_sched_alarm_take(&alarm_model, deadlines[0] - 1, &due)) {
        return false;
    }

    gptimer_handle_t timer = NULL;
    const gptimer_config_t config = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,
    };
    const gptimer_event_callbacks_t callbacks = {.on_alarm = notify_alarm};
    waiter = xTaskGetCurrentTaskHandle();
    ESP_ERROR_CHECK(gptimer_new_timer(&config, &timer));
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer, &callbacks, NULL));
    ESP_ERROR_CHECK(gptimer_enable(timer));
    uint64_t observed_us = 0;
    bool running = false;
    bool retired = true;
    for (unsigned i = 0; i < 3; i += 2) {
        uint32_t now = (uint32_t)(observed_us * 2 / 625);
        uint32_t fine = (uint32_t)(observed_us * 2 % 625);
        if (!c3_sched_alarm_program(&alarm_model, now, fine, &target) ||
            target != deadlines[i]) {
            retired = false;
            break;
        }
        const uint64_t deadline_us = ((uint64_t)target * 625 + 1) / 2;
        const gptimer_alarm_config_t alarm = {.alarm_count = deadline_us};
        ESP_ERROR_CHECK(gptimer_set_alarm_action(timer, &alarm));
        if (!running) {
            ESP_ERROR_CHECK(gptimer_start(timer));
            running = true;
        }
        uint32_t wakes = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
        ESP_ERROR_CHECK(gptimer_get_raw_count(timer, &observed_us));
        now = (uint32_t)(observed_us * 2 / 625);
        retired = wakes == 1 && observed_us >= deadline_us &&
            c3_sched_alarm_take(&alarm_model, now, &due) &&
            due.id == ids[i] && due.cookie == (uintptr_t)&alarm_identity[i] &&
            due.coarse == deadlines[i] && c3_sched_alarm_complete(&alarm_model, 1, ids[i]);
        ESP_LOGI(TAG, "alarm index=%u wakes=%lu deadline_us=%llu task_us=%llu retired=%d",
                 i, (unsigned long)wakes, (unsigned long long)deadline_us,
                 (unsigned long long)observed_us, retired);
        if (!retired) {
            break;
        }
    }
    if (running) {
        ESP_ERROR_CHECK(gptimer_stop(timer));
    }
    ESP_ERROR_CHECK(gptimer_disable(timer));
    ESP_ERROR_CHECK(gptimer_del_timer(timer));
    uint32_t now = (uint32_t)(observed_us * 2 / 625);
    return retired && c3_sched_alarm_program(&alarm_model, now, 0, &target) &&
        target == UINT32_MAX && !c3_sched_alarm_take(&alarm_model, now, &due);
}
