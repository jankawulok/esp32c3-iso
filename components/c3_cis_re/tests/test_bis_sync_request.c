#include "c3_bis_sync_request.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    c3_bis_sync_request_t box={0};
    c3_broadcast_source_t a={.address={1,2,3,4,5,6},.sid=7,.address_type=1};
    c3_broadcast_source_t b={.sid=8},out={.sid=15};
    assert(!c3_bis_sync_request_take(&box,&out) && out.sid==15);
    assert(c3_bis_sync_request_publish(&box,&a));
    assert(!c3_bis_sync_request_publish(&box,&b));
    assert(c3_bis_sync_request_take(&box,&out) && !memcmp(&a,&out,sizeof a));
    assert(!c3_bis_sync_request_take(&box,&out));
    assert(c3_bis_sync_request_publish(&box,&b));
    c3_bis_sync_request_reset(&box);
    assert(!c3_bis_sync_request_take(&box,&out));
    b.sid=16;assert(!c3_bis_sync_request_publish(&box,&b));
    b.sid=0;b.address_type=2;assert(!c3_bis_sync_request_publish(&box,&b));
    puts("Fixed sync mailbox identity, admission, reset and no overwrite passed");
}
