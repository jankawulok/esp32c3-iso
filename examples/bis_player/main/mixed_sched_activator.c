#include "mixed_sched_activator.h"

#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES && C3_CIS_RE_RT_SCHED

#include "esp_attr.h"
#include "esp_log.h"
#if C3_SCHED_V3
#include "esp_system.h"
#endif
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
#if C3_SCHED_V3
    ESP_LOGI(TAG, "V3 installed=%d active=%u reset_reason=%u", installed, st->active,
             (unsigned)esp_reset_reason());
#else
    ESP_LOGI(TAG,
             "activate engine=1 catalog=1 bundle=1 wired=1 prepared=1 installed=%d live_ok=%d "
             "table=%08lx->%08lx step=9/9 rt_sched=1",
             installed, (int)(installed && st->active),
             (unsigned long)st->stock_table, (unsigned long)st->table);
#endif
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

#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES

#include <string.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_sched_owner.h"

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Replacement scheduler takeover requires controller modem sleep disabled"
#endif

extern uintptr_t *r_ip_funcs_p;

static const char *TAG = "mixed_sched";
static c3_sched_owner_t mixed_owner;
static c3_sched_route_capture_t scratch_routes;
static c3_sched_owner_idle_receipt_t scratch_receipt;

static unsigned IRAM_ATTR mixed_finish_begin(void *ctx, c3_sched_finish_kind_t kind)
{
    (void)ctx;
    if (kind != C3_FINISH_END) {
        return 0u;
    }
    const unsigned ticket = c3_acl_controller_rx_end_before();
    if (ticket) {
        c3_acl_epoch_transition_begin();
    }
    return ticket;
}

static void IRAM_ATTR mixed_finish_end(void *ctx, c3_sched_finish_kind_t kind,
                                       unsigned token, c3_sched_finish_result_t result)
{
    (void)ctx;
    (void)result;
    if (kind != C3_FINISH_END || !token) {
        return;
    }
    c3_acl_epoch_transition_end();
    c3_acl_controller_rx_end_after(token);
}

bool mixed_sched_activate(void)
{
    if (mixed_owner.state == C3_SCHED_OWNER_INSTALLED) {
        return false;
    }

    bool idle_ok = false;
    for (unsigned attempt = 0; attempt < 25u; ++attempt) {
        if (c3_sched_owner_capture_idle(&scratch_routes, &scratch_receipt, true)) {
            idle_ok = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!idle_ok) {
        ESP_LOGE(TAG,
                 "baseline idle check failed awake=%d cap=%d irq=%08lx/%08lx q=%u/%u/%u "
                 "hs=%d hus=%d roots=%d envs=%d",
                 scratch_receipt.awake, scratch_receipt.captured,
                 (unsigned long)scratch_receipt.irq_before,
                 (unsigned long)scratch_receipt.irq_after,
                 scratch_receipt.queue[0], scratch_receipt.queue[1], scratch_receipt.queue[2],
                 scratch_receipt.hs_disabled, scratch_receipt.hus_disabled,
                 scratch_receipt.roots_empty, scratch_receipt.envs_empty);
        return false;
    }

    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS);
    cfg.bis.is_node = c3_acl_controller_noop_is_node;
    cfg.bis.verify_callback = c3_acl_controller_noop_verify_callback;
    cfg.bis.verify_frame = c3_acl_controller_rx_verify_frame;
    cfg.finish.context = NULL;
    cfg.finish.begin = mixed_finish_begin;
    cfg.finish.end = mixed_finish_end;

    const bool prepared = c3_sched_owner_prepare(&mixed_owner, &scratch_routes, &cfg);
    const bool installed = prepared && c3_sched_owner_install(&mixed_owner);

    ESP_LOGI(TAG,
             "activate prepared=%d installed=%d live_ok=%d table=%08lx->%08lx step=%u/%u",
             prepared, installed, mixed_owner.live_table_verified,
             (unsigned long)mixed_owner.baseline_copy.ip_table, (unsigned long)r_ip_funcs_p,
             (unsigned)mixed_owner.bootstrap.step_started,
             (unsigned)mixed_owner.bootstrap.step_completed);
    return installed && mixed_owner.live_table_verified;
}

