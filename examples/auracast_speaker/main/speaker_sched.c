#include "speaker_sched.h"

#if AURACAST_SPEAKER_REPLACEMENT_SCHED

#include "audio_output.h"
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_bis_profile.h"
#include "c3_bis_receiver.h"
#include "c3_bis_sdu_view.h"
#include "c3_le_audio_gatt.h"
#include "c3_sched_owner.h"
#include "c3_sync_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "sdkconfig.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>

#if CONFIG_BT_CTRL_MODEM_SLEEP
#error "Mode B replacement scheduler requires controller modem sleep disabled"
#endif

extern uintptr_t *r_ip_funcs_p;

static const char *TAG = "speaker_sched";

#define MODE_B_RX_RING_SLOTS    16u
#define MODE_B_PAIR_SLOTS       8u
#define MODE_B_MAX_FRAME_BYTES  155u
#define MODE_B_PAIR_MASK        ((UINT64_C(1) << 39) - 1u)
#define MODE_B_DEADLINE_US      16000LL

typedef enum {
    MODE_B_BIS_IDLE = 0u,
    MODE_B_BIS_ACQUIRING = 1u,
    MODE_B_BIS_RECEIVING = 2u,
    MODE_B_BIS_EXHAUSTED = 3u,
} mode_b_bis_state_t;

typedef struct {
    uint64_t counter;
    uint8_t bis;
    uint8_t length;
    uint8_t data[MODE_B_MAX_FRAME_BYTES];
} mode_b_rx_item_t;

typedef struct {
    uint64_t counter;
    int64_t first_seen_us;
    uint8_t mask;
    uint8_t length[2];
    uint8_t data[2][MODE_B_MAX_FRAME_BYTES];
} mode_b_pair_slot_t;

typedef struct {
    c3_bis_acquisition_t *acq;
    portMUX_TYPE *ctrl_lock;
    speaker_control_t *ctrl;
    bool bass_targeted;
    uint8_t slot;
    uint32_t broadcast_id;
    bool has_source;
    c3_broadcast_source_t source;
    uint32_t bis_sync;
    bool has_bcode;
} mode_b_job_t;

/* Fixed static storage in .dram0.bss (avoids bloating .data or DRAM limit). */
static c3_sched_owner_t s_sched_owner;
static c3_sched_route_capture_t s_scratch_routes;
static c3_sched_owner_idle_receipt_t s_scratch_receipt;

static StaticTask_t s_bis_tcb;
static StackType_t s_bis_stack[3584 / sizeof(StackType_t)];
static TaskHandle_t s_bis_task;

static mode_b_job_t s_job;
static atomic_uint s_bis_state = MODE_B_BIS_IDLE;
static atomic_bool s_bis_stop_req = false;
static atomic_bool s_stream_bound = false;
static atomic_bool s_lease_used = false;
static atomic_uint s_frame_bytes_cap = 0u;

static mode_b_rx_item_t s_rx_ring[MODE_B_RX_RING_SLOTS];
static atomic_uint s_rx_head;
static atomic_uint s_rx_tail;

static mode_b_pair_slot_t s_pair_slots[MODE_B_PAIR_SLOTS];
static uint64_t s_pair_next;
static bool s_pair_active;
static uint8_t s_pair_frame_bytes;

static unsigned IRAM_ATTR speaker_sched_finish_begin(void *ctx, c3_sched_finish_kind_t kind)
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

static void IRAM_ATTR speaker_sched_finish_end(void *ctx,
                                               c3_sched_finish_kind_t kind,
                                               unsigned token,
                                               c3_sched_finish_result_t result)
{
    (void)ctx;
    (void)result;
    if (kind != C3_FINISH_END || !token) {
        return;
    }
    c3_acl_epoch_transition_end();
    c3_acl_controller_rx_end_after(token);
}

