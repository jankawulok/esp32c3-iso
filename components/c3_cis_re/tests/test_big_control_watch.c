#include "c3_big_control_watch.h"
#include <assert.h>
int main(void)
{
    c3_big_control_watch_t w={0};
    c3_big_control_watch_audio(&w,65533,7);
    assert(w.initialized && !w.pending);
    c3_big_control_watch_audio(&w,65534,0);
    for(unsigned i=0;i<6;i++) assert(c3_big_control_watch_tick(&w,(uint16_t)(65534+i)));
    c3_big_control_watch_accepted(&w,0);
    assert(c3_big_control_watch_tick(&w,5) && !w.pending && w.known_cssn==0);
    c3_big_control_watch_audio(&w,7,1);
    c3_big_control_watch_audio(&w,7,1); /* copies do not restart timeout */
    c3_big_control_watch_accepted(&w,0); /* unrelated old control cannot clear */
    assert(w.pending && c3_big_control_watch_tick(&w,12));
    assert(!c3_big_control_watch_tick(&w,13));
    c3_big_control_watch_accepted(&w,1);
    assert(!c3_big_control_watch_tick(&w,14)); /* fault is latched */
    w=(c3_big_control_watch_t){0};
    c3_big_control_watch_accepted(&w,3);
    c3_big_control_watch_audio(&w,100,4);
    assert(c3_big_control_watch_tick(&w,99)); /* stale clock isn't a timeout */
    c3_big_control_watch_audio(&w,101,5);
    assert(!c3_big_control_watch_tick(&w,101));
    return 0;
}
