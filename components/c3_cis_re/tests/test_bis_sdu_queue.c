#include "c3_bis_sdu_queue.h"
#include <assert.h>
#include <string.h>
int main(void)
{
    c3_bis_sdu_queue_t q;
    c3_bis_sdu_slot_t out;
    uint64_t ref;
    uint8_t frame[] = {1,2,3};
    assert(!c3_bis_sdu_queue_init(&q, 30001));
    assert(c3_bis_sdu_queue_init(&q, 4000));
    assert(!c3_bis_sdu_queue_poll(&q, 0, &out, &ref));
    assert(c3_bis_sdu_queue_offer(&q, 65535, 10000, 11000, 2, frame, 3)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_sdu_queue_offer(&q, 65535, 10000, 12000, 0, frame, 3)==C3_BIS_SDU_DUPLICATE);
    /* A late repeat must not inflate late-first-arrival statistics or change
     * the already selected payload/reference. Test before deadline polling. */
    assert(c3_bis_sdu_queue_offer(&q,65535,10000,18001,0,frame,3)==C3_BIS_SDU_LATE_DUPLICATE);
    assert(q.slots[65535 % C3_BIS_SDU_SLOTS].subevent==2);
    assert(q.anchor_hus==10000);
    assert(!c3_bis_sdu_queue_poll(&q, 17999, &out, &ref));
    assert(c3_bis_sdu_queue_poll(&q, 18000, &out, &ref));
    assert(out.valid && out.counter==65535 && out.subevent==2 && out.payload[2]==3 && ref==10000);
    /* No new packet arrives: deadline still emits exactly one lost interval. */
    assert(c3_bis_sdu_queue_poll(&q, 38000, &out, &ref));
    assert(!out.valid && !out.length && out.counter==0 && ref==30000);
    assert(!c3_bis_sdu_queue_poll(&q, 38000, &out, &ref));
    assert(c3_bis_sdu_queue_offer(&q, 0, 30000, 39000, 0, frame, 3)==C3_BIS_SDU_STALE);
    assert(c3_bis_sdu_queue_offer(&q, 1, 50000, 58000, 0, frame, 3)==C3_BIS_SDU_LATE);
    assert(c3_bis_sdu_queue_offer(&q, 5, 130000, 131000, 0, frame, 3)==C3_BIS_SDU_REJECTED);
    assert(q.window_rejected==1 && q.first_window_reject.cursor==1 &&
           q.first_window_reject.offered==5 && q.first_window_reject.cursor_hus==50000);
    assert(c3_bis_sdu_queue_offer(&q, 6, 150000, 151000, 1, frame, 3)==C3_BIS_SDU_REJECTED);
    assert(q.window_rejected==2 && q.first_window_reject.offered==5 &&
           q.worst_window_reject.offered==6 && q.worst_window_reject.now_hus==151000);
    /* Third-only recovery can fill a future slot while an earlier SDU is lost. */
    assert(c3_bis_sdu_queue_offer(&q, 2, 70004, 72000, 2, frame, 3)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_sdu_queue_poll(&q, 58004, &out, &ref) && !out.valid && out.counter==1);
    assert(c3_bis_sdu_queue_poll(&q, 78004, &out, &ref) && out.valid && out.counter==2);
    assert(c3_bis_sdu_queue_init(&q, 4000));
    uint64_t start=C3_BIS_SDU_CLOCK_WRAP-4000;
    assert(c3_bis_sdu_queue_offer(&q, 1, start, start+1, 0, frame, 3)==C3_BIS_SDU_ACCEPTED);
    assert(!c3_bis_sdu_queue_poll(&q, 3999, &out, &ref));
    assert(c3_bis_sdu_queue_poll(&q, 4000, &out, &ref) && out.valid && ref==start);
    uint8_t stereo[C3_BIS_SDU_BYTES];
    for(unsigned i=0;i<sizeof stereo;i++) stereo[i]=(uint8_t)i;
    assert(c3_bis_sdu_queue_init(&q,4000));
    assert(c3_bis_sdu_queue_offer(&q,10,10000,10001,0,stereo,sizeof stereo)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_sdu_queue_poll(&q,18000,&out,&ref));
    assert(out.length==200 && !memcmp(out.payload,stereo,sizeof stereo));
    assert(c3_bis_sdu_queue_offer(&q,11,30000,30001,0,stereo,201)==C3_BIS_SDU_REJECTED);
    return 0;
}