bool mixed_sched_retire(void)
{
    if (mixed_owner.state != C3_SCHED_OWNER_INSTALLED) {
        return false;
    }

    bool pre_retire_idle = false;
    for (unsigned wait = 0; wait < 100u; ++wait) {
        if (c3_sched_init_entry_empty(&mixed_owner.engine) &&
            c3_sched_owner_capture_idle(&scratch_routes, &scratch_receipt, true)) {
            pre_retire_idle = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    c3_sched_owner_stats_t stats = {0};
    bool retired = false;
    if (pre_retire_idle) {
        retired = c3_sched_owner_retire(&mixed_owner, &stats);
    } else {
        (void)c3_sched_owner_get_stats(&mixed_owner, &stats);
    }

    const bool post_idle = retired &&
        c3_sched_owner_capture_idle(&scratch_routes, &scratch_receipt, true) &&
        scratch_routes.ip_table == mixed_owner.baseline_copy.ip_table &&
        memcmp(scratch_routes.image.words, mixed_owner.baseline_copy.image.words,
               sizeof scratch_routes.image.words) == 0;

    const bool pass = pre_retire_idle && stats.adv_inserts > 0u &&
        stats.con_inserts > 0u && stats.bis_inserts > 0u &&
        stats.removes > 0u && stats.pushes > 0u && stats.starts > 0u &&
        stats.finish_completed > 0u && stats.frame_returns > 0u &&
        stats.slice_completed > 0u && stats.plan_completed > 0u &&
        stats.runtime_passes > 0u && stats.cb_returns >= stats.starts &&
        stats.alarms == 0u && !stats.fault && stats.hs_disabled &&
        stats.hus_disabled && stats.queue_ok && stats.queue[2] == 0u &&
        retired && stats.can_disable && stats.restored_exact && post_idle;

    ESP_LOGI(TAG,
             "mixed replacement takeover pass=%d adv_inserts=%lu aux_adv_inserts=%lu "
             "scan_inserts=%lu sync_inserts=%lu con_inserts=%lu bis_inserts=%lu "
             "removes=%lu pushes=%lu starts=%lu cancels=%lu alarms=%lu "
             "finish_completed=%lu frame_returns=%lu slice_completed=%lu plan_completed=%lu "
             "runtime_passes=%lu cb_returns=%lu fault=%d pre_retire_idle=%d "
             "hs_disabled=%d hus_disabled=%d queue=%u/%u/%u retired=%d can_disable=%d "
             "restored_exact=%d owners=%d:%lu/%d:%lu post_idle=%d step=%u/%u rel=%u/%u stack_hwm=%u",
             pass, (unsigned long)stats.adv_inserts, (unsigned long)stats.aux_adv_inserts,
             (unsigned long)stats.scan_inserts, (unsigned long)stats.sync_inserts,
             (unsigned long)stats.con_inserts, (unsigned long)stats.bis_inserts,
             (unsigned long)stats.removes, (unsigned long)stats.pushes,
             (unsigned long)stats.starts, (unsigned long)stats.cancels,
             (unsigned long)stats.alarms, (unsigned long)stats.finish_completed,
             (unsigned long)stats.frame_returns, (unsigned long)stats.slice_completed,
             (unsigned long)stats.plan_completed, (unsigned long)stats.runtime_passes,
             (unsigned long)stats.cb_returns, stats.fault, pre_retire_idle,
             stats.hs_disabled, stats.hus_disabled, stats.queue[0], stats.queue[1], stats.queue[2],
             retired, stats.can_disable, stats.restored_exact,
             (int)stats.hs_owner, (unsigned long)stats.hs_epoch,
             (int)stats.hus_owner, (unsigned long)stats.hus_epoch,
             post_idle, stats.step_started, stats.step_completed,
             stats.release_started, stats.release_completed,
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return pass;
}

#endif
