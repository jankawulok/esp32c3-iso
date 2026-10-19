#include "c3_rx_backing_plan.h"
#include <stddef.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define BACKING_IRAM IRAM_ATTR
#define BACKING_DRAM DRAM_ATTR
#else
#define BACKING_IRAM
#define BACKING_DRAM
#endif
/* Same fourteen stores as the previously qualified dual-backing path. */
BACKING_DRAM const uint8_t c3_rx_backing_offsets[C3_RX_BACKING_WORDS]={
    0,4,12,14,16,18,22,24,26,40,42,74,76,78};
bool BACKING_IRAM c3_rx_backing_group_plan(const c3_rx_backing_source_t *source,
    const c3_rx_backing_request_t *requests,unsigned count,c3_rx_backing_patch_t *out)
{
    if(!source || !requests || !out || !count || count>C3_RX_BACKING_JOBS ||
       source->words[1]!=0x1004u || source->raw28)return false;
    c3_rx_backing_patch_t patches[C3_RX_BACKING_JOBS];
    for(unsigned job=0;job<count;++job) {
        if(requests[job].channel>36u || requests[job].crc_init>0xffffffu)return false;
        for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k)patches[job].words[k]=source->words[k];
        uint32_t aa=requests[job].access_address,crc=requests[job].crc_init;
        patches[job].words[2]=(uint16_t)aa;
        patches[job].words[3]=(uint16_t)(aa>>16);
        patches[job].words[4]=(uint16_t)crc;
        patches[job].words[5]=(uint16_t)((source->words[5]&0xff00u)|(crc>>16));
        patches[job].words[6]=(uint16_t)((source->words[6]&~63u)|requests[job].channel);
    }
    for(unsigned job=0;job<count;++job)out[job]=patches[job];
    return true;
}
