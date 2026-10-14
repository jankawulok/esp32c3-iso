#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Task-side stop decision only. No radio mutation/retirement or logging.
 * Times share esp_timer microsecond domain. Silence is local recovery policy,
 * not a Bluetooth Core timeout. Zero silence_ms disables that policy. */
typedef enum {
    C3_BIS_RX_CONTINUE, C3_BIS_RX_STOP_APPLICATION,
    C3_BIS_RX_STOP_TERMINATION, C3_BIS_RX_STOP_MAP,
    C3_BIS_RX_STOP_SILENCE, C3_BIS_RX_STOP_CLOCK
} c3_bis_rx_stop_reason_t;
typedef struct {
    bool application_stop, terminated, map_fault;
    int64_t begin_us, now_us, last_audio_us;
    uint32_t silence_ms;
} c3_bis_rx_policy_input_t;
c3_bis_rx_stop_reason_t c3_bis_rx_policy(const c3_bis_rx_policy_input_t *);

#include "c3_big_control_watch.h"
/* Task-owned control supervision. Does not mutate radio state or log.
 * NULL watch disables control supervision. The receipt tells the owner when
 * its existing map-failure/retirement path is required. */
typedef struct {
    c3_bis_rx_stop_reason_t reason;
    bool control_fault;
} c3_bis_rx_supervision_t;
c3_bis_rx_supervision_t c3_bis_rx_supervise(
    const c3_bis_rx_policy_input_t *input,
    c3_big_control_watch_t *watch, uint16_t event_counter);
