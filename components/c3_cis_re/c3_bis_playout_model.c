#include "c3_bis_playout_model.h"
#include <limits.h>
#include <stddef.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define MODEL_IRAM IRAM_ATTR
#else
#define MODEL_IRAM
#endif
bool c3_playout_dma_init(c3_playout_dma_model_t *s,uint32_t gen,unsigned slots,unsigned block)
{
    if(!s || !gen || !slots || slots>C3_PLAYOUT_DMA_MAX || !block || block>480u)return false;
    *s=(c3_playout_dma_model_t){.generation=gen,.slots=slots,.block_samples=block};
    for(unsigned i=0;i<slots;i++)s->slot[i]=(c3_playout_dma_slot_t){.epoch=1,.leased=true};
    return true;
}
bool c3_playout_dma_lease(const c3_playout_dma_model_t *s,unsigned i,uint32_t *token)
{
    if(!s || !token || i>=s->slots || !s->slot[i].leased)return false;
    *token=s->slot[i].epoch;return true;
}
bool c3_playout_dma_commit(c3_playout_dma_model_t *s,unsigned i,uint32_t gen,uint32_t token,
    unsigned off,unsigned count,uint64_t first)
{
    if(!s || gen!=s->generation || i>=s->slots || !count || off>s->block_samples || count>s->block_samples-off)return false;
    c3_playout_dma_slot_t *d=&s->slot[i];
    if(!d->leased || token!=d->epoch || off!=d->filled)return false;
    if(first>UINT64_MAX-count)return false;
    if(off && (d->first_sample>UINT64_MAX-off || first!=d->first_sample+off)) {
        d->known=false;d->leased=false;return false;
    }
    if(!off)d->first_sample=first;
    d->filled+=count;d->known=d->filled==s->block_samples;
    return true;
}
bool MODEL_IRAM c3_playout_dma_eof(c3_playout_dma_model_t *s,uint32_t gen,unsigned i,uint64_t *first)
{
    if(!s || !first || gen!=s->generation || i>=s->slots)return false;
    c3_playout_dma_slot_t *d=&s->slot[i];
    bool known=d->known && d->filled==s->block_samples;
    if(known)*first=d->first_sample;
    uint32_t next=d->epoch+1;
    *d=(c3_playout_dma_slot_t){.epoch=next,.leased=next!=0};
    return known;
}
static bool delta_hus(uint64_t now,uint64_t old,uint64_t wrap,int64_t *delta)
{
    if(now>=wrap || old>=wrap)return false;
    uint64_t forward=now>=old?now-old:wrap-old+now;
    if(forward==wrap/2)return false;
    *delta=forward<wrap/2?(int64_t)forward:-(int64_t)(wrap-forward);
    return true;
}
bool c3_playout_clock_init(c3_playout_clock_map_t *s,uint32_t gen,uint64_t wrap)
{
    if(!s || !gen || wrap<120000000u || wrap>INT64_MAX || wrap%2)return false;
    *s=(c3_playout_clock_map_t){.generation=gen,.wrap_hus=wrap};return true;
}
bool c3_playout_clock_observe(c3_playout_clock_map_t *s,uint64_t raw,uint64_t before,uint64_t after)
{
    if(!s || !s->generation || raw>=s->wrap_hus || after<before || after-before>50u)return false;
    uint64_t mid=before+(after-before)/2;
    uint32_t uncertainty=(uint32_t)((after-before+1)/2)+1u;
    if(!s->initialized) {
        s->initialized=true;s->raw_hus=raw;s->extended_hus=raw;s->local_us=mid;
        s->uncertainty_us=uncertainty;return true;
    }
    int64_t delta;
    if(!delta_hus(raw,s->raw_hus,s->wrap_hus,&delta) || delta<2000000 || delta>60000000 || mid<=s->local_us)return false;
    uint64_t us=mid-s->local_us;
    if(us>30020000u)return false;
    int64_t error=(int64_t)(us*2)-(int64_t)delta;
    if(error>delta/2000 || error<-(delta/2000))return false; /*500ppm*/
    if(s->extended_hus>UINT64_MAX-(uint64_t)delta)return false;
    s->span_hus=(uint64_t)delta;s->span_us=us;
    s->extended_hus+=(uint64_t)delta;s->raw_hus=raw;s->local_us=mid;
    /* Both bracketing endpoints contribute to fitted slope uncertainty. */
    s->uncertainty_us=uncertainty>s->uncertainty_us?uncertainty:s->uncertainty_us;
    s->ready=true;return true;
}
bool c3_playout_clock_project(const c3_playout_clock_map_t *s,uint64_t raw,uint64_t *out,uint32_t *unc)
{
    if(!s || !out || !unc || !s->ready || !s->span_hus)return false;
    int64_t delta;
    if(!delta_hus(raw,s->raw_hus,s->wrap_hus,&delta) || delta>4000000 || delta< -4000000)return false;
    int64_t us=delta*(int64_t)s->span_us/(int64_t)s->span_hus;
    if((us<0 && s->local_us<(uint64_t)-us) || (us>0 && s->local_us>UINT64_MAX-(uint64_t)us))return false;
    uint64_t result=us<0?s->local_us-(uint64_t)-us:s->local_us+(uint64_t)us;
    uint64_t magnitude=delta<0?(uint64_t)-delta:(uint64_t)delta;
    uint64_t slope_unc=(2u*s->uncertainty_us*magnitude+s->span_hus-1)/s->span_hus;
    *out=result;*unc=s->uncertainty_us+(uint32_t)slope_unc+(uint32_t)((magnitude+3999u)/4000u)+1u;
    return true;
}
bool c3_playout_shadow_observe(c3_playout_shadow_t *s,uint32_t gen,uint64_t now,
    int32_t phase,uint32_t uncertainty,bool valid,int32_t *out)
{
    if(!s || !out || !gen)return false;
    if(!s->initialized || s->generation!=gen) {
        *s=(c3_playout_shadow_t){.generation=gen,.last_us=now,.initialized=true};
        return false;
    }
    if(s->reacquire_required)return false;
    if(now<s->last_us) {
        s->reacquire_required=true;
        s->integral_ppm=0;s->integral_millippm=0;return false;
    }
    if(now-s->last_us<1000000u)return false;
    uint64_t dt=now-s->last_us;s->last_us=now;
    if(!valid || uncertainty>100u || dt>2000000u || phase>2000 || phase< -2000) {
        /* Large phase/time changes cannot be repaired by integral reset.
         * Freeze until owner establishes a fresh PCM/DMA generation. */
        if(dt>2000000u || phase>2000 || phase< -2000)
            s->reacquire_required=true;
        s->integral_ppm=0;s->integral_millippm=0;return false;
    }
    int32_t p=phase/20; /*50ppm per millisecond*/
    int64_t integral=s->integral_millippm;
    int32_t i=(int32_t)(integral/1000);
    bool actuator_limited=(phase>0 && p+i>s->command_ppm+1) ||
                          (phase<0 && p+i<s->command_ppm-1);
    if(!actuator_limited && ((phase>50 && p+i<100) || (phase< -50 && p+i> -100)))
        integral+=(int64_t)phase*(int64_t)dt/10000000; /*0.0001ppm/us/s*/
    if(integral>80000)integral=80000;
    if(integral< -80000)integral=-80000;
    i=(int32_t)(integral/1000);
    s->integral_millippm=integral;
    int32_t target=p+i;
    if(target>100)target=100;
    if(target< -100)target=-100;
    int32_t command=s->command_ppm;
    if(target>command)++command;else if(target<command)--command;
    s->integral_ppm=i;s->command_ppm=command;*out=command;return true;
}

