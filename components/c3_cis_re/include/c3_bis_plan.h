#ifndef C3_BIS_PLAN_H
#define C3_BIS_PLAN_H
#include "c3_biginfo.h"
#define C3_BIS_PLAN_SUBEVENTS 3
#define C3_BT_CLOCK_WRAP_HUS (UINT64_C(625) << 28)
typedef struct {
    uint64_t anchor_hus;
    uint64_t payload_count; /* Exact39bit BN1 counter for this anchor; nonce reference. */
    uint32_t access_address, crc_init;
    uint16_t event_counter;
    /* BIGOffset is a lower bound; true anchor can be one offset unit later. */
    uint16_t uncertainty_hus;
    uint8_t bis_index; /* Selected one-based BIS, not BIG anchor identity. */
    uint8_t count, channel[C3_BIS_PLAN_SUBEVENTS];
    uint64_t start_hus[C3_BIS_PLAN_SUBEVENTS];
} c3_bis_plan_t;
/* Candidate only: caller must establish that packet_start_hus refers to the
 * start of the periodic PDU carrying this BIGInfo. No radio/scheduler writes.
 * Selects BIS1 from a one/two-BIS BIG, BN1/PTO0, unframed2M, up to three subevents. */
bool c3_bis_plan_build(const c3_biginfo_t *info, uint64_t packet_start_hus,
                       c3_bis_plan_t *plan);
/* Plan for selected BIS1 or BIS2 in a one/two-BIS BIG.
 * BIS anchor = BIG anchor + (index-1)*BIS_Spacing.
 * Both sequential and interleaved standard arrangements are supported. */
bool c3_bis_plan_build_index(const c3_biginfo_t *info,uint64_t packet_start_hus,
                             uint8_t bis_index,c3_bis_plan_t *plan);
/* Advance a candidate to the first anchor at/after now+lead, modulo clock.
 * Task use; assumes the captured candidate is less than half a clock wrap old. */
bool c3_bis_plan_advance(c3_bis_plan_t *plan, const c3_biginfo_t *info,
                         uint64_t now_hus, uint32_t lead_hus);
/* Preserve an event while its LAST subevent still meets lead. Caller must
 * check lead and admission for each selected subevent. A previous attempted
 * payload counter prevents scheduling the same ISO event again. Task-only. */
bool c3_bis_plan_advance_remaining(c3_bis_plan_t *,const c3_biginfo_t *,uint64_t,
    uint32_t,bool have_previous,uint64_t previous_payload_count);
bool c3_bis_plan_reselect(const c3_biginfo_t *,c3_bis_plan_t *,uint8_t);
/* Pure task/controller selection: advance each shifted BIS plan using its last
 * successfully delivered counter, then choose the earliest copy meeting lead.
 * A failed attempt must not be supplied as a delivered counter. Inputs and
 * outputs are unchanged on failure; ties prefer the first input plan. */
bool c3_bis_plan_select_receive(const c3_biginfo_t *,const c3_bis_plan_t *,unsigned,
    uint64_t now,uint32_t lead,const bool delivered[2],const uint64_t counters[2],
    c3_bis_plan_t *selected,uint8_t *copy);
#endif
