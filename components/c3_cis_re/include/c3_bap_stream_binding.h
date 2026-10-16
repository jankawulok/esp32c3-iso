#pragma once
#include "c3_bap_sink_state.h"
#include "freertos/FreeRTOS.h"
/* Experimental source-port bridge, not official BAP sink entry points. Fixed
 * storage, one normal owner task; zero-initialize once and retain its address.
 * No callbacks may mutate/free binding/sink/stream/ops or reenter these methods.
 * Receive payload/info are borrowed only for callback duration. */
typedef struct c3_bap_stream_binding c3_bap_stream_binding_t;
typedef struct {
    esp_ble_iso_chan_t channel; /* Own first-member layout; never a vendor ABI. */
    c3_bap_stream_binding_t *owner;
    uint8_t index;
    esp_ble_iso_chan_io_qos_t rx;
    esp_ble_iso_chan_qos_t iso_qos;
    esp_ble_audio_codec_cfg_t codec;
    esp_ble_audio_bap_qos_cfg_t qos;
    uint8_t codec_data[19]; /* Public LC3 configuration LTV, one frame block. */
    esp_ble_audio_bap_stream_t *stream;
    esp_ble_audio_codec_cfg_t *saved_codec;
    esp_ble_audio_bap_qos_cfg_t *saved_qos;
} c3_bap_stream_slot_t;
struct c3_bap_stream_binding {
    c3_bap_sink_state_t *sink;
    TaskHandle_t task;
    uint32_t generation;
    bool in_use,accepted,in_callback;
    uint8_t count,connected_mask,started_mask,stopped_mask;
    esp_err_t error;
    esp_ble_iso_big_t *big;
    c3_bap_stream_slot_t slots[2];
    esp_ble_iso_chan_t *channels[2];
    esp_ble_iso_big_sync_param_t request;
};
/* After state select, before arming local handoff. Mutates stream codec_cfg/qos/
 * iso only after validation; restores original pointers at successful release.
 * Does not fabricate opaque stream ep/group objects. */
esp_err_t c3_bap_stream_binding_prepare(c3_bap_stream_binding_t *,
    c3_bap_sink_state_t *,uint32_t generation,uint16_t sync_timeout);
/* Requires the native relay already prepared with this PA handle published.
 * Calls official BIG sync; does not perform acquisition/handoff itself. */
esp_err_t c3_bap_stream_binding_sync(c3_bap_stream_binding_t *);
#include "c3_bis_acquisition_handoff.h"
/* After accepted sync, reuse owned PA release/drain/reset gates. before_release
 * must be NULL; after_release/after_refresh and acl_idle retain caller context.
 * Caller has already established source identity and published the PA handle.
 * Failure retains binding/sink/accepted BIG for explicit normal retirement.
 * Success prepares the handoff, not RX jobs; existing profile/start gates follow. */
bool c3_bap_stream_binding_handoff(c3_bap_stream_binding_t *,
    const c3_bis_acquisition_handoff_t *,c3_biginfo_t *,c3_bis_plan_t *,
    c3_bis_rx_candidate_t *,c3_bis_acquisition_handoff_result_t *);
/* After confirmed backend cleanup AND native detach. Accepted sync must have
 * completed each channel's disconnected callback, including pending cancellation.
 * A false receipt or any outstanding channel retains all storage/state.
 * On success restores stream pointers and retires sink state. */
esp_err_t c3_bap_stream_binding_release(c3_bap_stream_binding_t *,bool clean);
