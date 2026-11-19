#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Diagnostic metadata only. HUS remains in the controller domain; it is not
 * converted to ESP time or claimed as an acoustic presentation timestamp. */
typedef struct {
    uint64_t first_sample, presentation_hus;
    uint32_t generation, enqueue_us;
    uint16_t counter;
    bool timed, plc;
} c3_bis_pcm_tag_t;
typedef struct {
    uint64_t next_sample;
    uint32_t generation;
    uint16_t last_counter;
    bool have_counter;
} c3_bis_pcm_timeline_t;
/* Transactional: rejects duplicate/stale timed inputs without modifying state.
 * Counter continuity is only for the admitted BN1/one10ms-frame profile. */
bool c3_bis_pcm_tag_next(c3_bis_pcm_timeline_t *,unsigned samples,uint32_t enqueue_us,
    bool timed,uint16_t counter,uint64_t presentation_hus,bool plc,c3_bis_pcm_tag_t *);
