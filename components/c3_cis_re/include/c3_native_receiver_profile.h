#pragma once
#include "c3_native_receiver.h"
#include "c3_bis_rx_loop.h"
/* Owner-task cold preparation after accepted BIG request and PA handoff.
 * No codec or RX start. Profile output commits only on complete success.
 * ADMISSION failure precedes radio preparation. For later stages,
 * radio/native backing may have changed before failure: retain it and stage;
 * never infer that a failed call rolls controller state back. */
typedef enum {
    C3_NATIVE_PROFILE_ARGUMENT, C3_NATIVE_PROFILE_RADIO,
    C3_NATIVE_PROFILE_TRANSPORT, C3_NATIVE_PROFILE_READY,
    C3_NATIVE_PROFILE_ADMISSION
} c3_native_profile_stage_t;
typedef struct {
    c3_native_profile_stage_t stage;
    c3_bis_rx_prepare_stage_t radio_stage;
} c3_native_profile_result_t;
esp_err_t c3_native_receiver_prepare_profile(const c3_biginfo_t *,
    const c3_bis_plan_t *,const c3_base_selection_t *,c3_bis_profile_t *,
    c3_native_profile_result_t *);

/* Select the official requested BIS and admit both-channel BASE restrictions
 * before any radio backing writes. Plan/candidate/profile commit on success;
 * a later radio/transport failure still retains its backing and receipt. */
esp_err_t c3_native_receiver_prepare_candidate(const c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *,c3_bis_profile_t *,c3_native_profile_result_t *);
