#pragma once
#include "esp_ble_audio_bap_api.h"
#include "c3_bap_rx_contract.h"
#include "c3_bis_profile.h"
#include "c3_broadcast_select.h"
/* Experimental source-port foundation, NOT an implementation of official BAP
 * sink functions. One normal task owns all calls and reads; no callbacks, heap,
 * stock PA objects, controller writes or fabricated opaque BAP objects.
 * Zero-initialize once and retain address/lifetime through failed retirement.
 * Every asynchronous receipt carries the generation returned by open, captured
 * when queued/issued (never substituted with the current generation at delivery).
 * Treat fields as read-only outside these helpers. */
typedef enum {
    C3_BAP_SINK_EMPTY,C3_BAP_SINK_PA,C3_BAP_SINK_READY,
    C3_BAP_SINK_PENDING,C3_BAP_SINK_ACTIVE,C3_BAP_SINK_STOPPING,C3_BAP_SINK_RETIRED
} c3_bap_sink_phase_t;
typedef struct {
    c3_bap_sink_phase_t phase;
    uint32_t generation,broadcast_id;
    uint16_t pa_handle;
    c3_broadcast_source_t source;
    bool pa_active,handoff_armed;
    c3_bis_rx_candidate_t metadata;
    uint32_t available_bap_mask;
    c3_bap_rx_selection_t selection;
    c3_bis_profile_t profiles[2];
    /* Borrowed, distinct/address-stable objects. This layer does not modify
     * their group/ep/iso fields or emit stream callbacks. Keep until retirement. */
    esp_ble_audio_bap_stream_t *streams[2];
} c3_bap_sink_state_t;
esp_err_t c3_bap_sink_open(c3_bap_sink_state_t *,const c3_broadcast_source_t *,
    uint32_t broadcast_id,uint16_t established_pa_handle,uint32_t *generation);
/* Parsed BASE/BIGInfo from the selected source, not untrusted raw wire structs.
 * Revalidates admitted profiles. Caller must match source before offering. */
esp_err_t c3_bap_sink_offer(c3_bap_sink_state_t *,uint32_t generation,uint16_t pa_handle,
    const c3_bis_rx_candidate_t *);
/* Owner-side event envelope. Capture identity/generation when producing an
 * event, not when draining it. Metadata is borrowed only during dispatch;
 * asynchronous queues must own their candidate copy separately. */
typedef enum {
    C3_BAP_SINK_EVENT_METADATA,
    C3_BAP_SINK_EVENT_PA_LOST,
    C3_BAP_SINK_EVENT_HANDOFF_RELEASED
} c3_bap_sink_event_kind_t;
typedef struct {
    c3_bap_sink_event_kind_t kind;
    uint32_t generation,broadcast_id;
    uint16_t pa_handle;
    c3_broadcast_source_t source;
    const c3_bis_rx_candidate_t *metadata;
} c3_bap_sink_event_t;
/* HANDOFF_RELEASED requires the successful owned acquisition release receipt;
 * it is not a translation of a generic PA-lost notification or HCI reason.
 * All rejected events leave sink state unchanged. No callback dispatch here. */
esp_err_t c3_bap_sink_dispatch(c3_bap_sink_state_t *,const c3_bap_sink_event_t *);
esp_err_t c3_bap_sink_select(c3_bap_sink_state_t *,uint32_t generation,
    uint32_t requested_bap_mask,esp_ble_audio_bap_stream_t *const streams[],uint8_t capacity);
esp_err_t c3_bap_sink_arm_handoff(c3_bap_sink_state_t *,uint32_t generation);
/* Final drained snapshot after confirmed local PA release, before radio start.
 * Transport must be unchanged/non-older and selected BASE configurations must
 * match exactly. Dynamic anchor offsets/map/count may advance. No rebinding. */
esp_err_t c3_bap_sink_refresh_released(c3_bap_sink_state_t *,uint32_t generation,
    const c3_bis_rx_candidate_t *);
/* handoff=true only for a positively identified completion of our armed local
 * PA terminate. Never infer it solely from an HCI reason. Real PA loss requests
 * stop and retains all state; planned handoff retains readiness/selection. */
esp_err_t c3_bap_sink_pa_end(c3_bap_sink_state_t *,uint32_t generation,
    uint16_t pa_handle,bool handoff);
esp_err_t c3_bap_sink_connected(c3_bap_sink_state_t *,uint32_t generation);
esp_err_t c3_bap_sink_stop(c3_bap_sink_state_t *,uint32_t generation);
/* Only after caller quiesces callbacks and confirms radio/ISO/output retirement.
 * A failed receipt retains state, stream pointers and generation for diagnosis.
 * This model cannot independently verify that receipt. No forced reset API. */
esp_err_t c3_bap_sink_retire(c3_bap_sink_state_t *,uint32_t generation,bool clean);