bool speaker_sched_install(void)
{
    if (s_sched_owner.state == C3_SCHED_OWNER_INSTALLED) {
        return true;
    }

    bool idle_ok = false;
    for (unsigned attempt = 0u; attempt < 25u; ++attempt) {
        if (c3_sched_owner_capture_idle(&s_scratch_routes, &s_scratch_receipt, true)) {
            idle_ok = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20u));
    }
    if (!idle_ok) {
        ESP_LOGE(TAG,
                 "baseline idle check failed awake=%d cap=%d irq=%08lx/%08lx q=%u/%u/%u "
                 "hs=%d hus=%d roots=%d envs=%d",
                 s_scratch_receipt.awake, s_scratch_receipt.captured,
                 (unsigned long)s_scratch_receipt.irq_before,
                 (unsigned long)s_scratch_receipt.irq_after,
                 s_scratch_receipt.queue[0], s_scratch_receipt.queue[1], s_scratch_receipt.queue[2],
                 s_scratch_receipt.hs_disabled, s_scratch_receipt.hus_disabled,
                 s_scratch_receipt.roots_empty, s_scratch_receipt.envs_empty);
        return false;
    }

    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS);
    cfg.bis.is_node = c3_acl_controller_noop_is_node;
    cfg.bis.verify_callback = c3_acl_controller_noop_verify_callback;
    cfg.bis.verify_frame = c3_acl_controller_rx_verify_frame;
    cfg.finish.context = NULL;
    cfg.finish.begin = speaker_sched_finish_begin;
    cfg.finish.end = speaker_sched_finish_end;

    const bool prepared = c3_sched_owner_prepare(&s_sched_owner, &s_scratch_routes, &cfg);
    const bool installed = prepared && c3_sched_owner_install(&s_sched_owner);
    ESP_LOGI(TAG,
             "install prepared=%d installed=%d live_ok=%d table=%08lx->%08lx step=%u/%u",
             prepared, installed, s_sched_owner.live_table_verified,
             (unsigned long)s_sched_owner.baseline_copy.ip_table, (unsigned long)r_ip_funcs_p,
             (unsigned)s_sched_owner.bootstrap.step_started,
             (unsigned)s_sched_owner.bootstrap.step_completed);
    return installed && s_sched_owner.live_table_verified;
}

bool speaker_sched_is_installed(void)
{
    return s_sched_owner.state == C3_SCHED_OWNER_INSTALLED && s_sched_owner.live_table_verified;
}

bool speaker_sched_get_stats(uint32_t *adv,
                             uint32_t *aux_adv,
                             uint32_t *scan,
                             uint32_t *sync,
                             uint32_t *con,
                             uint32_t *bis,
                             bool *fault)
{
    if (s_sched_owner.state != C3_SCHED_OWNER_INSTALLED) {
        return false;
    }
    c3_sched_owner_stats_t stats = {0};
    if (!c3_sched_owner_get_stats(&s_sched_owner, &stats)) {
        return false;
    }
    if (adv) {
        *adv = stats.adv_inserts;
    }
    if (aux_adv) {
        *aux_adv = stats.aux_adv_inserts;
    }
    if (scan) {
        *scan = stats.scan_inserts;
    }
    if (sync) {
        *sync = stats.sync_inserts;
    }
    if (con) {
        *con = stats.con_inserts;
    }
    if (bis) {
        *bis = stats.bis_inserts;
    }
    if (fault) {
        *fault = stats.fault;
    }
    return true;
}

bool speaker_sched_bis_is_idle(void)
{
    return atomic_load_explicit(&s_bis_state, memory_order_acquire) == MODE_B_BIS_IDLE;
}

uint8_t speaker_sched_bis_state_code(void)
{
    return (uint8_t)atomic_load_explicit(&s_bis_state, memory_order_acquire);
}

void speaker_sched_bis_request_stop(void)
{
    atomic_store_explicit(&s_bis_stop_req, true, memory_order_release);
    c3_acl_controller_stream_request_stop();
}

