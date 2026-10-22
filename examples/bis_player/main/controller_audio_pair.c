#include "controller_audio_pair.h"
#include <string.h>
int controller_pair_offer(controller_pair_window_t *q,uint8_t bis,uint64_t counter,
    const uint8_t *data,unsigned length)
{
    if(!q || bis<1u || bis>2u || counter>CONTROLLER_PAIR_MASK ||
       (length!=0u && length!=100u) || (length && !data))return -3;
    if(!q->active) {
        if(!length)return 0;
        q->next=counter;q->active=true;
    }
    uint64_t delta=(counter-q->next)&CONTROLLER_PAIR_MASK;
    if(delta>=(UINT64_C(1)<<38))return -1;
    if(delta>=CONTROLLER_PAIR_SLOTS)return -2;
    if(!length)return 0;
    controller_pair_t *slot=&q->slots[counter%CONTROLLER_PAIR_SLOTS];
    if(!slot->mask || slot->counter!=counter){slot->counter=counter;slot->mask=0;}
    unsigned bit=1u<<(bis-1u);
    if(slot->mask&bit)return 0;
    memcpy(slot->data[bis-1u],data,100);slot->mask|=bit;return 1;
}
uint8_t controller_pair_take(controller_pair_window_t *q,controller_pair_t *out)
{
    if(!q || !out || !q->active)return 0;
    controller_pair_t *slot=&q->slots[q->next%CONTROLLER_PAIR_SLOTS];
    out->counter=q->next;out->mask=slot->counter==q->next?slot->mask:0;
    for(unsigned c=0;c<2u;++c)if(out->mask&(1u<<c))memcpy(out->data[c],slot->data[c],100);
    slot->mask=0;q->next=(q->next+1u)&CONTROLLER_PAIR_MASK;return out->mask;
}
