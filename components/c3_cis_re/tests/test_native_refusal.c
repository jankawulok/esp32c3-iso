#include "c3_native_reject.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_native_reject_evidence_t good(void)
{
    c3_native_reject_evidence_t e={.status=1,.calls=1,.expected_entry=C3_NATIVE_ROM_INSERT_ENTRY,.delay=3};
    e.before.coarse=100;e.before.fine=200;e.before.table=0x3fc80000;
    e.before.modules=0x3fc81000;e.before.time_get=C3_NATIVE_ROM_CLOCK_ENTRY;
    e.before.entry=e.expected_entry;e.before.signature=C3_NATIVE_ROM_INSERT_SIG;
    e.before.queue=0x0303;e.before.node[1]=100;e.before.node[2]=200;
    e.before.node[4]=2300;e.after=e.before;e.after.fine=230;return e;
}
int main(void)
{
    c3_native_reject_evidence_t e=good(),saved=e;
    assert(c3_native_late_reject_proven(&e) && !memcmp(&e,&saved,sizeof e));
#define NO(field,value) do {e=good();e.field=(value);assert(!c3_native_late_reject_proven(&e));}while(0)
    assert(!c3_native_late_reject_proven(NULL));
    NO(status,0);NO(status,2);NO(calls,0);NO(calls,2);NO(accepted,1);
    NO(expected_entry,0);NO(delay,256);NO(before.table,0);NO(after.table,1);
    NO(before.modules,0);NO(after.modules,1);NO(before.time_get,1);NO(after.time_get,1);
    NO(before.entry,1);NO(after.entry,1);NO(before.signature,0);NO(after.signature,0);
    for(unsigned i=0;i<5u;++i){NO(before.env[i],1);NO(after.env[i],1);}
    NO(after.queue,0);NO(before.queue,0x010303);NO(before.queue,0x1010);
    for(unsigned i=0;i<33u;++i){e=good();e.after.node[i]^=1;assert(!c3_native_late_reject_proven(&e));}
    NO(before.fine,625);NO(after.fine,625);NO(after.coarse,99);NO(after.coarse,200);
    const uint32_t invalid_queue[]={0x010303,0x1010,0x0403};
    for(unsigned i=0;i<3u;++i){e=good();e.before.queue=e.after.queue=invalid_queue[i];
        assert(!c3_native_late_reject_proven(&e));}
    e=good();e.before.node[0]=e.after.node[0]=1;assert(!c3_native_late_reject_proven(&e));
    e=good();e.before.node[4]=e.after.node[4]=624;assert(!c3_native_late_reject_proven(&e));
    e=good();e.before.node[1]=e.after.node[1]=0x10000000;assert(!c3_native_late_reject_proven(&e));
    e=good();e.before.node[5]=e.after.node[5]=0x4000;assert(!c3_native_late_reject_proven(&e));
    e=good();e.before.node[1]=e.after.node[1]=110;assert(!c3_native_late_reject_proven(&e));
    e=good();e.before.node[1]=e.after.node[1]=104;e.before.node[2]=e.after.node[2]=575;
    assert(!c3_native_late_reject_proven(&e)); /* Exact native reference, not late. */
    e.before.node[2]=e.after.node[2]=574;assert(c3_native_late_reject_proven(&e));
    e=good();e.before.coarse=0x0fffffffu;e.before.fine=624;e.after.coarse=0;e.after.fine=4;
    e.before.node[1]=e.after.node[1]=0x0fffffffu;e.before.node[2]=e.after.node[2]=624;
    assert(c3_native_late_reject_proven(&e));
    puts("native late refusal evidence: PASS");
}