bool c3_playout_candidate_error(const c3_playout_clock_map_t *map,uint32_t gen,
    uint64_t target,uint32_t eof,uint64_t now,int32_t *error,uint32_t *uncertainty)
{
    if(!map || !error || !uncertainty || gen!=map->generation)return false;
    uint32_t age=(uint32_t)now-eof;
    if(age>1000000u || now<age)return false;
    uint64_t expected;uint32_t bound;
    if(!c3_playout_clock_project(map,target,&expected,&bound))return false;
    uint64_t observed=now-age;
    if(observed>=expected) {
        if(observed-expected>INT32_MAX)return false;
        *error=(int32_t)(observed-expected);
    } else {
        if(expected-observed>INT32_MAX)return false;
        *error=-(int32_t)(expected-observed);
    }
    *uncertainty=bound;return true;
}

static bool start_target(uint64_t target,uint64_t now,uint64_t wrap,
    uint64_t before,uint64_t after,uint64_t minimum_hus,uint64_t *out)
{
    if(!out || !wrap || wrap>UINT64_MAX/2u || target>=wrap || now>=wrap ||
       after<before || after-before>50u)return false;
    uint64_t lead=target>=now?target-now:wrap-(now-target);
    if(lead>=wrap/2u || lead<minimum_hus || lead>70000u)return false;
    uint64_t middle=before+(after-before)/2u;
    if(middle>UINT64_MAX-lead/2u)return false;
    *out=middle+lead/2u;return true;
}

