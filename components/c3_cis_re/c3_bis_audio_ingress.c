#include "c3_bis_audio_ingress.h"
#include "c3_bis_pdu.h"
c3_bis_audio_offer_t c3_bis_audio_offer(uint8_t raw,const uint8_t *payload,
    unsigned length,unsigned expected,uint16_t counter,uint64_t anchor,
    uint8_t subevent)
{
    if (!payload || !expected || expected>C3_BIS_SDU_BYTES || length!=expected ||
        anchor>=C3_BIS_SDU_CLOCK_WRAP || subevent>=3u) return C3_BIS_AUDIO_REJECTED;
    c3_bis_header_t header;
    c3_bis_header_decode((uint16_t)raw | ((uint16_t)length<<8),&header);
    if (!c3_bis_header_is_unframed_audio(&header)) return C3_BIS_AUDIO_REJECTED;
    return c3_bis_sdu_task_submit(counter,anchor,subevent,payload,(uint8_t)length)
        ? C3_BIS_AUDIO_QUEUED : C3_BIS_AUDIO_BACKPRESSURE;
}
