#include "c3_bis_clock.h"
#include <assert.h>
#include <limits.h>

int main(void)
{
    c3_bis_clock_t c = {0};
    assert(c3_bis_clock_observe(&c, 65535, -300, 0));
    assert(c.correction_hus == 0); /* Preserve acquisition bias. */
    assert(c3_bis_clock_observe(&c, 0, -290, 0));
    assert(c.correction_hus == 2); /* Later source => later anchor. */
    assert(!c3_bis_clock_observe(&c, 0, -100, 2)); /* Duplicate copy. */
    assert(!c3_bis_clock_observe(&c, 65535, -100, 2));
    assert(c.duplicate==1 && c.stale==1 && c.rejected==2);
    assert(c3_bis_clock_observe(&c, 100, -292, 2));
    assert(c.correction_hus == 4); /* Missing events don't enlarge slew. */
    assert(c3_bis_clock_observe(&c, 101, -310, 4));
    assert(c.correction_hus == 2);
    assert(!c3_bis_clock_observe(&c, 102, INT_MAX, INT_MIN));
    assert(!c3_bis_clock_observe(&c, 102, 600, 2));
    assert(c.counter == 101 && c.correction_hus == 2);
    assert(c.rejected-c.duplicate-c.stale==2);
    /* Applied correction must be removed from the observed residual. */
    c = (c3_bis_clock_t){0};
    assert(c3_bis_clock_observe(&c, 1, 100, 0));
    for (unsigned i = 2; i < 102; ++i)
        assert(c3_bis_clock_observe(&c, i, 120-c.correction_hus,
                                    c.correction_hus));
    assert(c.correction_hus == 20);
    /* Follow more than a full BIG counter cycle with no cumulative limit. */
    c = (c3_bis_clock_t){0};
    for (unsigned i = 0; i < 70000; ++i) {
        assert(c3_bis_clock_observe(&c, (uint16_t)i, i ? 2 : 0, c.correction_hus));
    }
    assert(c.correction_hus == 139998u && c.rejected == 0);
    /* Accumulator wrap in either direction does not reverse the feedback. */
    c = (c3_bis_clock_t){0};
    assert(c3_bis_clock_observe(&c, 1, 100, UINT_MAX-1u));
    assert(c3_bis_clock_observe(&c, 2, 102, UINT_MAX-1u));
    assert(c.correction_hus == 0);
    assert(c3_bis_clock_observe(&c, 3, 98, 0));
    assert(c.correction_hus == UINT_MAX-1u);
    assert(!c3_bis_clock_observe(&c, 4, 100, 900));
    /* Short acquisition lead must converge earlier, without a clock jump. */
    c=(c3_bis_clock_t){0};
    assert(c3_bis_clock_observe(&c,1,18,0));
    assert(c3_bis_clock_set_lead(&c,24,24)==-6);
    assert(c.baseline_hus==24 && c.correction_hus==0);
    for (unsigned i=2;i<=4;++i)
        assert(c3_bis_clock_observe(&c,i,18-(int32_t)c.correction_hus,c.correction_hus));
    assert(c.correction_hus==UINT_MAX-5u);
    assert(c3_bis_clock_observe(&c,5,24,c.correction_hus));
    assert(c.correction_hus==UINT_MAX-5u);
    c=(c3_bis_clock_t){0};
    assert(c3_bis_clock_observe(&c,1,100,0));
    assert(c3_bis_clock_set_lead(&c,24,24)==24 && c.baseline_hus==76);
    assert(c3_bis_clock_set_lead(&c,2000,24)==52 && c.baseline_hus==24);
    assert(c3_bis_clock_set_lead(&c,-1,24)==0 && c.baseline_hus==24);
    /* Sparse1Hz diagnostic must recenter before its next observation; the
     * normal1us-per-packet slew remains tested above. */
    c=(c3_bis_clock_t){0};
    assert(c3_bis_clock_acquire(&c,65535,39,0,500));
    assert(c.baseline_hus==500 && (int32_t)c.correction_hus==-461);
    assert(c3_bis_clock_observe_sparse(&c,0,487,c.correction_hus));
    assert((int32_t)c.correction_hus==-474 && c.accepted==2);
    assert(!c3_bis_clock_observe_sparse(&c,0,500,c.correction_hus));
    assert(!c3_bis_clock_acquire(&c,1,500,c.correction_hus,500));
    assert(c3_bis_clock_observe_sparse(&c,100,446,c.correction_hus));
    assert((int32_t)c.correction_hus==-528);
    assert(!c3_bis_clock_observe_sparse(&c,101,-400,c.correction_hus));
    return 0;
}