static bool mode_b_rx_sink(uint8_t bis,
                           uint64_t counter,
                           const uint8_t *data,
                           unsigned length,
                           void *context)
{
    (void)context;
    unsigned cap = atomic_load_explicit(&s_frame_bytes_cap, memory_order_acquire);
    if (bis < 1u || bis > 2u || cap == 0u || cap > MODE_B_MAX_FRAME_BYTES) {
        return true;
    }
    if (length != 0u && (length != cap || !data)) {
        return true;
    }
    unsigned w = atomic_load_explicit(&s_rx_head, memory_order_relaxed);
    unsigned r = atomic_load_explicit(&s_rx_tail, memory_order_acquire);
    if ((w - r) >= MODE_B_RX_RING_SLOTS) {
        return true; /* Drop cleanly on backpressure without faulting the controller lease. */
    }
    mode_b_rx_item_t *item = &s_rx_ring[w % MODE_B_RX_RING_SLOTS];
    item->counter = counter & MODE_B_PAIR_MASK;
    item->bis = bis;
    item->length = (uint8_t)length;
    if (length > 0u) {
        memcpy(item->data, data, length);
    }
    atomic_store_explicit(&s_rx_head, w + 1u, memory_order_release);
    return true;
}

static void pair_window_reset(uint8_t frame_bytes)
{
    memset(s_pair_slots, 0, sizeof(s_pair_slots));
    s_pair_next = 0u;
    s_pair_active = false;
    s_pair_frame_bytes = frame_bytes;
}

static void pair_window_deliver_next(void)
{
    if (!s_pair_active) {
        return;
    }
    mode_b_pair_slot_t *slot = &s_pair_slots[s_pair_next % MODE_B_PAIR_SLOTS];
    c3_bis_receiver_frame_t frames[2] = {0};
    const uint8_t mask = (slot->counter == s_pair_next) ? slot->mask : 0u;
    for (unsigned ch = 0u; ch < 2u; ++ch) {
        frames[ch].event_counter = (uint16_t)s_pair_next;
        if ((mask & (1u << ch)) && slot->length[ch] == s_pair_frame_bytes) {
            frames[ch].valid = true;
            frames[ch].payload = slot->data[ch];
            frames[ch].length = slot->length[ch];
        } else {
            frames[ch].valid = false;
            frames[ch].payload = NULL;
            frames[ch].length = 0u;
        }
    }
    audio_output_deliver(frames, 2u);
    slot->mask = 0u;
    s_pair_next = (s_pair_next + 1u) & MODE_B_PAIR_MASK;
}

static void pair_window_drain_and_flush(int64_t now_us)
{
    unsigned r = atomic_load_explicit(&s_rx_tail, memory_order_relaxed);
    while (r != atomic_load_explicit(&s_rx_head, memory_order_acquire)) {
        const mode_b_rx_item_t *item = &s_rx_ring[r % MODE_B_RX_RING_SLOTS];
        if (item->length == s_pair_frame_bytes && item->length > 0u) {
            if (!s_pair_active) {
                s_pair_next = item->counter;
                s_pair_active = true;
            }
            uint64_t delta = (item->counter - s_pair_next) & MODE_B_PAIR_MASK;
            if (delta < (UINT64_C(1) << 38)) {
                while (delta >= MODE_B_PAIR_SLOTS) {
                    pair_window_deliver_next();
                    delta = (item->counter - s_pair_next) & MODE_B_PAIR_MASK;
                }
                mode_b_pair_slot_t *slot = &s_pair_slots[item->counter % MODE_B_PAIR_SLOTS];
                if (slot->mask == 0u || slot->counter != item->counter) {
                    slot->counter = item->counter;
                    slot->first_seen_us = now_us;
                    slot->mask = 0u;
                    slot->length[0] = 0u;
                    slot->length[1] = 0u;
                }
                const unsigned ch = item->bis - 1u;
                const uint8_t bit = (uint8_t)(1u << ch);
                if (!(slot->mask & bit)) {
                    memcpy(slot->data[ch], item->data, item->length);
                    slot->length[ch] = item->length;
                    slot->mask |= bit;
                }
            }
        }
        atomic_store_explicit(&s_rx_tail, ++r, memory_order_release);
    }

    for (unsigned burst = 0u; burst < 4u && s_pair_active; ++burst) {
        if (!audio_output_can_deliver()) {
            break;
        }
        mode_b_pair_slot_t *slot = &s_pair_slots[s_pair_next % MODE_B_PAIR_SLOTS];
        const bool same_counter = (slot->counter == s_pair_next);
        const bool both_ready = same_counter && (slot->mask == 3u);
        const bool timed_out = same_counter && (slot->mask != 0u) &&
            ((now_us - slot->first_seen_us) >= MODE_B_DEADLINE_US);
        if (both_ready || timed_out) {
            pair_window_deliver_next();
        } else {
            break;
        }
    }
}

