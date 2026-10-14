#include "c3_bis_sequence.h"
#include <stddef.h>
c3_bis_sequence_result_t c3_bis_sequence_check(bool seen, uint16_t previous,
                                             uint16_t current, uint16_t *missing)
{
    if (missing) *missing = 0;
    if (!seen) return C3_BIS_SEQUENCE_FORWARD;
    uint16_t delta = (uint16_t)(current - previous);
    if (!delta) return C3_BIS_SEQUENCE_DUPLICATE;
    if (delta >= 0x8000u) return C3_BIS_SEQUENCE_STALE;
    if (missing) *missing = delta - 1u;
    return C3_BIS_SEQUENCE_FORWARD;
}

bool c3_bis_sdu_sequence_next(c3_bis_sdu_sequence_t *state,
                              uint16_t counter, uint16_t *sequence)
{
    if (!state || !sequence || c3_bis_sequence_check(state->seen,
            state->previous,counter,NULL)!=C3_BIS_SEQUENCE_FORWARD) return false;
    c3_bis_sdu_sequence_t next=*state;
    if (!next.seen) { next.first=counter; next.seen=true; }
    next.previous=counter;
    *sequence=(uint16_t)(counter-next.first);
    *state=next;
    return true;
}

c3_bis_sequence_result_t c3_bis_delivery_sequence_accept(
    c3_bis_delivery_sequence_t *state,uint16_t counter,uint16_t *missing)
{
    if (!state) { if (missing) *missing=0; return C3_BIS_SEQUENCE_STALE; }
    c3_bis_sequence_result_t result=c3_bis_sequence_check(
        state->seen,state->previous,counter,missing);
    if (result==C3_BIS_SEQUENCE_FORWARD) {
        state->seen=true;state->previous=counter;
    }
    return result;
}
