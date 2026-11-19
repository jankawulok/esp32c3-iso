#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupts.h"
#include "c3_sched_routes.h"
#include "c3_sched_alarm_native.h"
#include "c3_sched_timer_native.h"

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Scheduler baseline requires controller modem sleep disabled"
#endif

static const char *TAG = "scheduler_baseline";
static portMUX_TYPE probe_mux = portMUX_INITIALIZER_UNLOCKED;
static c3_sched_route_capture_t first_routes, last_routes;

static uint32_t bluetooth_sources(void)
{
    const uint32_t mask = (1u << ETS_BT_MAC_INTR_SOURCE) |
        (1u << ETS_BT_BB_INTR_SOURCE) | (1u << ETS_BT_BB_NMI_SOURCE) |
        (1u << ETS_RWBT_INTR_SOURCE) | (1u << ETS_RWBT_NMI_SOURCE) |
        (1u << ETS_RWBLE_INTR_SOURCE) | (1u << ETS_RWBLE_NMI_SOURCE);
    return *(volatile const uint32_t *)INTERRUPT_CORE0_INTR_STATUS_0_REG & mask;
}

static bool idle_sample(c3_sched_route_capture_t *routes)
{
    c3_sched_startup_image_t publication;
    c3_sched_clock_routes_t clock;
    c3_sched_alarm_readback_t hs;
    c3_sched_timer_readback_t hus;
    const c3_iso_timer_target_t disabled = {.coarse = UINT32_MAX, .fine = 0};
    uint8_t queue[3];
    _Alignas(4) uint16_t controls[16];
    portENTER_CRITICAL(&probe_mux);
    uint32_t irq = c3_sched_startup_ble_irq_status() | bluetooth_sources();
    bool captured = c3_sched_route_table_capture(routes) &&
        c3_sched_startup_image_capture(&publication) &&
        c3_sched_startup_clock_routes(&clock) &&
        c3_sched_program_indices_capture(queue) &&
        c3_sched_startup_program_controls(controls) &&
        c3_sched_alarm_native_readback(NULL, &hs) &&
        c3_sched_timer_native_readback(NULL, &hus);
    irq |= c3_sched_startup_ble_irq_status() | bluetooth_sources();
    portEXIT_CRITICAL(&probe_mux);
    if (!captured || irq || queue[2] || queue[0] != queue[1] ||
        !c3_sched_alarm_readback_matches(&hs, UINT32_MAX) ||
        !c3_sched_timer_readback_matches(&hus, disabled)) {
        return false;
    }
    const uint8_t zeros[20] = {0};
    if (memcmp(publication.arbiter, zeros, sizeof publication.arbiter) ||
        memcmp(publication.auxiliary.alarm, zeros, sizeof publication.auxiliary.alarm) ||
        memcmp(publication.auxiliary.plan, zeros, sizeof publication.auxiliary.plan)) {
        return false;
    }
    for (size_t i = 0; i < sizeof controls / sizeof controls[0]; ++i) {
        if (controls[i] != 0x0018) {
            return false;
        }
    }
    return true;
}

void app_main(void)
{
    ESP_ERROR_CHECK(nimble_port_init());
    bool first_idle = idle_sample(&first_routes);
    vTaskDelay(pdMS_TO_TICKS(500));
    bool last_idle = idle_sample(&last_routes);
    bool stable = first_idle && last_idle && first_routes.ip_table == last_routes.ip_table &&
        memcmp(first_routes.image.words, last_routes.image.words, sizeof first_routes.image.words) == 0;
    ESP_LOGI(TAG, "pre-host baseline idle=%d/%d routes_stable=%d insert=%08lx hook=%08lx",
             first_idle, last_idle, stable, (unsigned long)last_routes.image.words[0x6b0 / 4],
             (unsigned long)last_routes.image.words[0x860 / 4]);
#if C3_SAMPLE_SCHED_ALARM_PROBE
    if (stable) {
        extern bool c3_scheduler_alarm_probe(void);
        bool retired = c3_scheduler_alarm_probe();
        bool controller_idle = idle_sample(&last_routes);
        ESP_LOGI(TAG, "independent timer probe retired=%d controller_idle=%d", retired, controller_idle);
    }
#endif
}
