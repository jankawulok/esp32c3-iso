#include "c3_bis_i2s_fractional.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define CLOCK_IRAM IRAM_ATTR
#else
#define CLOCK_IRAM
#endif
static bool CLOCK_IRAM owned(const c3_i2s_fractional_t *s,const c3_i2s_fractional_observation_t *o)
{
 return o && o->source_select==2u && o->integer==s->integer &&
  !o->rx_running && !o->rx_mclk && o->tx_clock_active && o->tx_running && o->control==s->control &&
  o->format==s->format && o->fraction==s->word;
}
bool c3_i2s_fractional_init(c3_i2s_fractional_t *s,uint32_t source,uint32_t nominal,
 const c3_i2s_fractional_observation_t *o)
{
 if(!s || !o || source!=160000000u || o->integer<2u || o->source_select!=2u ||
    o->rx_running || o->rx_mclk || !o->tx_clock_active)return false;
 c3_i2s_fractional_t v={.source=source,.nominal=nominal,.integer=o->integer,
  .control=o->control,.format=o->format,.word=o->fraction,.ready=true};
 if(!c3_i2s_rate_plan(source,nominal,0,&v.plan) || v.plan.low.integer!=o->integer)return false;
 *s=v;return true;
}
bool c3_i2s_fractional_target(c3_i2s_fractional_t *s,int32_t ppm)
{
 if(!s || !s->ready || s->fault)return false;
 if(ppm==s->command)return true;
 c3_i2s_rate_plan_t p;
 if(!c3_i2s_rate_plan(s->source,s->nominal,ppm,&p) || p.low.integer!=s->integer ||
    p.high.integer!=s->integer){s->fault=true;return false;}
 s->plan=p;s->command=ppm;return true;
}
bool CLOCK_IRAM c3_i2s_fractional_step(c3_i2s_fractional_t *s,const c3_i2s_fractional_observation_t *o,
 uint32_t *word,bool *write)
{
 if(!s || !word || !write || !s->ready || s->fault)return false;
 if(!owned(s,o)){s->fault=true;return false;}
 c3_i2s_rate_level_t l;
 if(!c3_i2s_rate_plan_next(&s->plan,&l) || l.integer!=s->integer ||
    l.x>511u || l.y>511u || l.z>511u){s->fault=true;return false;}
 /* Pinned C3 i2s_struct.h: Z[8:0],Y[17:9],X[26:18],YN1[27]. */
 uint32_t next=(s->word&0xf0000000u)|l.z|((uint32_t)l.y<<9)|
  ((uint32_t)l.x<<18)|((uint32_t)l.yn1<<27);
 *write=next!=s->word;*word=next;++s->steps;if(*write)++s->writes;
 s->word=next;return true;
}
