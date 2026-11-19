#include "c3_bis_rate_feedback.h"
#include <limits.h>
#ifndef C3_CIS_RE_I2S_RATE_CENTER
#define C3_CIS_RE_I2S_RATE_CENTER 0
#endif
#define WRAP (625ULL<<28)
bool c3_bis_rate_feedback_init(c3_bis_rate_feedback_t *s,uint32_t gen)
{
    if(!s || !gen)return false;
    *s=(c3_bis_rate_feedback_t){.generation=gen};return true;
}
bool c3_bis_rate_feedback_sample(c3_bis_rate_feedback_t *s,uint32_t gen,
    uint64_t now,int32_t error,uint32_t uncertainty,bool valid,int32_t *out)
{
    if(!s || !out || !s->generation || gen!=s->generation || s->faulted)return false;
    if(!valid || uncertainty>100u){++s->rejected;return false;}
    if((s->last_sample_us && (now<=s->last_sample_us || now-s->last_sample_us>2000000u)) ||
       error < -2000 || error>2000 || s->count>=512u) {
        s->fault_reason=(s->last_sample_us && now<=s->last_sample_us)?1u:
            (s->last_sample_us && now-s->last_sample_us>2000000u)?2u:
            (error < -2000 || error>2000)?3u:4u;
        s->faulted=true;++s->rejected;return false;
    }
    s->last_sample_us=now;
    if(uncertainty>s->max_uncertainty)s->max_uncertainty=uncertainty;
    if(!s->count)s->window_start_us=now;
    s->error_sum+=error;++s->count;
    if(now-s->window_start_us<1000000u)return false;
    if(s->count<20u){s->fault_reason=5;s->faulted=true;++s->rejected;return false;}
    int32_t mean=(int32_t)(s->error_sum/s->count);
    if(!s->baseline_valid){s->baseline_us=mean;s->baseline_valid=true;}
    int32_t command=s->command_ppm;
#if C3_CIS_RE_I2S_RATE_CENTER
    bool update=c3_bis_rate_center_observe(&s->center,now,mean-s->baseline_us,&command);
#else
    bool update=c3_playout_shadow_observe(&s->control,gen,now,mean-s->baseline_us,
        s->max_uncertainty,true,&command);
#endif
    s->count=0;s->error_sum=0;s->max_uncertainty=0;++s->windows;
    if(s->control.reacquire_required){s->fault_reason=6;s->faulted=true;}
    if(update){s->command_ppm=command;*out=command;}
    return update;
}
bool c3_bis_rate_physical_target(const c3_bis_pcm_tag_t *tag,uint32_t gen,
    uint64_t origin,uint32_t ordinal,uint64_t *out)
{
    if(!tag || !out || !tag->timed || tag->plc || !gen || tag->generation!=gen ||
       !ordinal || tag->presentation_hus>=WRAP || origin>UINT64_MAX-(uint64_t)ordinal*240u)return false;
    uint64_t sample=origin+(uint64_t)ordinal*240u;
    uint64_t distance=sample>=tag->first_sample?sample-tag->first_sample:tag->first_sample-sample;
    if(distance>4800u)return false;
    uint64_t offset=distance*2000000u/48000u;
    *out=sample>=tag->first_sample?(tag->presentation_hus+offset)%WRAP:
        (tag->presentation_hus+WRAP-offset)%WRAP;
    return true;
}
