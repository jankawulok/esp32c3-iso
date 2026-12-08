#include "speaker_sched.h"

#if AURACAST_SPEAKER_REPLACEMENT_SCHED

#include "audio_output.h"
#include "speaker_stream_pair.h"
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_bis_crypto.h"
#include "c3_bis_profile.h"
#include "c3_bis_receiver.h"
#include "c3_bis_sdu_view.h"
#include "c3_le_audio_gatt.h"
#if C3_SCHED_V3
#include "c3_rt_sched.h"
#else
#include "c3_sched_owner.h"
#endif
#include "c3_sync_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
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
#define MODE_B_MAX_FRAME_BYTES  SPEAKER_PAIR_MAX_BYTES
#define MODE_B_MAX_ENC_PLAIN    (MODE_B_MAX_FRAME_BYTES - 4u)
#define MODE_B_BAD_CODE_FAILS   10u

typedef enum {
    MODE_B_BIS_IDLE = 0u,
    MODE_B_BIS_ACQUIRING = 1u,
    MODE_B_BIS_RECEIVING = 2u,
    MODE_B_BIS_EXHAUSTED = 3u,
} mode_b_bis_state_t;

typedef struct {
    uint64_t counter;
    uint8_t bis;
    uint16_t length;
    uint8_t data[MODE_B_MAX_FRAME_BYTES];
} mode_b_rx_item_t;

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
#if !C3_SCHED_V3
static c3_sched_owner_t s_sched_owner;
static c3_sched_owner_idle_receipt_t s_scratch_receipt;
#endif

static StaticTask_t s_bis_tcb;
static StackType_t s_bis_stack[3584 / sizeof(StackType_t)];
static TaskHandle_t s_bis_task;

static mode_b_job_t s_job;
static atomic_uint s_bis_state = MODE_B_BIS_IDLE;
static atomic_bool s_bis_stop_req = false;
static atomic_bool s_stream_bound = false;
static atomic_uint s_frame_bytes_cap = 0u;

static atomic_uint s_rx_head;
static atomic_uint s_rx_tail;

static union {
#if !C3_SCHED_V3
    c3_sched_route_capture_t scratch_routes;
#endif
    struct {
        mode_b_rx_item_t rx_ring[MODE_B_RX_RING_SLOTS];
        speaker_stream_pair_t pair_window;
    } stream;
} s_sched_mem;

#if C3_SCHED_V3
static unsigned IRAM_ATTR speaker_rt_begin(void)
{
    unsigned token = c3_acl_controller_rx_end_before();
    if (token) c3_acl_epoch_transition_begin();
    return token;
}

static void IRAM_ATTR speaker_rt_end(unsigned token)
{
    if (token) {
        c3_acl_epoch_transition_end();
        c3_acl_controller_rx_end_after(token);
    }
}

bool speaker_sched_install(void)
{
    return speaker_sched_is_installed() || c3_rt_sched_activate(speaker_rt_begin, speaker_rt_end);
}

bool speaker_sched_is_installed(void)
{
    const c3_rt_sched_t *s = c3_rt_sched_state();
    return s->active && !s->fault && (uintptr_t)r_ip_funcs_p == (uintptr_t)s->table;
}

