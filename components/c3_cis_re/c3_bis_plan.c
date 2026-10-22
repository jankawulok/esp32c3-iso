#include "c3_bis_plan.h"
#include "c3_bis_channel.h"
#include <stddef.h>
bool c3_bis_plan_build(const c3_biginfo_t *info, uint64_t start,
                       c3_bis_plan_t *plan)
{
    return c3_bis_plan_build_index(info,start,1,plan);
}

bool c3_bis_plan_build_index(const c3_biginfo_t *info,uint64_t start,
                             uint8_t bis_index,c3_bis_plan_t *plan)
{
    if (!info || !plan || start >= C3_BT_CLOCK_WRAP_HUS ||
        info->payload_count >= (UINT64_C(1)<<39) ||
        !info->num_bis || info->num_bis>2 || !bis_index || bis_index>info->num_bis ||
        info->bn != 1 || info->pto != 0 ||
        info->phy != 1 || info->framed || info->iso_interval < 4 || info->iso_interval > 3200 ||
        info->nse == 0 || info->nse > C3_BIS_PLAN_SUBEVENTS ||
        !info->irc || info->irc != info->nse || info->offset_units > 1 ||
        !info->max_pdu || !info->max_sdu || info->max_sdu > info->max_pdu ||
        (info->nse > 1 && !info->sub_interval_us)) return false;
    uint32_t offset_us = info->offset * (info->offset_units ? 300u : 30u);
    uint32_t interval_us = info->iso_interval * 1250u;
    uint64_t bis_offset_us=(uint64_t)(bis_index-1u)*info->bis_spacing_us;
    uint64_t span_us=(uint64_t)(info->num_bis-1u)*info->bis_spacing_us+
        (uint64_t)(info->nse-1u)*info->sub_interval_us;
    if (info->num_bis>1u) {
        uint32_t packet_us=4u*(11u+info->max_pdu);
        bool sequential=(uint64_t)info->bis_spacing_us >=
            (uint64_t)info->nse*info->sub_interval_us;
        bool interleaved=(uint64_t)info->sub_interval_us >=
            (uint64_t)info->num_bis*info->bis_spacing_us;
        if (!info->bis_spacing_us || (!sequential && !interleaved) ||
            info->bis_spacing_us<packet_us+150u ||
            (info->nse>1 && info->sub_interval_us<packet_us+150u) ||
            span_us+packet_us+150u>interval_us) return false;
    }
    if (offset_us <= 600 || (info->offset_units && offset_us < 491460u) ||
        (uint64_t)(info->nse - 1) * info->sub_interval_us >= interval_us)
        return false;
    c3_bis_plan_t result = {0};
    result.anchor_hus = (start + 2u * ((uint64_t)offset_us+bis_offset_us)) % C3_BT_CLOCK_WRAP_HUS;
    result.payload_count = info->payload_count;
    result.event_counter = (uint16_t)result.payload_count;
    result.uncertainty_hus = info->offset_units ? 600u : 60u;
    result.count = info->nse;
    result.bis_index=bis_index;
    if (!c3_biginfo_radio_parameters(info->seed_access_address, info->base_crc_init,
                                     bis_index, &result.access_address, &result.crc_init)) return false;
    c3_bis_channel_t channel;
    if (!c3_bis_channel_event(&channel, info->channel_map, result.access_address,
                              result.event_counter, &result.channel[0])) return false;
    for (unsigned sub = 0; sub < result.count; ++sub) {
        result.start_hus[sub] = (result.anchor_hus +
            2u * (uint64_t)sub * info->sub_interval_us) % C3_BT_CLOCK_WRAP_HUS;
        if (sub && !c3_bis_channel_next(&channel, &result.channel[sub])) return false;
    }
    *plan = result;
    return true;
}

