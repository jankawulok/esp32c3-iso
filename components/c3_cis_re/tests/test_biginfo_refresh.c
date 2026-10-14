#include "c3_biginfo.h"
#include <assert.h>
int main(void)
{
    c3_biginfo_t a={.seed_access_address=123,.base_crc_init=456,.iso_interval=8,
        .bn=1,.nse=3,.irc=3,.phy=1,.max_pdu=155,.max_sdu=155,
        .sub_interval_us=994,.bis_spacing_us=2982,.sdu_interval_us=10000,
        .payload_count=100,.channel_map={255,255,255,255,31}};
    c3_biginfo_t b=a;
    b.payload_count=107;b.offset=20;b.offset_units=1;b.channel_map[0]=0x8f;
    assert(c3_biginfo_same_transport(&a,&b) && c3_biginfo_not_older(&a,&b));
    b.payload_count=99;assert(!c3_biginfo_not_older(&a,&b));
    b.payload_count=100;assert(c3_biginfo_not_older(&a,&b));
    b.seed_access_address++;assert(!c3_biginfo_same_transport(&a,&b));b=a;
    b.max_sdu++;assert(!c3_biginfo_same_transport(&a,&b));b=a;
    b.phy=2;assert(!c3_biginfo_same_transport(&a,&b));b=a;
    b.sub_interval_us++;assert(!c3_biginfo_same_transport(&a,&b));b=a;
    a.payload_count=(UINT64_C(1)<<39)-2;b.payload_count=1;
    assert(c3_biginfo_not_older(&a,&b));
    b.payload_count=UINT64_C(1)<<39;assert(!c3_biginfo_not_older(&a,&b));
    a.payload_count=0;b.payload_count=UINT64_C(1)<<38;
    assert(!c3_biginfo_not_older(&a,&b));
    assert(!c3_biginfo_same_transport(0,&a));
    return 0;
}