static bool prepare_acq_for_start(c3_bis_acquisition_t *acq)
{
    if (acq->task.handle != NULL) {
        atomic_store_explicit(&acq->owner.reset_receipt, 0u, memory_order_relaxed);
        atomic_store_explicit(&acq->owner.reset_request, true, memory_order_release);
        for (unsigned i = 0u;
             i < 100u && atomic_load_explicit(&acq->owner.reset_receipt, memory_order_acquire) == 0u;
             ++i) {
            vTaskDelay(pdMS_TO_TICKS(10u));
        }
        if (atomic_load_explicit(&acq->owner.reset_receipt, memory_order_acquire) != 1u ||
            !c3_bis_acquisition_prepare_rescan(acq)) {
            return false;
        }
    }
    return c3_bis_acquisition_begin_ready(acq, NULL, NULL, NULL,
                                          BLE_OWN_ADDR_PUBLIC, true, 3000u) == 0;
}

static void finish_session_control(const mode_b_job_t *job, bool clear_state)
{
    bool clear_bass = false;
    uint8_t slot = 0u;
    portENTER_CRITICAL(job->ctrl_lock);
    speaker_control_on_session_complete(job->ctrl, esp_timer_get_time(), &clear_bass, &slot);
    portEXIT_CRITICAL(job->ctrl_lock);

    if (clear_state) {
        if (clear_bass) {
            c3_le_audio_gatt_set_bass_state(slot,
                                            C3_LE_AUDIO_BASS_PA_NOT_SYNCED,
                                            C3_LE_AUDIO_BASS_ENC_NONE,
                                            0u);
        }
    } else {
        c3_le_audio_gatt_set_bass_state(slot,
                                        C3_LE_AUDIO_BASS_PA_SYNCED,
                                        C3_LE_AUDIO_BASS_ENC_BCODE_REQ,
                                        0u);
    }
}