static bool advance(c3_bis_plan_t *plan, const c3_biginfo_t *info,
                    uint64_t now,uint32_t lead,bool remaining,bool have_previous,uint64_t previous)
{
    if (!plan || !info || now >= C3_BT_CLOCK_WRAP_HUS ||
        plan->anchor_hus >= C3_BT_CLOCK_WRAP_HUS ||
        plan->payload_count >= (UINT64_C(1)<<39) ||
        (uint16_t)plan->payload_count != plan->event_counter || info->iso_interval < 4 ||
        info->iso_interval > 3200 || info->bn != 1 || info->nse != plan->count ||
        plan->count == 0 || plan->count > C3_BIS_PLAN_SUBEVENTS) return false;
    uint64_t deadline = (now + lead) % C3_BT_CLOCK_WRAP_HUS;
    uint64_t interval = (uint64_t)info->iso_interval * 2500u;
    uint64_t tail=remaining?2u*(uint64_t)(plan->count-1u)*info->sub_interval_us:0;
    if(tail>=interval || (have_previous && previous>=(UINT64_C(1)<<39)))return false;
    uint64_t reference=(plan->anchor_hus+tail)%C3_BT_CLOCK_WRAP_HUS;
    uint64_t delta = (deadline + C3_BT_CLOCK_WRAP_HUS - reference) % C3_BT_CLOCK_WRAP_HUS;
    uint64_t skipped = delta < C3_BT_CLOCK_WRAP_HUS / 2 ? (delta + interval - 1) / interval : 0;
    c3_bis_plan_t next = *plan;
    next.anchor_hus = (next.anchor_hus + skipped * interval) % C3_BT_CLOCK_WRAP_HUS;
    next.payload_count = (next.payload_count + skipped) & ((UINT64_C(1)<<39)-1u);
    if(have_previous) {
        uint64_t distance=(next.payload_count+(UINT64_C(1)<<39)-previous)&((UINT64_C(1)<<39)-1u);
        if(distance>=(UINT64_C(1)<<38))return false;
        if(!distance) {
            next.anchor_hus=(next.anchor_hus+interval)%C3_BT_CLOCK_WRAP_HUS;
            next.payload_count=(next.payload_count+1u)&((UINT64_C(1)<<39)-1u);
        }
    }
    next.event_counter = (uint16_t)next.payload_count;
    c3_bis_channel_t channels;
    if (!c3_bis_channel_event(&channels, info->channel_map, next.access_address,
                              next.event_counter, &next.channel[0])) return false;
    for (unsigned i = 0; i < next.count; ++i) {
        next.start_hus[i] = (next.anchor_hus + 2u * (uint64_t)i * info->sub_interval_us) % C3_BT_CLOCK_WRAP_HUS;
        if (i && !c3_bis_channel_next(&channels, &next.channel[i])) return false;
    }
    *plan = next;
    return true;
}

bool c3_bis_plan_advance(c3_bis_plan_t *p,const c3_biginfo_t *i,uint64_t now,uint32_t lead)
{ return advance(p,i,now,lead,false,false,0); }
bool c3_bis_plan_advance_remaining(c3_bis_plan_t *p,const c3_biginfo_t *i,
    uint64_t now,uint32_t lead,bool have_previous,uint64_t previous)
{ return advance(p,i,now,lead,true,have_previous,previous); }

bool c3_bis_plan_reselect(const c3_biginfo_t *info,c3_bis_plan_t *plan,uint8_t index)
{
    if(!info || !plan || !index || index>info->num_bis || info->num_bis>2u ||
       !plan->bis_index || plan->bis_index>info->num_bis ||
       plan->anchor_hus>=C3_BT_CLOCK_WRAP_HUS || plan->count!=info->nse) return false;
    c3_bis_plan_t next=*plan;
    uint64_t old_offset=2u*(uint64_t)(plan->bis_index-1u)*info->bis_spacing_us;
    uint64_t new_offset=2u*(uint64_t)(index-1u)*info->bis_spacing_us;
    next.anchor_hus=(plan->anchor_hus+C3_BT_CLOCK_WRAP_HUS-old_offset+new_offset)%C3_BT_CLOCK_WRAP_HUS;
    if(!c3_biginfo_radio_parameters(info->seed_access_address,info->base_crc_init,index,
        &next.access_address,&next.crc_init)) return false;
    c3_bis_channel_t channels;
    if(!c3_bis_channel_event(&channels,info->channel_map,next.access_address,next.event_counter,&next.channel[0]))return false;
    for(unsigned i=0;i<next.count;i++) {
        next.start_hus[i]=(next.anchor_hus+2u*(uint64_t)i*info->sub_interval_us)%C3_BT_CLOCK_WRAP_HUS;
        if(i && !c3_bis_channel_next(&channels,&next.channel[i]))return false;
    }
    next.bis_index=index;*plan=next;return true;
}

bool c3_bis_plan_select_receive(const c3_biginfo_t *info,const c3_bis_plan_t *plans,
    unsigned count,uint64_t now,uint32_t lead,const bool delivered[2],
    const uint64_t counters[2],c3_bis_plan_t *selected,uint8_t *copy)
{
    if(!info || !plans || !count || count>2u || now>=C3_BT_CLOCK_WRAP_HUS ||
       lead>20000u || !delivered || !counters || !selected || !copy)return false;
    bool found=false;uint64_t best=C3_BT_CLOCK_WRAP_HUS/2u;
    c3_bis_plan_t result;uint8_t result_copy=0;
    for(unsigned n=0;n<count;++n) {
        c3_bis_plan_t candidate=plans[n];
        if(candidate.bis_index<1u || candidate.bis_index>2u)return false;
        unsigned b=candidate.bis_index-1u;
        /* The radio reservation starts250us before packet start. */
        if(!c3_bis_plan_advance_remaining(&candidate,info,now,lead+500u,
            delivered[b],counters[b]))return false;
        for(unsigned i=0;i<candidate.count;++i) {
            uint64_t start=(candidate.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS;
            uint64_t distance=(start+C3_BT_CLOCK_WRAP_HUS-now)%C3_BT_CLOCK_WRAP_HUS;
            if(distance>=lead && distance<best) {
                found=true;best=distance;result=candidate;result_copy=(uint8_t)i;
            }
        }
    }
    if(!found)return false;
    *selected=result;*copy=result_copy;return true;
}
