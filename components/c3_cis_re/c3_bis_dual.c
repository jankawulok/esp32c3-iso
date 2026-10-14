#include "c3_bis_dual.h"
#include <string.h>
bool c3_bis_dual_init(c3_bis_dual_t *r,uint16_t bytes,uint32_t delay)
{
    if(!r || !bytes || bytes>C3_BIS_SDU_BYTES || !delay || delay>30000u)return false;
    memset(r,0,sizeof(*r));r->frame_bytes=bytes;
    return c3_bis_sdu_queue_init(&r->queue[0],delay) && c3_bis_sdu_queue_init(&r->queue[1],delay);
}
c3_bis_sdu_offer_t c3_bis_dual_offer(c3_bis_dual_t *r,uint8_t bis,
    uint16_t counter,uint64_t anchor,uint64_t now,uint8_t copy,
    const uint8_t *data,uint8_t bytes)
{
    if(!r || bis<1u || bis>2u || !data || bytes!=r->frame_bytes || copy>2u ||
       anchor>=C3_BIS_SDU_CLOCK_WRAP || now>=C3_BIS_SDU_CLOCK_WRAP)return C3_BIS_SDU_REJECTED;
    /* Reject a late first packet before seeding either timeline. */
    uint64_t age=(now+C3_BIS_SDU_CLOCK_WRAP-anchor)%C3_BIS_SDU_CLOCK_WRAP;
    if(!r->active && age<C3_BIS_SDU_CLOCK_WRAP/2u && age>=r->queue[0].delay_hus)
        return C3_BIS_SDU_LATE;
    if(!r->active) {
        for(unsigned i=0;i<2u;i++) {
            r->queue[i].active=true;r->queue[i].next=counter;r->queue[i].anchor_hus=anchor;
        }
        r->active=true;
    }
    unsigned i=bis-1u;
    c3_bis_sdu_offer_t result=c3_bis_sdu_queue_offer(&r->queue[i],counter,anchor,now,copy,data,bytes);
    switch(result) {
    case C3_BIS_SDU_ACCEPTED:++r->accepted[i];break;
    case C3_BIS_SDU_DUPLICATE:case C3_BIS_SDU_LATE_DUPLICATE:++r->duplicates[i];break;
    case C3_BIS_SDU_LATE:++r->late[i];break;
    case C3_BIS_SDU_STALE:++r->stale[i];break;
    default:++r->rejected[i];break;
    }
    return result;
}
bool c3_bis_dual_poll(c3_bis_dual_t *r,uint64_t now,c3_bis_dual_pair_t *out)
{
    if(!r || !out || !r->active || now>=C3_BIS_SDU_CLOCK_WRAP ||
       r->queue[0].next!=r->queue[1].next)return false;
    for(unsigned i=0;i<2u;i++) {
        uint64_t age=(now+C3_BIS_SDU_CLOCK_WRAP-r->queue[i].anchor_hus)%C3_BIS_SDU_CLOCK_WRAP;
        if(age>=C3_BIS_SDU_CLOCK_WRAP/2u || age<r->queue[i].delay_hus)return false;
    }
    uint64_t reference[2];
    for(unsigned i=0;i<2u;i++) {
        if(!c3_bis_sdu_queue_poll(&r->queue[i],now,&out->channel[i],&reference[i]))return false;
        if(out->channel[i].valid){++r->valid[i];if(out->channel[i].subevent)++r->recovered[i];}
        else ++r->lost[i];
    }
    out->anchor_hus=reference[0];return true;
}

bool c3_bis_dual_view(const c3_bis_dual_pair_t *pair,const c3_bis_timing_t *timing,
    c3_bis_receiver_frame_t out[2])
{
    if(!pair || !timing || !out || pair->channel[0].counter!=pair->channel[1].counter)return false;
    uint64_t sync,presentation;
    if(!c3_bis_timing_references(timing,pair->anchor_hus,&sync,&presentation))return false;
    c3_bis_receiver_frame_t frame[2];
    for(unsigned i=0;i<2u;i++) {
        const c3_bis_sdu_slot_t *s=&pair->channel[i];
        if(s->subevent>2u || (s->valid?(!s->length || s->length>C3_BIS_SDU_BYTES):s->length!=0u))return false;
        frame[i]=(c3_bis_receiver_frame_t){.payload=s->valid?s->payload:NULL,
            .length=s->valid?s->length:0u,.event_counter=s->counter,.valid=s->valid,
            .selected_subevent=s->subevent,.anchor_hus=pair->anchor_hus,
            .sync_hus=sync,.presentation_hus=presentation};
    }
    out[0]=frame[0];out[1]=frame[1];return true;
}
