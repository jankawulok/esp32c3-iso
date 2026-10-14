#include "c3_bis_encoded.h"
bool c3_bis_encoded_init(c3_bis_encoded_t *s,uint8_t first,uint8_t channels,
    uint16_t bytes,const c3_bis_timing_t *timing,uint32_t delay,c3_bis_dual_t *dual,
    c3_bis_encoded_submit_t submit,void *context)
{
    uint64_t sync,presentation;
    if(!s || !first || first>2u || !channels || channels>2u || first+channels>3u ||
       !bytes || bytes>C3_BIS_SDU_BYTES || !delay || delay>30000u ||
       !c3_bis_timing_references(timing,0,&sync,&presentation) ||
       (channels==1u?(!submit || dual!=NULL):(!dual || submit!=NULL)))return false;
    if(channels==2u && !c3_bis_dual_init(dual,bytes,delay))return false;
    *s=(c3_bis_encoded_t){.ready=true,.first_bis=first,.channels=channels,
        .frame_bytes=bytes,.timing=*timing,.dual=dual,.submit=submit,.context=context};
    return true;
}
c3_bis_encoded_offer_t c3_bis_encoded_offer(c3_bis_encoded_t *s,uint8_t bis,
    uint16_t counter,uint64_t anchor,uint64_t now,uint8_t copy,const uint8_t *payload,uint16_t bytes)
{
    if(!s || !s->ready || !payload || bytes!=s->frame_bytes || copy>2u ||
       bis<s->first_bis || bis>=s->first_bis+s->channels ||
       anchor>=C3_BIS_SDU_CLOCK_WRAP || now>=C3_BIS_SDU_CLOCK_WRAP)return C3_BIS_ENCODED_REJECTED;
    if(s->channels==1u)return s->submit(counter,anchor,copy,payload,(uint8_t)bytes,s->context)?
        C3_BIS_ENCODED_ACCEPTED:C3_BIS_ENCODED_BACKPRESSURE;
    switch(c3_bis_dual_offer(s->dual,bis,counter,anchor,now,copy,payload,(uint8_t)bytes)) {
    case C3_BIS_SDU_ACCEPTED:return C3_BIS_ENCODED_ACCEPTED;
    case C3_BIS_SDU_DUPLICATE:case C3_BIS_SDU_LATE_DUPLICATE:return C3_BIS_ENCODED_DUPLICATE;
    case C3_BIS_SDU_STALE:return C3_BIS_ENCODED_STALE;
    case C3_BIS_SDU_LATE:return C3_BIS_ENCODED_LATE;
    default:return C3_BIS_ENCODED_REJECTED;
    }
}
bool c3_bis_encoded_pair_take(c3_bis_encoded_t *s,uint64_t now,c3_bis_dual_pair_t *out)
{
    return s && s->ready && s->channels==2u && s->dual && c3_bis_dual_poll(s->dual,now,out);
}
bool c3_bis_encoded_admit(c3_bis_encoded_t *s,const c3_bis_sdu_delivery_t *d,
    c3_bis_receiver_frame_t *out,c3_bis_sequence_result_t *result,uint16_t *missing)
{
    c3_bis_receiver_frame_t frame;
    if(!s || !s->ready || s->channels!=1u || !d || !out || !result || !missing ||
       !c3_bis_sdu_view(d,&frame) || (frame.valid && frame.length!=s->frame_bytes) ||
       frame.selected_subevent>2u || frame.anchor_hus>=C3_BIS_SDU_CLOCK_WRAP ||
       frame.sync_hus>=C3_BIS_SDU_CLOCK_WRAP || frame.presentation_hus>=C3_BIS_SDU_CLOCK_WRAP)return false;
    *result=c3_bis_delivery_sequence_accept(&s->sequence,frame.event_counter,missing);
    if(*result==C3_BIS_SEQUENCE_FORWARD)*out=frame;
    return true;
}

unsigned c3_bis_encoded_dual_pending(const c3_bis_encoded_t *s)
{
    if(!s || !s->ready || s->channels!=2u || !s->dual)return 0u;
    unsigned count=0;
    for(unsigned i=0;i<2u;i++)for(unsigned j=0;j<C3_BIS_SDU_SLOTS;j++)
        count+=s->dual->queue[i].slots[j].valid;
    return count;
}