bool speaker_sched_get_stats(uint32_t *adv, uint32_t *aux, uint32_t *scan,
                             uint32_t *sync, uint32_t *con, uint32_t *bis, bool *fault)
{
    const c3_rt_sched_t *s = c3_rt_sched_state();
    if (!s->active) return false;
    if (adv) *adv = s->accepted[C3_RT_ADV];
    if (aux) *aux = s->accepted[C3_RT_AUX];
    if (scan) *scan = s->accepted[C3_RT_SCAN];
    if (sync) *sync = s->accepted[C3_RT_SYNC];
    if (con) *con = s->accepted[C3_RT_ACL];
    if (bis) *bis = s->accepted[C3_RT_BIS];
    if (fault) *fault = s->fault;
    return true;
}
#else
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
        if (c3_sched_owner_capture_idle(&s_sched_mem.scratch_routes, &s_scratch_receipt, true)) {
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

    const bool prepared = c3_sched_owner_prepare(&s_sched_owner, &s_sched_mem.scratch_routes, &cfg);
    const bool installed = prepared && c3_sched_owner_install(&s_sched_owner);
    ESP_LOGI(TAG,
             "install prepared=%d installed=%d live_ok=%d table=%08lx->%08lx step=%u/%u free_heap=%lu",
             prepared, installed, s_sched_owner.live_table_verified,
             (unsigned long)s_sched_owner.baseline_copy.ip_table, (unsigned long)r_ip_funcs_p,
             (unsigned)s_sched_owner.bootstrap.step_started,
             (unsigned)s_sched_owner.bootstrap.step_completed,
             (unsigned long)esp_get_free_heap_size());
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

#endif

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
    mode_b_rx_item_t *item = &s_sched_mem.stream.rx_ring[w % MODE_B_RX_RING_SLOTS];
    item->counter = counter & SPEAKER_PAIR_MASK;
    item->bis = bis;
    item->length = (uint16_t)length;
    if (length > 0u) {
        memcpy(item->data, data, length);
    }
    atomic_store_explicit(&s_rx_head, w + 1u, memory_order_release);
    if (s_bis_task) {
        xTaskNotifyGive(s_bis_task);
    }
    return true;
}