/* Single-frame startup runway (8000 hus = 4.0 ms): with REFILL_GRACE_US = 8 ms
 * on a 10 ms preloaded DMA ring, Frame 1 arrives at T_pres(0) + (10 ms - lead),
 * leaving >= 2 ms before silence grace and >= 4 ms before HW DMA underrun. */
bool c3_playout_start_target(uint64_t target,uint64_t now,uint64_t wrap,
 uint64_t before,uint64_t after,uint64_t *out)
{ return start_target(target,now,wrap,before,after,8000u,out); }
bool c3_playout_start_target_buffered(uint64_t target,uint64_t now,uint64_t wrap,
 uint64_t before,uint64_t after,uint64_t *out)
{ return start_target(target,now,wrap,before,after,4000u,out); }

void c3_playout_phase_servo_init(c3_playout_phase_servo_t *s)
{
    if(!s)return;
    *s=(c3_playout_phase_servo_t){0};
}

void c3_playout_phase_servo_set_ff(c3_playout_phase_servo_t *s,int32_t ff_ppm)
{
    if(!s)return;
    if(ff_ppm>100)ff_ppm=100;
    if(ff_ppm<-100)ff_ppm=-100;
    if(ff_ppm==s->ff_ppm)return;
    /* Bumpless handoff: cancel only the portion of integral_milli that was
     * already compensating in the same direction as the feedforward step,
     * never driving the integral past zero into opposition. */
    if(s->initialized) {
        int32_t delta_milli=(ff_ppm-s->ff_ppm)*1000;
        if(delta_milli>0 && s->integral_milli>0) {
            s->integral_milli=(s->integral_milli>delta_milli)?(s->integral_milli-delta_milli):0;
        } else if(delta_milli<0 && s->integral_milli<0) {
            s->integral_milli=(s->integral_milli<delta_milli)?(s->integral_milli-delta_milli):0;
        }
    }
    s->ff_ppm=ff_ppm;
}

bool c3_playout_phase_servo_observe(c3_playout_phase_servo_t *s,int32_t err_us,int32_t *out)
{
    if(!s || !out)return false;
    /* Reject extreme transient outliers so single glitches never wind up I. */
    if(err_us<-3000 || err_us>3000)return false;
    s->err_sum_us+=err_us;
    if(++s->err_count<20u)return false;
    int32_t mean=(int32_t)((s->err_sum_us+(s->err_sum_us>=0?10:-10))/20);
    s->err_sum_us=0;
    s->err_count=0u;
    /* Overdamped PI (Kp = 1.0 ppm/us, Ki = 0.15 ppm/(us*s) @ Ts = 0.2 s,
     * zeta ~ 1.29): zero deadband, no overshoot, inaudible <= 15 ppm/step slew. */
    int32_t p=mean;
    if(p>60)p=60;
    if(p<-60)p=-60;
    int32_t i_cur=(s->integral_milli+(s->integral_milli>=0?500:-500))/1000;
    int32_t target=s->ff_ppm+p+i_cur;
    if(target>100)target=100;
    if(target<-100)target=-100;
    int32_t cmd=s->command_ppm;
    bool slewing=false;
    if(target>cmd+15){cmd+=15;slewing=true;}
    else if(target<cmd-15){cmd-=15;slewing=true;}
    else cmd=target;
    bool sat_hi=(cmd>=100 && mean>0);
    bool sat_lo=(cmd<=-100 && mean<0);
    /* Anti-windup: freeze integral while slewing or railed, and cap the
     * per-step error fed to I so large initial offsets pull in without overshoot. */
    if(!slewing && !sat_hi && !sat_lo) {
        int32_t ei=mean;
        if(ei>20)ei=20;
        if(ei<-20)ei=-20;
        int32_t next_i=s->integral_milli+ei*40;
        if(next_i>40000)next_i=40000;
        if(next_i<-40000)next_i=-40000;
        s->integral_milli=next_i;
    }
    s->command_ppm=cmd;
    s->initialized=true;
    *out=cmd;
    return true;
}
