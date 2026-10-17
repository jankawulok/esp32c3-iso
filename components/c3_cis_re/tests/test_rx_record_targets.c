#include "c3_rx_record_re.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    const uintptr_t source=0x3fc90000u;
    c3_rx_record_target_t t[7];
    for(unsigned i=0;i<7;i++)t[i]=(c3_rx_record_target_t){
        .address=source+(i+2u)*90u,.activity=(uint8_t)(i+2u),.native_identity=(uint16_t)(i+2u)};
    uint16_t mask=0xaaaa;
    assert(c3_rx_record_targets_validate(source,9,t,7,&mask) && mask==0x1fcu);
    /* Every single bad destination rejects the complete set before a caller
     * writes anything, preserving its previously committed mask. */
    for(unsigned i=0;i<7;i++) {
        c3_rx_record_target_t original=t[i];
        t[i].state=5;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
        t[i]=original;t[i].native_identity^=1;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
        t[i]=original;t[i].address=source;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
        t[i]=original;t[i].address=source+88;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
        t[i]=original;t[i].address|=1;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
        t[i]=original;t[i].activity=9;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
        t[i]=original;assert(mask==0x1fcu);
    }
    t[6].address=t[0].address+2;assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
    t[6].address=source+8*90;t[6].activity=t[0].activity;t[6].native_identity=t[0].native_identity;
    assert(!c3_rx_record_targets_validate(source,9,t,7,&mask));
    t[6].activity=t[6].native_identity=8;
    assert(!c3_rx_record_targets_validate(source,8,t,7,&mask));
    assert(!c3_rx_record_targets_validate(source,11,t,7,&mask));
    assert(!c3_rx_record_targets_validate(source,9,t,8,&mask));
    assert(!c3_rx_record_targets_validate(source,9,NULL,7,&mask));
    assert(!c3_rx_record_targets_validate(source,9,t,7,NULL));
    /* Noncontiguous/permuted IDs are allowed when backed by distinct ranges. */
    c3_rx_record_target_t swap=t[0];t[0]=t[6];t[6]=swap;
    assert(c3_rx_record_targets_validate(source,9,t,7,&mask) && mask==0x1fcu);
    puts("RX target mapping validation: PASS (no controller reservation)");
}
