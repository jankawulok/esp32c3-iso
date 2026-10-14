#include "c3_broadcast_select.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    c3_broadcast_source_t wanted={0},source;
    assert(c3_broadcast_source_parse("28:D0:43:64:23:4D",0,0,&wanted));
    const uint8_t raw[]={0x4d,0x23,0x64,0x43,0xd0,0x28};
    assert(!memcmp(wanted.address,raw,6));
    source=wanted;
    assert(c3_broadcast_source_match(0x123456,&source,0x123456,&wanted));
    source.address[0]^=1;
    assert(!c3_broadcast_source_match(0x123456,&source,0x123456,&wanted));
    assert(c3_broadcast_source_match(0x123456,&source,0x123456,NULL));
    source=wanted;source.address_type=1;
    assert(!c3_broadcast_source_match(0x123456,&source,0x123456,&wanted));
    source=wanted;source.sid=1;
    assert(!c3_broadcast_source_match(0x123456,&source,0x123456,&wanted));
    assert(!c3_broadcast_source_match(0x654321,&source,0x123456,NULL));
    source=wanted;
    assert(!c3_broadcast_source_parse("28:D0:43:64:23:4X",0,0,&source));
    assert(!memcmp(&source,&wanted,sizeof source));
    assert(!c3_broadcast_source_parse("28:D0:43:64:23:4D:00",0,0,&source));
    assert(!c3_broadcast_source_parse("28:D0:43:64:23:4D",2,0,&source));
    assert(!c3_broadcast_source_parse("28:D0:43:64:23:4D",0,16,&source));
    puts("Broadcast source byte order, address/type/SID filtering and malformed input passed");
}
