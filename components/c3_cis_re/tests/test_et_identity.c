#include "c3_et_identity.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    c3_et_identity_t good={.callback=0x40382000,.token=0x531001,
        .head=0x025a2912,.raw2_mask=1u<<15,.consumer=15,.count=2,
        .available=true,.stable=true,.valid=true,.published=true};
#define CHECK(s) c3_et_identity_errors(&(s),good.callback,good.token,0x25a)
    assert(CHECK(good)==0); /* two entries and consumer wrap boundary */
    c3_et_identity_t s=good;s.count=1;assert(CHECK(s)==0);
    s=good;s.available=false;assert(CHECK(s)==C3_ET_UNAVAILABLE);
    assert(c3_et_identity_errors(NULL,1,1,1)==C3_ET_UNAVAILABLE);
    s=good;s.stable=false;assert(CHECK(s)==C3_ET_CHANGED);
    s=good;s.count=0;assert(CHECK(s)&C3_ET_QUEUE);
    s=good;s.count=17;assert(CHECK(s)&C3_ET_QUEUE);
    s=good;s.consumer=32;assert(CHECK(s)&C3_ET_QUEUE); /* no invalid shift */
    s=good;s.valid=false;assert(CHECK(s)&C3_ET_QUEUE);
    s=good;s.published=false;assert(CHECK(s)&C3_ET_LIFETIME);
    s=good;s.eof=true;assert(CHECK(s)&C3_ET_LIFETIME);
    s=good;s.callback++;assert(CHECK(s)&C3_ET_CALLBACK);
    s=good;s.token++;assert(CHECK(s)&C3_ET_TOKEN);
    s=good;s.head^=1u<<16;assert(CHECK(s)&C3_ET_REFERENCE);
    s=good;s.head=0x025a291a;assert(CHECK(s)&C3_ET_STATE);
    s=good;s.raw2_mask=0;assert(CHECK(s)&C3_ET_MULTIPLE);
    s=good;s.raw2_mask|=1;assert(CHECK(s)&C3_ET_MULTIPLE);
    s=good;s.raw2_mask=1;assert(CHECK(s)&C3_ET_MULTIPLE);
    s=good;s.raw2_mask|=1u<<16;assert(CHECK(s)&C3_ET_MULTIPLE);
    assert(c3_et_identity_errors(&good,0,good.token,0x25a)&C3_ET_CALLBACK);
    assert(c3_et_identity_errors(&good,good.callback,0,0x25a)&C3_ET_TOKEN);
    puts("ET identity observation: PASS (no stop permission)");
}
