#include "c3_rx_backing_plan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint16_t read16(const uint8_t *p){return (uint16_t)(p[0]|((uint16_t)p[1]<<8));}
static void write16(uint8_t *p,uint16_t value){p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8);}
int main(void)
{
    const uint8_t expected_offsets[14]={0,4,12,14,16,18,22,24,26,40,42,74,76,78};
    assert(!memcmp(c3_rx_backing_offsets,expected_offsets,14));
    _Static_assert(sizeof(c3_rx_backing_patch_t)==28,"sparse storage budget");
    c3_rx_backing_source_t source={0};
    for(unsigned k=0;k<14u;++k)source.words[k]=(uint16_t)(0xa500u+k);
    source.words[1]=0x1004;source.words[5]=0xbeef;source.words[6]=0xc029;
    c3_rx_backing_source_t original=source;
    c3_rx_backing_request_t requests[7];
    for(unsigned j=0;j<7u;++j)requests[j]=(c3_rx_backing_request_t){
        .access_address=j<3u?0x12345678u:j<6u?0x9abcdef0u:0xfedcba98u,
        .crc_init=j<3u?0x112233u:j<6u?0x445566u:0x778899u,.channel=(uint8_t)(j*6u)};
    c3_rx_backing_patch_t patches[7],unchanged[7];
    memset(patches,0xa5,sizeof patches);
    assert(c3_rx_backing_group_plan(&source,requests,7,patches));
    assert(!memcmp(&source,&original,sizeof source));
    for(unsigned j=0;j<7u;++j) {
        uint8_t prior[90],applied[90],changed[90]={0};
        for(unsigned b=0;b<90u;++b)prior[b]=(uint8_t)(b+j*17u);
        memcpy(applied,prior,90);
        for(unsigned k=0;k<14u;++k) {
            unsigned offset=expected_offsets[k];
            write16(applied+offset,patches[j].words[k]);changed[offset]=changed[offset+1]=1;
        }
        for(unsigned b=0;b<90u;++b)if(!changed[b])assert(applied[b]==prior[b]);
        assert(read16(applied+2)==read16(prior+2) && read16(applied+86)==read16(prior+86));
        assert(read16(applied+12)==(uint16_t)requests[j].access_address);
        assert(read16(applied+14)==(uint16_t)(requests[j].access_address>>16));
        assert(read16(applied+16)==(uint16_t)requests[j].crc_init);
        assert(read16(applied+18)==(uint16_t)(0xbe00u|(requests[j].crc_init>>16)));
        assert(read16(applied+22)==(uint16_t)(0xc000u|requests[j].channel));
        const unsigned preserved[]={0,1,7,8,9,10,11,12,13};
        for(unsigned k=0;k<sizeof preserved/sizeof preserved[0];++k)
            assert(patches[j].words[preserved[k]]==source.words[preserved[k]]);
    }
    /* A bad LAST job must leave the entire previously committed group intact. */
    memcpy(unchanged,patches,sizeof patches);
    requests[6].channel=37;
    assert(!c3_rx_backing_group_plan(&source,requests,7,patches));
    assert(!memcmp(unchanged,patches,sizeof patches));requests[6].channel=36;
    requests[6].crc_init=0x1000000;
    assert(!c3_rx_backing_group_plan(&source,requests,7,patches));
    assert(!memcmp(unchanged,patches,sizeof patches));requests[6].crc_init=0xffffff;
    source.raw28=1;assert(!c3_rx_backing_group_plan(&source,requests,7,patches));source.raw28=0;
    source.words[1]=0x1014;assert(!c3_rx_backing_group_plan(&source,requests,7,patches));source=original;
    assert(!c3_rx_backing_group_plan(NULL,requests,7,patches));
    assert(!c3_rx_backing_group_plan(&source,NULL,7,patches));
    assert(!c3_rx_backing_group_plan(&source,requests,7,NULL));
    assert(!c3_rx_backing_group_plan(&source,requests,0,patches));
    assert(!c3_rx_backing_group_plan(&source,requests,8,patches));
    assert(!memcmp(unchanged,patches,sizeof patches));
    assert(c3_rx_backing_group_plan(&source,requests,1,patches));
    assert(!memcmp(patches+1,unchanged+1,6*sizeof patches[0]));
    puts("sparse backing plan: PASS (RAM only, no native writes)");
}
