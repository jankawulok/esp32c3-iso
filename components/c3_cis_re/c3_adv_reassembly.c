#include "c3_adv_reassembly.h"
#include <string.h>
c3_adv_result_t c3_adv_sync_assembly_feed(c3_adv_sync_assembly_t *state,
    uint32_t current_epoch,uint32_t report_epoch,uint16_t handle,
    uint32_t sequence,uint64_t now_us,uint8_t status,
    const uint8_t *data,size_t length,const uint8_t **out,size_t *out_length)
{
    if (!state || !out || !out_length || report_epoch!=current_epoch)
        return C3_ADV_DROPPED;
    if (state->epoch!=report_epoch) {
        memset(&state->assembly,0,sizeof state->assembly);
        state->epoch=report_epoch;
    }
    return c3_adv_reassembly_feed(&state->assembly,handle,sequence,now_us,
                                 status,data,length,out,out_length);
}
c3_adv_result_t c3_adv_reassembly_feed(c3_adv_reassembly_t *s,
    uint16_t handle, uint32_t seq, uint64_t now, uint8_t status,
    const uint8_t *data, size_t length, const uint8_t **out, size_t *out_length)
{
    if(!s || !out || !out_length) return C3_ADV_DROPPED;
    if(s->bound && s->handle!=handle) return C3_ADV_DROPPED;
    if(!s->bound) {s->bound=true;s->handle=handle;}
    if(seq!=s->sequence+1u || (s->active &&
        (now<s->last_us || now-s->last_us>C3_ADV_REASSEMBLY_TIMEOUT_US))) {
        s->discard=true;s->length=0;
    }
    s->sequence=seq;s->last_us=now;
    if(status!=0 && status!=1) {
        s->length=0;s->active=false;s->discard=false;
        return C3_ADV_DROPPED; /* Controller terminates truncated/failed report. */
    }
    if((length && !data) || length>sizeof s->data-s->length) {
        s->discard=true;s->length=0;
    }
    if(s->discard) {
        s->active=status==1;
        if(!s->active) s->discard=false;
        return C3_ADV_DROPPED;
    }
    if(!s->active) s->length=0;
    if(length) memcpy(s->data+s->length,data,length);
    s->length+=(uint16_t)length;
    s->active=status==1;
    if(s->active) return C3_ADV_WAIT;
    *out=s->data;*out_length=s->length;
    s->length=0;
    return C3_ADV_COMPLETE;
}
