#include "c3_bis_rate_center.h"
static int32_t clamp(int32_t v,int32_t limit)
{ return v>limit?limit:v< -limit? -limit:v; }
bool c3_bis_rate_center_observe(c3_bis_rate_center_t *s,uint64_t now,int32_t phase,int32_t *out)
{
 if(!s || !out || phase< -2000 || phase>2000)return false;
 if(s->started && (now<=s->last_us || now-s->last_us>2000000u ||
    phase-s->last_phase_us>250 || s->last_phase_us-phase>250)) {
  s->started=false;++s->resets;
 }
 if(!s->started) {
  s->start_us=now;s->sx=s->sy=s->sxx=s->sxy=0;s->points=0;s->started=true;
 }
 s->last_us=now;s->last_phase_us=phase;
 uint64_t span=now-s->start_us;
 if(span>30000000u){s->started=false;++s->resets;return false;}
 int64_t x=(int64_t)(span/1000u);++s->points;
 s->sx+=x;s->sy+=phase;s->sxx+=x*x;s->sxy+=x*phase;
 if(span<15000000u || s->points<10u)return false;
 int64_t den=(int64_t)s->points*s->sxx-s->sx*s->sx;
 if(den<=0){s->started=false;++s->resets;return false;}
 int64_t slope=((int64_t)s->points*s->sxy-s->sx*s->sy)*1000/den;
 if(slope>200 || slope< -200){s->started=false;++s->resets;return false;}
 s->slope_ppm=(int32_t)slope;
 /* Learn rate bias from slope, then gently remove phase over~60s.
  * One15ppm maximum step per >=15s; requested range remains +/-100ppm. */
 int32_t recover=(phase>50 || phase< -50)?clamp(phase/60,40):0;
 int32_t step=clamp(s->slope_ppm+recover,15);
 s->command_ppm=clamp(s->command_ppm+step,100);
 *out=s->command_ppm;++s->windows;s->started=false;return true;
}
