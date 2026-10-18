#include "c3_split_reservation.h"
#if defined(ESP_PLATFORM) && defined(__riscv)
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif
bool IRAM_ATTR c3_split_plan_build(const c3_radio_job_spec_t specs[C3_SPLIT_COUNT],
    uint32_t pre,uint32_t audio,uint32_t control,c3_split_plan_t *out)
{
    if(!specs || !out || pre>624u || audio<625u || control<625u ||
       audio>20000u || control>20000u || pre>=audio || pre>=control)return false;
    c3_split_plan_t p={0};uint16_t ids=0;uint32_t previous_end=0;
    for(unsigned i=0;i<C3_SPLIT_COUNT;i++) {
        const c3_radio_job_spec_t *s=&specs[i];
        if(s->coarse>0x0fffffffu || s->fine>624u || !s->activity || s->activity>9u ||
           (ids&(1u<<s->activity)) || s->channel>36u || s->subevent!=i ||
           s->bis_counter!=specs[0].bis_counter || !s->payload_count_valid ||
           s->payload_count!=specs[0].payload_count ||
           s->bis_index!=(i<6u?i/3u+1u:0u) || s->copy_index!=(i<6u?i%3u:0u))return false;
        ids|=(uint16_t)(1u<<s->activity);
        uint32_t delta=(s->coarse-specs[0].coarse)&0x0fffffffu;
        if(delta>32u)return false;
        int32_t signed_offset=(int32_t)(delta*625u)+(int32_t)s->fine-(int32_t)specs[0].fine;
        if(signed_offset<0)return false;
        uint32_t offset=(uint32_t)signed_offset;
        uint32_t duration=i<6u?audio:control;
        if(offset>=20000u || (i && offset<previous_end) || offset+duration>20000u)return false;
        if(i)p.gap_hus+=(uint32_t)(offset-previous_end);
        previous_end=offset+duration;
        uint32_t start_coarse=s->coarse,start_fine=s->fine;
        if(start_fine<pre){start_coarse=(start_coarse-1u)&0x0fffffffu;start_fine+=625u;}
        start_fine-=pre;
        p.window[i]=(c3_split_window_t){.coarse=start_coarse,.fine=start_fine,
            .duration_hus=duration,.activity=s->activity,.bis_index=s->bis_index,.copy_index=s->copy_index};
        p.reserved_hus+=duration;
    }
    p.envelope_hus=(uint32_t)previous_end;
    *out=p;return true;
}
bool IRAM_ATTR c3_split_plan_rebase(c3_split_plan_t *plan,uint32_t coarse,uint32_t fine)
{
    if(!plan || coarse>0x0fffffffu || fine>624u || !plan->reserved_hus ||
       plan->envelope_hus>20000u)return false;
    c3_split_plan_t p=*plan;
    uint32_t old_coarse=p.window[0].coarse,old_fine=p.window[0].fine;
    for(unsigned i=0;i<C3_SPLIT_COUNT;i++) {
        if(p.window[i].coarse>0x0fffffffu || p.window[i].fine>624u)return false;
        uint32_t delta=(p.window[i].coarse-old_coarse)&0x0fffffffu;
        if(delta>32u)return false;
        int32_t offset=(int32_t)(delta*625u)+(int32_t)p.window[i].fine-(int32_t)old_fine;
        if(offset<0 || offset>=20000)return false;
        uint32_t time=fine+(uint32_t)offset;
        p.window[i].coarse=(coarse+time/625u)&0x0fffffffu;p.window[i].fine=time%625u;
    }
    *plan=p;return true;
}
