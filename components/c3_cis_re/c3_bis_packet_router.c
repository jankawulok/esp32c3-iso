#include "c3_bis_packet_router.h"
#include "c3_bis_pdu.h"
#include "c3_bis_sdu_queue.h"
bool c3_bis_packet_router_init(c3_bis_packet_router_t *r,uint8_t first,
    uint8_t channels,uint16_t bytes,uint8_t slot,
    bool (*publish)(const c3_big_channel_map_ind_t *,uint8_t,void *),
    bool (*admit)(const c3_big_control_packet_t *,void *),void *context)
{
    if(!r || !first || first>2u || !channels || channels>2u ||
       first+channels>3u || !bytes || bytes>C3_BIS_SDU_BYTES || slot<2u || slot>6u || !publish)return false;
    *r=(c3_bis_packet_router_t){.ready=true,.first_bis=first,.channels=channels,
        .frame_bytes=bytes,.control_slot=slot,.publish_map=publish,.admit_map=admit,.context=context};
    return true;
}
c3_bis_packet_kind_t c3_bis_packet_route(c3_bis_packet_router_t *r,
    const c3_bis_packet_t *p,c3_bis_packet_result_t *out)
{
    if(!out)return C3_BIS_PACKET_REJECTED;
    *out=(c3_bis_packet_result_t){.kind=C3_BIS_PACKET_REJECTED,.applied=C3_BIG_CONTROL_APPLY_INVALID};
    if(!r || !r->ready || !p || !p->payload || !p->length || p->length>255u)return out->kind;
    if(p->slot==r->control_slot) {
        if(p->bis_index || p->copy_index ||
           !c3_big_control_packet_decode(p->header,p->payload,p->length,p->counter,&out->control))return out->kind;
        out->kind=C3_BIS_PACKET_CONTROL;out->control_decoded=true;
        if(out->control.kind==C3_BIG_CONTROL_MAP && r->admit_map && !r->admit_map(&out->control,r->context)) {
            out->kind=C3_BIS_PACKET_FILTERED;return out->kind;
        }
        out->applied=c3_big_control_apply(&out->control,&r->watch,&r->terminated,
            &r->termination,r->publish_map,r->context);
        return out->kind;
    }
    if(r->terminated || r->watch.fault) {
        out->kind=C3_BIS_PACKET_BLOCKED;return out->kind;
    }
    if(p->slot>r->control_slot || p->bis_index<r->first_bis ||
       p->bis_index>=r->first_bis+r->channels || p->copy_index>2u || p->length!=r->frame_bytes)
        return out->kind;
    c3_bis_header_t header;
    c3_bis_header_decode((uint16_t)p->header|((uint16_t)p->length<<8),&header);
    if(!c3_bis_header_is_unframed_audio(&header))return out->kind;
    c3_big_control_watch_audio(&r->watch,p->counter,header.cssn);
    out->kind=r->watch.fault?C3_BIS_PACKET_BLOCKED:C3_BIS_PACKET_AUDIO;
    return out->kind;
}
