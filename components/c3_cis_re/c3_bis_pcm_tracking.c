#include "c3_bis_pcm_tracking.h"
#include <stddef.h>
#include <stdint.h>
bool c3_bis_pcm_tag_next(c3_bis_pcm_timeline_t *s,unsigned samples,uint32_t now,
    bool timed,uint16_t counter,uint64_t target,bool plc,c3_bis_pcm_tag_t *out)
{
    if(!s || !out || !samples || samples>480u || !s->generation)return false;
    c3_bis_pcm_timeline_t next=*s;
    uint64_t first=next.next_sample;
    if(timed && next.have_counter) {
        uint16_t delta=(uint16_t)(counter-next.last_counter);
        if(!delta || delta>=0x8000u)return false;
        uint64_t missing=(uint64_t)(delta-1u)*samples;
        if(UINT64_MAX-first<missing)return false;
        first+=missing;
    }
    if(UINT64_MAX-first<samples)return false;
    next.next_sample=first+samples;
    next.have_counter=timed;
    next.last_counter=counter;
    *out=(c3_bis_pcm_tag_t){.first_sample=first,.presentation_hus=target,
        .generation=s->generation,.enqueue_us=now,.counter=counter,.timed=timed,.plc=plc};
    *s=next;return true;
}
