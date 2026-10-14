#include "c3_bis_repetition.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    c3_bis_copy_gate_t gate={0};
    assert(c3_bis_copy_begin(&gate,1,42,3));
    assert(c3_bis_copy_observe(&gate,1,42,1,false)==C3_BIS_COPY_INVALID);
    assert(c3_bis_copy_observe(&gate,1,42,2,true)==C3_BIS_COPY_DELIVER);
    assert(c3_bis_copy_observe(&gate,1,42,3,true)==C3_BIS_COPY_DUPLICATE);
    assert(!c3_bis_copy_begin(&gate,1,42,3));
    assert(c3_bis_copy_observe(&gate,1,42,2,true)==C3_BIS_COPY_REJECTED);
    assert(c3_bis_copy_begin(&gate,1,43,3));
    assert(c3_bis_copy_observe(&gate,2,43,1,true)==C3_BIS_COPY_REJECTED);
    assert(c3_bis_copy_observe(&gate,1,42,1,true)==C3_BIS_COPY_REJECTED);
    assert(gate.seen==0 && !gate.delivered);
    assert(c3_bis_copy_observe(&gate,1,43,1,false)==C3_BIS_COPY_INVALID);
    assert(c3_bis_copy_observe(&gate,1,43,2,false)==C3_BIS_COPY_INVALID);
    assert(c3_bis_copy_observe(&gate,1,43,3,true)==C3_BIS_COPY_DELIVER);
    uint64_t payload; uint16_t future;
    for(unsigned se=1;se<=3;se++) {
        assert(c3_bis_subevent_payload(42,1,3,3,0,se,&payload,&future));
        assert(payload==42 && future==0);
    }
    /* Two payloads, two groups immediate, third group two events ahead. */
    const uint64_t expected[]={84,85,84,85,88,89};
    for(unsigned se=1;se<=6;se++) {
        assert(c3_bis_subevent_payload(42,2,6,2,2,se,&payload,&future));
        assert(payload==expected[se-1] && future==(se>4?2:0));
    }
    assert(c3_bis_subevent_payload((UINT64_C(1)<<39)-1,1,2,1,1,2,&payload,&future));
    assert(payload==0 && future==1);
    assert(c3_bis_subevent_payload(42,1,3,3,15,3,&payload,&future));
    assert(payload==42 && future==0); /* ignored PTO */
    payload=123;future=456;
    assert(!c3_bis_subevent_payload(42,2,5,2,0,1,&payload,&future));
    assert(!c3_bis_subevent_payload(42,1,3,2,0,1,&payload,&future));
    assert(!c3_bis_subevent_payload(42,1,3,4,1,1,&payload,&future));
    assert(!c3_bis_subevent_payload(42,1,3,3,0,0,&payload,&future));
    assert(payload==123 && future==456);
    puts("BIS immediate repetition, bursts, pretransmission and39-bit wrap passed");
}
