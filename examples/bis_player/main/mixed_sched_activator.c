#include "mixed_sched_activator.h"

#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES && C3_CIS_RE_RT_SCHED

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_rt_sched.h"

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Replacement scheduler takeover requires controller modem sleep disabled"
#endif

static const char *TAG = "mixed_sched";
static DRAM_ATTR volatile bool live_window_active;

static unsigned IRAM_ATTR mixed_rt_finish_begin(void)
{
    const unsigned ticket = c3_acl_controller_rx_end_before();
    if (ticket) {
        c3_acl_epoch_transition_begin();
    }
    return ticket;
}

static void IRAM_ATTR mixed_rt_finish_end(unsigned token)
{
    if (!token) {
        return;
    }
    c3_acl_epoch_transition_end();
    c3_acl_controller_rx_end_after(token);
}

bool mixed_sched_activate(void)
{
    if (live_window_active || c3_rt_sched_state()->active) {
        return false;
    }
    const bool installed = c3_rt_sched_activate(mixed_rt_finish_begin, mixed_rt_finish_end);
#if C3_CIS_RE_STANDALONE_STREAM
    if (installed) {
        c3_rt_sched_set_foreign_idle_cb(c3_acl_controller_noop_notify_radio_idle_isr);
    }
#endif
    live_window_active = installed;
    const c3_rt_sched_t *st = c3_rt_sched_state();
    ESP_LOGI(TAG, "RT installed=%d active=%u reset_reason=%u", installed, st->active,
             (unsigned)esp_reset_reason());
    return installed;
}

bool mixed_sched_retire(void)
{
    if (!live_window_active || !c3_rt_sched_state()->active) {
        return false;
    }
    c3_rt_sched_stats_t stats = {0};
#if C3_CIS_RE_STANDALONE_STREAM
    c3_rt_sched_set_foreign_idle_cb(NULL);
#endif
    const bool retired = c3_rt_sched_retire(&stats);
    live_window_active = false;
    const bool pass = retired && !stats.fault && stats.inserts > 0u && stats.ends > 0u;
    ESP_LOGI(TAG,
             "mixed replacement takeover pass=%d rt_sched=1 inserts=%lu removes=%lu starts=%lu "
             "cancels=%lu pushes=%lu ends=%lu skips=%lu insert_us_max=%lu fault=%u "
             "retired=%d stack_hwm=%u",
             pass, (unsigned long)stats.inserts, (unsigned long)stats.removes,
             (unsigned long)stats.starts, (unsigned long)stats.cancels,
             (unsigned long)stats.pushes, (unsigned long)stats.ends,
             (unsigned long)stats.skips, (unsigned long)stats.insert_us_max,
             (unsigned)stats.fault, retired, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return pass;
}

#endif
