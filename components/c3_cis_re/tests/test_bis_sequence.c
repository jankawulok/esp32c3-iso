#include "c3_bis_sequence.h"
#include <assert.h>
#include <stddef.h>
int main(void)
{
    uint16_t lost;
    assert(c3_bis_sequence_check(false, 0, 40000, &lost)==C3_BIS_SEQUENCE_FORWARD && !lost);
    assert(c3_bis_sequence_check(true, 65535, 0, &lost)==C3_BIS_SEQUENCE_FORWARD && !lost);
    assert(c3_bis_sequence_check(true, 65534, 2, &lost)==C3_BIS_SEQUENCE_FORWARD && lost==3);
    assert(c3_bis_sequence_check(true, 2, 2, &lost)==C3_BIS_SEQUENCE_DUPLICATE && !lost);
    assert(c3_bis_sequence_check(true, 2, 1, &lost)==C3_BIS_SEQUENCE_STALE && !lost);
    assert(c3_bis_sequence_check(true, 2, 65535, &lost)==C3_BIS_SEQUENCE_STALE && !lost);
    assert(c3_bis_sequence_check(true, 2, 102, &lost)==C3_BIS_SEQUENCE_FORWARD && lost==99);
    assert(c3_bis_sequence_check(true, 2, 32770, &lost)==C3_BIS_SEQUENCE_STALE && !lost);
    c3_bis_sdu_sequence_t state={0};
    uint16_t sequence;
    assert(c3_bis_sdu_sequence_next(&state,65535,&sequence) && sequence==0);
    assert(c3_bis_sdu_sequence_next(&state,0,&sequence) && sequence==1);
    c3_bis_sdu_sequence_t before=state;
    sequence=123;
    assert(!c3_bis_sdu_sequence_next(&state,0,&sequence) && sequence==123);
    assert(state.first==before.first && state.previous==before.previous);
    assert(!c3_bis_sdu_sequence_next(&state,65535,&sequence) && sequence==123);
    assert(c3_bis_sdu_sequence_next(&state,3,&sequence) && sequence==4);
    state=(c3_bis_sdu_sequence_t){0};
    assert(c3_bis_sdu_sequence_next(&state,40000,&sequence) && sequence==0);
    assert(!c3_bis_sdu_sequence_next(NULL,0,&sequence));
    assert(!c3_bis_sdu_sequence_next(&state,0,NULL));
    return 0;
}
