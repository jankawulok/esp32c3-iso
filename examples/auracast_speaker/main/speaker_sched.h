#pragma once

#include "c3_bis_acquisition.h"
#include "speaker_control.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if AURACAST_SPEAKER_REPLACEMENT_SCHED

bool speaker_sched_install(void);
bool speaker_sched_is_installed(void);
bool speaker_sched_get_stats(uint32_t *adv,
                             uint32_t *aux_adv,
                             uint32_t *scan,
                             uint32_t *sync,
                             uint32_t *con,
                             uint32_t *bis,
                             bool *fault);
bool speaker_sched_bis_is_idle(void);
uint8_t speaker_sched_bis_state_code(void);
bool speaker_sched_bis_start(c3_bis_acquisition_t *acq,
                             portMUX_TYPE *ctrl_lock,
                             speaker_control_t *ctrl,
                             bool bass_targeted,
                             uint8_t slot,
                             uint32_t broadcast_id,
                             const c3_broadcast_source_t *source,
                             uint32_t bis_sync,
                             bool has_bcode);
void speaker_sched_bis_request_stop(void);

#else

static inline bool speaker_sched_install(void) { return false; }
static inline bool speaker_sched_is_installed(void) { return false; }
static inline bool speaker_sched_get_stats(uint32_t *adv,
                                           uint32_t *aux_adv,
                                           uint32_t *scan,
                                           uint32_t *sync,
                                           uint32_t *con,
                                           uint32_t *bis,
                                           bool *fault)
{
    (void)adv;
    (void)aux_adv;
    (void)scan;
    (void)sync;
    (void)con;
    (void)bis;
    (void)fault;
    return false;
}
static inline bool speaker_sched_bis_is_idle(void) { return true; }
static inline uint8_t speaker_sched_bis_state_code(void) { return 0u; }
static inline bool speaker_sched_bis_start(c3_bis_acquisition_t *acq,
                                           portMUX_TYPE *ctrl_lock,
                                           speaker_control_t *ctrl,
                                           bool bass_targeted,
                                           uint8_t slot,
                                           uint32_t broadcast_id,
                                           const c3_broadcast_source_t *source,
                                           uint32_t bis_sync,
                                           bool has_bcode)
{
    (void)acq;
    (void)ctrl_lock;
    (void)ctrl;
    (void)bass_targeted;
    (void)slot;
    (void)broadcast_id;
    (void)source;
    (void)bis_sync;
    (void)has_bcode;
    return false;
}
static inline void speaker_sched_bis_request_stop(void) {}

#endif

#ifdef __cplusplus
}
#endif