static void drain_rx_ring_and_flush(int64_t now_us)
{
    unsigned r = atomic_load_explicit(&s_rx_tail, memory_order_relaxed);
    while (r != atomic_load_explicit(&s_rx_head, memory_order_acquire)) {
        const mode_b_rx_item_t *item = &s_sched_mem.stream.rx_ring[r % MODE_B_RX_RING_SLOTS];
        speaker_stream_pair_offer(&s_sched_mem.stream.pair_window,
                                  item->bis,
                                  item->counter,
                                  item->length ? item->data : NULL,
                                  item->length,
                                  now_us,
                                  audio_output_can_deliver,
                                  audio_output_deliver);
        atomic_store_explicit(&s_rx_tail, ++r, memory_order_release);
    }
    speaker_stream_pair_flush(&s_sched_mem.stream.pair_window,
                              now_us,
                              audio_output_can_deliver,
                              audio_output_deliver);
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

        if (!acq || !job.ctrl || !job.ctrl_lock || !speaker_sched_is_installed()) {
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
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
        c3_biginfo_security_t sec = {0};
        bool acquired = false;
        while (!atomic_load_explicit(&s_bis_stop_req, memory_order_acquire)) {
            if (c3_bis_acquisition_selected_security(acq, &info, &plan, &candidate, &sec)) {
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
        speaker_control_resolve_biginfo(job.ctrl, info.num_bis, sec.encrypted, &dec);
        portEXIT_CRITICAL(job.ctrl_lock);

        if (dec.action == SPEAKER_BIG_NEED_BCODE) {
            ESP_LOGI(TAG, "Encrypted broadcast requires Broadcast_Code");
            (void)c3_bis_acquisition_cancel_owned(acq);
            c3_bis_receiver_finish(true);
            finish_session_control(&job, false);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        const unsigned max_plain = dec.encrypted ? MODE_B_MAX_ENC_PLAIN : MODE_B_MAX_FRAME_BYTES;
        c3_bis_profile_t active_profile = {0};
        uint8_t stream_channels = 0u;
        uint8_t single_bis = 1u;
        bool profile_ok = (dec.action == SPEAKER_BIG_SYNC) &&
            (info.num_bis >= 1u && info.num_bis <= 2u) &&
            (info.iso_interval == 8u) &&
            (info.sdu_interval_us == 10000u);

        if (profile_ok && dec.num_bis == 2u) {
            c3_bis_profile_t dual_profiles[2] = {0};
            profile_ok = c3_bis_profile_dual_select(&info, &candidate, max_plain, dual_profiles);
            if (profile_ok) {
                active_profile = dual_profiles[0];
                stream_channels = 2u;
                single_bis = 1u;
            }
        } else if (profile_ok && dec.num_bis == 1u) {
            single_bis = ((dec.bis_bitfield & 0x02u) && !(dec.bis_bitfield & 0x01u)) ? 2u : 1u;
            profile_ok = c3_bis_rx_candidate_select(&candidate, single_bis) &&
                c3_bis_plan_reselect(&info, &plan, single_bis) &&
                c3_bis_profile_select(&info, &candidate.base, max_plain, &active_profile);
            if (profile_ok) {
                stream_channels = 1u;
            }
        } else {
            profile_ok = false;
        }

        if (!profile_ok || active_profile.sdu_bytes == 0u || active_profile.sdu_bytes > max_plain) {
            ESP_LOGW(TAG,
                     "Mode B unsupported BIS profile (action=%u num_bis=%u dec_bis=%u enc=%u itvl=%u sdu=%lu)",
                     (unsigned)dec.action, (unsigned)info.num_bis, (unsigned)dec.num_bis,
                     (unsigned)dec.encrypted, (unsigned)info.iso_interval,
                     (unsigned long)info.sdu_interval_us);
            (void)c3_bis_acquisition_cancel_owned(acq);
            c3_bis_receiver_finish(true);
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        const bool canceled = c3_bis_acquisition_cancel_owned(acq);
        c3_bis_receiver_finish(true);
        bool refreshed = canceled && c3_sync_probe_get_bis_candidate_security(&info, &plan, &sec);
        if (refreshed && stream_channels == 1u) {
            refreshed = c3_bis_plan_reselect(&info, &plan, single_bis);
        }

        const uint16_t sdu_bytes = active_profile.sdu_bytes;
        if (!refreshed || audio_output_prepare(&active_profile, stream_channels) != ESP_OK) {
            ESP_LOGE(TAG, "Mode B audio/acquisition handoff failed canceled=%u refreshed=%u",
                     (unsigned)canceled, (unsigned)refreshed);
            audio_output_finish();
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        atomic_store_explicit(&s_rx_head, 0u, memory_order_relaxed);
        atomic_store_explicit(&s_rx_tail, 0u, memory_order_relaxed);
        speaker_stream_pair_reset(&s_sched_mem.stream.pair_window, stream_channels, single_bis, sdu_bytes);
        atomic_store_explicit(&s_frame_bytes_cap, sdu_bytes, memory_order_release);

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

        c3_acl_controller_rx_clear_crypto();
        if (dec.encrypted) {
            uint32_t bis_aa[2] = {0u, 0u};
            uint32_t unused_crc = 0u;
            bool aa_ok = true;
            if (stream_channels == 2u) {
                aa_ok = c3_biginfo_radio_parameters(info.seed_access_address, info.base_crc_init,
                                                    1u, &bis_aa[0], &unused_crc) &&
                        c3_biginfo_radio_parameters(info.seed_access_address, info.base_crc_init,
                                                    2u, &bis_aa[1], &unused_crc);
            } else {
                aa_ok = c3_biginfo_radio_parameters(info.seed_access_address, info.base_crc_init,
                                                    single_bis, &bis_aa[single_bis - 1u], &unused_crc);
            }
            if (!aa_ok || !c3_acl_controller_rx_set_crypto(dec.bcode, &sec, bis_aa)) {
                ESP_LOGE(TAG, "Mode B failed to initialize BIS crypto");
                c3_acl_controller_rx_clear_crypto();
                audio_output_finish();
                finish_session_control(&job, true);
                atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
                continue;
            }
        }

        if (!c3_acl_controller_rx_set_frame_bytes(sdu_bytes) ||
            !c3_acl_controller_rx_source_set_count(&info, &plan, stream_channels)) {
            ESP_LOGE(TAG, "Mode B failed to configure controller BIS source");
            c3_acl_controller_rx_clear_crypto();
            audio_output_finish();
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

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

        if (!lease_ready) {
            ESP_LOGE(TAG, "Mode B standalone lease timeout");
            c3_sync_probe_log_manager_states();
            c3_acl_controller_rx_clear_crypto();
            audio_output_finish();
            finish_session_control(&job, true);
            atomic_store_explicit(&s_bis_state, MODE_B_BIS_IDLE, memory_order_release);
            continue;
        }

        if (job.bass_targeted) {
            portENTER_CRITICAL(job.ctrl_lock);
            speaker_control_mark_bass_started(job.ctrl, dec.bis_bitfield);
            portEXIT_CRITICAL(job.ctrl_lock);
            c3_le_audio_gatt_set_bass_state(
                job.slot,
                C3_LE_AUDIO_BASS_PA_SYNCED,
                dec.encrypted ? C3_LE_AUDIO_BASS_ENC_DECRYPTING : C3_LE_AUDIO_BASS_ENC_NONE,
                dec.bis_bitfield);
        }

        atomic_store_explicit(&s_bis_state, MODE_B_BIS_RECEIVING, memory_order_release);
        ESP_LOGI(TAG, "Mode B concurrent BIS active (bis=%u ch=%u sdu=%uB enc=%u)",
                 (unsigned)single_bis, (unsigned)stream_channels,
                 (unsigned)sdu_bytes, (unsigned)dec.encrypted);

        bool clean = false;
        bool bad_code_detected = false;
        int64_t next_health_us = esp_timer_get_time() + 1000000LL;
        while (!c3_acl_controller_stream_done(&clean)) {
            if (atomic_load_explicit(&s_bis_stop_req, memory_order_acquire)) {
                c3_acl_controller_stream_request_stop();
            }
            const int64_t loop_now = esp_timer_get_time();
            drain_rx_ring_and_flush(loop_now);
            if (loop_now >= next_health_us) {
                next_health_us = loop_now + 1000000LL;
                int32_t ppm = 0;
                if (c3_acl_controller_rx_clock_ppm(&ppm)) {
                    audio_output_set_rate_ppm(ppm);
                }
                audio_output_check_health();
            }
            if (dec.encrypted && !bad_code_detected) {
                uint32_t valid_frames = 0u, plc_frames = 0u, dec_err = 0u;
                audio_output_get_stats(&valid_frames, &plc_frames, &dec_err);
                (void)plc_frames;
                (void)dec_err;
                if (valid_frames == 0u &&
                    c3_acl_controller_rx_crypto_failures() >= MODE_B_BAD_CODE_FAILS) {
                    bad_code_detected = true;
                    ESP_LOGW(TAG, "Broadcast_Code MIC verification failed; stopping BIS");
                    c3_acl_controller_stream_request_stop();
                }
            }
            (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2u));
        }
        drain_rx_ring_and_flush(esp_timer_get_time());
        c3_acl_controller_rx_clear_crypto();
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

        if (bad_code_detected && job.bass_targeted) {
            bool clear_bass = false;
            uint8_t slot = 0u;
            portENTER_CRITICAL(job.ctrl_lock);
            speaker_control_on_session_complete(job.ctrl, esp_timer_get_time(), &clear_bass, &slot);
            portEXIT_CRITICAL(job.ctrl_lock);
            (void)clear_bass;
            c3_le_audio_gatt_set_bass_bad_code(slot, dec.bcode);
        } else {
            finish_session_control(&job, true);
        }

        const bool reusable = clean && c3_acl_controller_stream_reset_for_next();
        if (!reusable) {
            c3_acl_controller_noop_drain();
            uint32_t nd[6] = {0}, rd[6] = {0}, f0[4] = {0};
            c3_acl_controller_noop_get_diag(nd);
            c3_acl_controller_rx_get_diag(rd);
            c3_acl_controller_noop_get_fault_slot0(f0);
            ESP_LOGW(TAG,
                     "Mode B fault diag noop=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                     "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                     " rx=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                     "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                     " f0=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32,
                     nd[0], nd[1], nd[2], nd[3], nd[4], nd[5],
                     rd[0], rd[1], rd[2], rd[3], rd[4], rd[5],
                     f0[0], f0[1], f0[2], f0[3]);
            ESP_LOGW(TAG, "Mode B controller lease cannot rearm (clean=%u); keeping safe exhaustion",
                     (unsigned)clean);
        }
        atomic_store_explicit(&s_bis_state,
                              reusable ? MODE_B_BIS_IDLE : MODE_B_BIS_EXHAUSTED,
                              memory_order_release);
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
    if (!acq || !ctrl_lock || !ctrl || !speaker_sched_is_installed()) {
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
                                       NULL, 6, s_bis_stack, &s_bis_tcb);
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