static void mode_b_bis_worker(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        const mode_b_job_t job = s_job;
        c3_bis_acquisition_t *acq = job.acq;
        atomic_store_explicit(&s_bis_stop_req, false, memory_order_release);

        if (!acq || !job.ctrl || !job.ctrl_lock || !speaker_sched_is_installed() ||
            atomic_load_explicit(&s_lease_used, memory_order_acquire)) {
            if (atomic_load_explicit(&s_lease_used, memory_order_acquire)) {
                atomic_store_explicit(&s_bis_state, MODE_B_BIS_EXHAUSTED, memory_order_release);
            } else {
                atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            }
            continue;
        }

        const bool sel_ok = job.bass_targeted
            ? c3_bis_receiver_select(job.broadcast_id, job.has_source ? &job.source : NULL)
            : c3_bis_receiver_select_first();
        if (!sel_ok || !prepare_acq_for_start(acq)) {
            ESP_LOGW(TAG, "Mode B acquisition startup failed (sel=%u)", (unsigned)sel_ok);
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        c3_biginfo_t info = {0};
        c3_bis_plan_t plan = {0};
        c3_bis_rx_candidate_t candidate = {0};
        bool acquired = false;
        while (!atomic_load_explicit(&s_bis_stop_req, memory_order_acquire)) {
            if (c3_bis_acquisition_selected(acq, &info, &plan, &candidate)) {
                acquired = true;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(20u));
        }

        if (!acquired) {
            (void)c3_bis_acquisition_cancel_owned(acq);
            c3_bis_receiver_finish(true);
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        speaker_big_decision_t dec;
        portENTER_CRITICAL(job.ctrl_lock);
        speaker_control_resolve_biginfo(job.ctrl, info.num_bis, false, &dec);
        portEXIT_CRITICAL(job.ctrl_lock);

        if (dec.action == SPEAKER_BIG_NEED_BCODE) {
            ESP_LOGI(TAG, "Encrypted broadcast requires Broadcast_Code");
            (void)c3_bis_acquisition_cancel_owned(acq);
            c3_bis_receiver_finish(true);
            finish_session_control(&job, false);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        c3_bis_profile_t dual_profiles[2] = {0};
        const bool profile_ok = (dec.action == SPEAKER_BIG_SYNC) &&
            (info.num_bis == 2u) &&
            !dec.encrypted &&
            (info.iso_interval == 8u) &&
            (info.sdu_interval_us == 10000u) &&
            c3_bis_profile_dual_select(&info, &candidate, MODE_B_MAX_FRAME_BYTES, dual_profiles) &&
            (dual_profiles[0].frame_bytes <= MODE_B_MAX_FRAME_BYTES);
        if (!profile_ok) {
            ESP_LOGW(TAG,
                     "Mode B unsupported BIS profile (action=%u num_bis=%u enc=%u itvl=%u sdu=%lu)",
                     (unsigned)dec.action, (unsigned)info.num_bis, (unsigned)dec.encrypted,
                     (unsigned)info.iso_interval, (unsigned long)info.sdu_interval_us);
            (void)c3_bis_acquisition_cancel_owned(acq);
            c3_bis_receiver_finish(true);
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        const bool canceled = c3_bis_acquisition_cancel_owned(acq);
        c3_bis_receiver_finish(true);
        if (canceled) {
            (void)c3_sync_probe_get_bis_candidate(&info, &plan);
        }

        const uint16_t frame_bytes = dual_profiles[0].frame_bytes;
        if (!canceled || audio_output_prepare(&dual_profiles[0], 2u) != ESP_OK) {
            ESP_LOGE(TAG, "Mode B audio/acquisition handoff failed canceled=%u", (unsigned)canceled);
            audio_output_finish();
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        atomic_store_explicit(&s_rx_head, 0u, memory_order_relaxed);
        atomic_store_explicit(&s_rx_tail, 0u, memory_order_relaxed);
        pair_window_reset((uint8_t)frame_bytes);
        atomic_store_explicit(&s_frame_bytes_cap, frame_bytes, memory_order_release);

        if (!atomic_load_explicit(&s_stream_bound, memory_order_acquire)) {
            if (!c3_acl_controller_stream_bind(mode_b_rx_sink, NULL)) {
                ESP_LOGE(TAG, "Mode B failed to bind controller stream sink");
                audio_output_finish();
                finish_session_control(&job, true);
                atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
                continue;
            }
            atomic_store_explicit(&s_stream_bound, true, memory_order_release);
        }

        if (!c3_acl_controller_rx_set_frame_bytes(frame_bytes) ||
            !c3_acl_controller_rx_source_set(&info, &plan)) {
            ESP_LOGE(TAG, "Mode B failed to configure controller BIS source");
            audio_output_finish();
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        atomic_store_explicit(&s_lease_used, true, memory_order_release);

        bool lease_ready = false;
        for (unsigned w = 0u; w < 400u; ++w) {
            if (c3_acl_controller_noop_lease_ready()) {
                lease_ready = true;
                break;
            }
            if (atomic_load_explicit(&s_bis_stop_req, memory_order_acquire)) {
                c3_acl_controller_stream_request_stop();
            }
            vTaskDelay(pdMS_TO_TICKS(5u));
        }

        if (job.bass_targeted && lease_ready) {
            uint8_t resolved_cnt = 0u;
            const uint32_t effective_bis = c3_le_audio_bass_resolve_bis_bitfield(
                job.bis_sync, 2u, 2u, &resolved_cnt);
            portENTER_CRITICAL(job.ctrl_lock);
            speaker_control_mark_bass_started(job.ctrl, effective_bis);
            portEXIT_CRITICAL(job.ctrl_lock);
            c3_le_audio_gatt_set_bass_state(job.slot,
                                            C3_LE_AUDIO_BASS_PA_SYNCED,
                                            C3_LE_AUDIO_BASS_ENC_NONE,
                                            effective_bis);
        }

        atomic_store_explicit(&s_bis_state, MODE_B_BIS_RECEIVING, memory_order_release);
        ESP_LOGI(TAG, "Mode B concurrent BIS playback active (frame=%uB)", (unsigned)frame_bytes);

        bool clean = false;
        while (!c3_acl_controller_stream_done(&clean)) {
            if (atomic_load_explicit(&s_bis_stop_req, memory_order_acquire)) {
                c3_acl_controller_stream_request_stop();
            }
            pair_window_drain_and_flush(esp_timer_get_time());
            vTaskDelay(1);
        }
        pair_window_drain_and_flush(esp_timer_get_time());
        audio_output_finish();

        uint32_t adv = 0u, aux_adv = 0u, scan = 0u, sync = 0u, con = 0u, bis = 0u;
        bool fault = false;
        if (speaker_sched_get_stats(&adv, &aux_adv, &scan, &sync, &con, &bis, &fault)) {
            ESP_LOGI(TAG,
                     "Mode B BIS ended clean=%u sched adv=%lu aux=%lu scan=%lu sync=%lu con=%lu bis=%lu fault=%u",
                     (unsigned)clean, (unsigned long)adv, (unsigned long)aux_adv,
                     (unsigned long)scan, (unsigned long)sync, (unsigned long)con,
                     (unsigned long)bis, (unsigned)fault);
        }

        finish_session_control(&job, true);
        atomic_store_explicit(&s_bis_state, MODE_B_BIS_EXHAUSTED, memory_order_release);
    }
}

bool speaker_sched_bis_start(c3_bis_acquisition_t *acq,
                             portMUX_TYPE *ctrl_lock,
                             speaker_control_t *ctrl,
                             bool bass_targeted,
                             uint8_t slot,
                             uint32_t broadcast_id,
                             const c3_broadcast_source_t *source,
                             uint32_t bis_sync,
                             bool has_bcode)
{
    (void)has_bcode;
    if (!acq || !ctrl_lock || !ctrl || !speaker_sched_is_installed()) {
        return false;
    }
    if (atomic_load_explicit(&s_lease_used, memory_order_acquire)) {
        ESP_LOGW(TAG, "Mode B one-shot BIS controller lease already consumed this boot");
        atomic_store_explicit(&s_bis_state, MODE_B_BIS_EXHAUSTED, memory_order_release);
        return false;
    }

    unsigned expected = MODE_B_BIS_IDLE;
    if (!atomic_compare_exchange_strong_explicit(&s_bis_state, &expected,
                                                 MODE_B_BIS_ACQUIRING,
                                                 memory_order_acq_rel,
                                                 memory_order_acquire)) {
        return false;
    }

    if (!s_bis_task) {
        s_bis_task = xTaskCreateStatic(mode_b_bis_worker, "mode_b_bis",
                                       sizeof(s_bis_stack) / sizeof(StackType_t),
                                       NULL, 4, s_bis_stack, &s_bis_tcb);
        if (!s_bis_task) {
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            return false;
        }
    }

    s_job = (mode_b_job_t){
        .acq = acq,
        .ctrl_lock = ctrl_lock,
        .ctrl = ctrl,
        .bass_targeted = bass_targeted,
        .slot = slot,
        .broadcast_id = broadcast_id,
        .has_source = (source != NULL),
        .bis_sync = bis_sync,
        .has_bcode = has_bcode,
    };
    if (source) {
        s_job.source = *source;
    }
    xTaskNotifyGive(s_bis_task);
    return true;
}

#endif
