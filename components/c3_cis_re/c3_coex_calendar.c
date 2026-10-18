#include "c3_coex_calendar.h"
#define PERIOD_HUS 20000u
static bool offset(uint32_t base_c,uint32_t base_f,uint32_t c,uint32_t f,int32_t *out)
{
    if(base_c>0x0fffffffu || c>0x0fffffffu || base_f>=625u || f>=625u)return false;
    uint32_t d=(c-base_c)&0x0fffffffu;
    int32_t ticks=d<0x08000000u?(int32_t)d:-(int32_t)(0x10000000u-d);
    if(ticks < -33 || ticks>33)return false;
    *out=ticks*625+(int32_t)f-(int32_t)base_f;return true;
}
static void gap_add(c3_coex_calendar_t *p,uint32_t begin,uint32_t end)
{
    if(p->captured_offset_hus>0 && begin<(uint32_t)p->captured_offset_hus)
        begin=(uint32_t)p->captured_offset_hus;
    if(begin>=end)return;
    p->gap[p->count++]=(c3_coex_gap_t){begin,end};
    p->total_free_hus+=end-begin;
    if(end-begin>p->largest_free_hus)p->largest_free_hus=end-begin;
}
bool c3_coex_calendar_build(const c3_coex_calendar_snapshot_t *s,uint32_t setup,
    uint32_t tail,c3_coex_calendar_t *out)
{
    if(!s || !out || !s->generation || s->payload_count>=(UINT64_C(1)<<39) ||
       (uint16_t)s->payload_count!=s->bis_counter || (s->canceled_mask&~0x36u) ||
       setup>=PERIOD_HUS || tail>=PERIOD_HUS)return false;
    const c3_split_plan_t *p=&s->plan;
    c3_coex_calendar_t r={.generation=s->generation,.payload_count=s->payload_count,
        .base_coarse=p->window[0].coarse,.base_fine=p->window[0].fine,.canceled_mask=s->canceled_mask};
    int32_t captured;
    if(!offset(r.base_coarse,r.base_fine,s->captured_coarse,s->captured_fine,&captured) ||
       captured < -(int32_t)PERIOD_HUS || captured >= (int32_t)PERIOD_HUS)return false;
    r.captured_offset_hus=captured;
    uint32_t previous=0u,reserved=0u,raw_gaps=0u,occupied_until=0u;
    uint16_t activities=0u;
    for(unsigned i=0;i<7u;i++) {
        const c3_split_window_t *w=&p->window[i];int32_t signed_start;
        if(!offset(r.base_coarse,r.base_fine,w->coarse,w->fine,&signed_start) || signed_start<0 ||
           !w->activity || w->activity>9u || (activities&(1u<<w->activity)) ||
           w->bis_index!=(i<6u?i/3u+1u:0u) || w->copy_index!=(i<6u?i%3u:0u) ||
           w->duration_hus<625u || w->duration_hus>PERIOD_HUS)return false;
        uint32_t start=(uint32_t)signed_start,end=start+w->duration_hus;
        if(start<previous || end>PERIOD_HUS)return false;
        activities|=(uint16_t)(1u<<w->activity);
        if(i)raw_gaps+=start-previous;
        previous=end;reserved+=w->duration_hus;
        if(s->canceled_mask&(1u<<i))continue;
        uint32_t protected_start=start>setup?start-setup:0u;
        uint32_t protected_end=end+tail<PERIOD_HUS?end+tail:PERIOD_HUS;
        if(protected_start>occupied_until)gap_add(&r,occupied_until,protected_start);
        if(protected_end>occupied_until)occupied_until=protected_end;
    }
    if(reserved!=p->reserved_hus || previous!=p->envelope_hus || raw_gaps!=p->gap_hus)return false;
    /* No canceled mask is projected into the next BIG. Its first callback/setup
     * can already occupy the end of this interval. */
    uint32_t horizon=PERIOD_HUS-setup;
    if(occupied_until<horizon)gap_add(&r,occupied_until,horizon);
    *out=r;return true;
}
c3_coex_fit_t c3_coex_calendar_query(const c3_coex_calendar_t *p,uint32_t generation,
    uint64_t payload,uint32_t coarse,uint32_t fine,uint32_t duration,uint32_t lead)
{
    if(!p || !generation || !duration || duration>PERIOD_HUS || lead>PERIOD_HUS || p->count>C3_COEX_GAP_CAPACITY)
        return C3_COEX_ARGUMENT;
    if(p->generation!=generation || p->payload_count!=payload)return C3_COEX_STALE;
    int32_t start;
    if(!offset(p->base_coarse,p->base_fine,coarse,fine,&start))return C3_COEX_ARGUMENT;
    if(start<0 || start<p->captured_offset_hus ||
       (uint32_t)start+duration>PERIOD_HUS)return C3_COEX_OUTSIDE;
    if((uint32_t)(start-p->captured_offset_hus)<lead)return C3_COEX_TOO_SOON;
    for(unsigned i=0;i<p->count;i++)if((uint32_t)start>=p->gap[i].begin_hus &&
        (uint32_t)start+duration<=p->gap[i].end_hus)return C3_COEX_FIT;
    return C3_COEX_CONFLICT;
}
