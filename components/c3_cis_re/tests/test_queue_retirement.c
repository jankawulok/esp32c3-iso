#include "c3_queue_retirement.h"
#include <assert.h>
int main(void)
{
    c3_queue_retirement_t b={15,2,3,1},a={0,2,2,0};
    assert(c3_queue_retirement_matches(b,a));
    a.consumer=15;assert(!c3_queue_retirement_matches(b,a));a.consumer=0;
    a.producer=3;assert(!c3_queue_retirement_matches(b,a));a.producer=2;
    a.valid=1;assert(!c3_queue_retirement_matches(b,a));a.valid=0;
    a.count=1;assert(!c3_queue_retirement_matches(b,a));a.count=2;
    b.producer=3;assert(!c3_queue_retirement_matches(b,a));b.producer=2;
    b.count=0;assert(!c3_queue_retirement_matches(b,a));
    b=(c3_queue_retirement_t){3,3,16,1};a=(c3_queue_retirement_t){4,3,15,0};
    assert(c3_queue_retirement_matches(b,a));
    b=(c3_queue_retirement_t){3,4,1,1};a=(c3_queue_retirement_t){4,4,0,0};
    assert(c3_queue_retirement_matches(b,a));
    b.valid=2;assert(!c3_queue_retirement_matches(b,a));
    return 0;
}
