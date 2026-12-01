#include "controller_audio_pair.h"
#include <string.h>
int controller_pair_offer(controller_pair_window_t *q,uint8_t bis,uint64_t counter,
    const uint8_t *data,unsigned length)
{
    if(!q || bis<1u || bis>2u || counter>CONTROLLER_PAIR_MASK ||
       (length!=0u && (length<20u || length>CONTROLLER_PAIR_MAX_BYTES)) || (length && !data))return -3;
    if(length && q->frame_bytes && length!=q->frame_bytes)return -3;
    if(!q->active) {
        if(!length)return 0;
        q->next=counter;q->active=true;
    }
    uint64_t delta=(counter-q->next)&CONTROLLER_PAIR_MASK;
    if(delta>=(UINT64_C(1)<<38))return -1;
    if(delta>=CONTROLLER_PAIR_SLOTS)return -2;
    if(!length)return 0;
    if(!q->frame_bytes)q->frame_bytes=(uint8_t)length;
    controller_pair_t *slot=&q->slots[counter%CONTROLLER_PAIR_SLOTS];
    if(!slot->mask || slot->counter!=counter){slot->counter=counter;slot->mask=0;slot->length[0]=0;slot->length[1]=0;}
    unsigned bit=1u<<(bis-1u);
    if(slot->mask&bit)return 0;
    memcpy(slot->data[bis-1u],data,length);slot->length[bis-1u]=(uint8_t)length;slot->mask|=bit;return 1;
}
uint8_t controller_pair_take(controller_pair_window_t *q,controller_pair_t *out)
{
    if(!q || !out || !q->active)return 0;
    controller_pair_t *slot=&q->slots[q->next%CONTROLLER_PAIR_SLOTS];
    out->counter=q->next;out->mask=slot->counter==q->next?slot->mask:0;
    for(unsigned c=0;c<2u;++c) {
        out->length[c]=0;
        if((out->mask&(1u<<c)) && slot->length[c]<=CONTROLLER_PAIR_MAX_BYTES) {
            out->length[c]=slot->length[c];
            memcpy(out->data[c],slot->data[c],slot->length[c]);
        }
    }
    slot->mask=0;q->next=(q->next+1u)&CONTROLLER_PAIR_MASK;return out->mask;
}
