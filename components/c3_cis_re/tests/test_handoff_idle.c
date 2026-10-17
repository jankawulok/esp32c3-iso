#include "c3_handoff_idle.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    c3_handoff_idle_snapshot_t s={.count=8,.states={6},.consumer=6,.producer=6};
    assert(c3_handoff_retained_scan_idle(&s));
    assert(!c3_handoff_retained_scan_idle(NULL));
    for(unsigned state=0;state<256;state++) {
        s.states[0]=(uint8_t)state;
        assert(c3_handoff_retained_scan_idle(&s)==(state==6));
    }
    s.states[0]=6;
    for(unsigned i=1;i<8;i++) {
        s.states[i]=1;assert(!c3_handoff_retained_scan_idle(&s));s.states[i]=0;
    }
    s.scan_env=1;assert(!c3_handoff_retained_scan_idle(&s));s.scan_env=0;
    s.arb_head=1;assert(!c3_handoff_retained_scan_idle(&s));s.arb_head=0;
    s.arb_active=1;assert(!c3_handoff_retained_scan_idle(&s));s.arb_active=0;
    s.arb_secondary=1;assert(!c3_handoff_retained_scan_idle(&s));s.arb_secondary=0;
    for(unsigned i=0;i<16;i++) {s.valid_entries=(uint16_t)(1u<<i);assert(!c3_handoff_retained_scan_idle(&s));}
    s.valid_entries=0;s.producer=7;assert(!c3_handoff_retained_scan_idle(&s));
    s.consumer=16;s.producer=16;assert(!c3_handoff_retained_scan_idle(&s));
    s.consumer=s.producer=6;s.count=11;assert(!c3_handoff_retained_scan_idle(&s));
    s.count=0;assert(!c3_handoff_retained_scan_idle(&s));
    puts("retained scan idle classifier: PASS (no controller)");
}
