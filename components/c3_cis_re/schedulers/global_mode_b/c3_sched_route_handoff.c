#include "c3_sched_route_handoff.h"

static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool config_valid(const c3_sched_route_handoff_t *s,const c3_sched_route_handoff_config_t *c)
{
 if(!s||!c||!c->baseline||!c->expected||!c->replacement||!c->bundle||
    !c->generation||!c->original_table||!c->replacement_table||
    (c->original_table&3u)||(c->replacement_table&3u)||
    c->original_table>UINT32_MAX-(C3_SCHED_ROUTE_IMAGE_BYTES-1u)||
    c->replacement_table>UINT32_MAX-(C3_SCHED_ROUTE_IMAGE_BYTES-1u)||
    (c->original_table<=c->replacement_table?
     c->replacement_table-c->original_table<C3_SCHED_ROUTE_IMAGE_BYTES:
     c->original_table-c->replacement_table<C3_SCHED_ROUTE_IMAGE_BYTES)||
    !c->driver.qualify||!c->driver.read||!c->driver.publish||!c->driver.activate)return false;
 const void *p[]={s,c->baseline,c->expected,c->replacement,c->bundle};
 const size_t n[]={sizeof *s,sizeof *c->baseline,sizeof *c->expected,sizeof *c->replacement,sizeof *c->bundle};
 const size_t a[]={_Alignof(c3_sched_route_handoff_t),_Alignof(c3_sched_route_image_t),
  _Alignof(c3_sched_entry_catalog_t),_Alignof(c3_sched_entry_catalog_t),_Alignof(c3_sched_route_bundle_t)};
 for(unsigned i=0;i<5;i++) {
  if((uintptr_t)p[i]%a[i])return false;
  for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 }
 if(c->preserve_rom_hook)
  return c3_sched_route_bundle_verify_rom(c->baseline->words,C3_SCHED_ROUTE_IMAGE_WORDS,
    c->expected,c->replacement,c->bundle);
 return c3_sched_route_bundle_verify(c->baseline->words,C3_SCHED_ROUTE_IMAGE_WORDS,c->expected,c->replacement,c->bundle);
}
bool c3_sched_route_handoff_prepare(c3_sched_route_handoff_t *s,const c3_sched_route_handoff_config_t *c)
{
 if(!s||!c||overlap(s,sizeof *s,c,sizeof *c)||s->state!=C3_ROUTE_NEW||s->busy||!config_valid(s,c))return false;
 s->config=*c;s->state=C3_ROUTE_READY;return true;
}
static bool same(const c3_sched_route_image_t *a,const c3_sched_route_image_t *b)
{
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)if(a->words[i]!=b->words[i])return false;
 return true;
}
static bool unchanged(const c3_sched_route_handoff_t *s,
 const c3_sched_route_handoff_config_t *saved,c3_sched_route_state_t state)
{
 const c3_sched_route_handoff_config_t *live=&s->config;
 return s->busy&&s->state==state&&
  live->baseline==saved->baseline&&live->expected==saved->expected&&
  live->replacement==saved->replacement&&live->bundle==saved->bundle&&
  live->original_table==saved->original_table&&live->replacement_table==saved->replacement_table&&
  live->generation==saved->generation&&live->preserve_rom_hook==saved->preserve_rom_hook&&
  live->driver.context==saved->driver.context&&
  live->driver.qualify==saved->driver.qualify&&live->driver.read==saved->driver.read&&
  live->driver.publish==saved->driver.publish&&live->driver.activate==saved->driver.activate;
}
static bool read_matches(c3_sched_route_handoff_t *s,const c3_sched_route_handoff_config_t *c,
 uint32_t table,const c3_sched_route_image_t *wanted,c3_sched_route_state_t state)
{
 return c->driver.read(c->driver.context,&s->observed_table,&s->observed)&&
  unchanged(s,c,state)&&s->observed_table==table&&same(&s->observed,wanted);
}
c3_sched_route_result_t c3_sched_route_handoff_run(c3_sched_route_handoff_t *s)
{
 if(!s||s->state!=C3_ROUTE_READY||s->busy||!config_valid(s,&s->config))return C3_ROUTE_REFUSED;
 const c3_sched_route_handoff_config_t saved=s->config;
 const c3_sched_route_handoff_config_t *c=&saved;
 s->busy=true;
 if(!c->driver.qualify(c->driver.context,C3_ROUTE_BEFORE_READ,c->generation)||
    !unchanged(s,c,C3_ROUTE_READY)||
    !read_matches(s,c,c->original_table,c->baseline,C3_ROUTE_READY)||!config_valid(s,c)||
    !c->driver.qualify(c->driver.context,C3_ROUTE_BEFORE_STORE,c->generation)||
    !unchanged(s,c,C3_ROUTE_READY)||
    !read_matches(s,c,c->original_table,c->baseline,C3_ROUTE_READY)||!config_valid(s,c)) {
  s->config=saved;s->state=C3_ROUTE_READY;s->busy=false;return C3_ROUTE_REFUSED;
 }
 s->state=C3_ROUTE_UNCERTAIN;
 if(!c->driver.publish(c->driver.context,c->original_table,c->replacement_table)||
    !unchanged(s,c,C3_ROUTE_UNCERTAIN)||
    !read_matches(s,c,c->replacement_table,&c->bundle->image,C3_ROUTE_UNCERTAIN)||!config_valid(s,c)||
    !c->driver.activate(c->driver.context,c->generation)||
    !unchanged(s,c,C3_ROUTE_UNCERTAIN)||!config_valid(s,c)||
    !c->driver.qualify(c->driver.context,C3_ROUTE_AFTER_STORE,c->generation)||
    !unchanged(s,c,C3_ROUTE_UNCERTAIN)||
    !read_matches(s,c,c->replacement_table,&c->bundle->image,C3_ROUTE_UNCERTAIN)||!config_valid(s,c)) {
  s->install_abort_pending=true;
  s->config=saved;s->state=C3_ROUTE_UNCERTAIN;s->busy=false;return C3_ROUTE_UNCONFIRMED;
 }
 s->state=C3_ROUTE_INSTALLED;s->busy=false;return C3_ROUTE_CONFIRMED;
}

c3_sched_route_result_t c3_sched_route_handoff_retire(
 c3_sched_route_handoff_t *s,bool (*deactivate)(void *,uint32_t))
{
 if(!s||s->state!=C3_ROUTE_INSTALLED||s->busy||!deactivate||
    !config_valid(s,&s->config))return C3_ROUTE_REFUSED;
 const c3_sched_route_handoff_config_t saved=s->config;
 const c3_sched_route_handoff_config_t *c=&saved;
 void *context=c->driver.context;
 s->busy=true;
 if(!c->driver.qualify(context,C3_ROUTE_BEFORE_RETIRE,c->generation)||
    !unchanged(s,c,C3_ROUTE_INSTALLED)||
    !read_matches(s,c,c->replacement_table,&c->bundle->image,C3_ROUTE_INSTALLED)||
    !config_valid(s,c)) {
  s->config=saved;s->state=C3_ROUTE_INSTALLED;s->busy=false;return C3_ROUTE_REFUSED;
 }
 s->state=C3_ROUTE_UNCERTAIN;
 if(!deactivate(context,c->generation)||!unchanged(s,c,C3_ROUTE_UNCERTAIN)||
    !read_matches(s,c,c->replacement_table,&c->bundle->image,C3_ROUTE_UNCERTAIN)||
    !config_valid(s,c)||
    !c->driver.publish(context,c->replacement_table,c->original_table)||
    !unchanged(s,c,C3_ROUTE_UNCERTAIN)||
    !read_matches(s,c,c->original_table,c->baseline,C3_ROUTE_UNCERTAIN)||
    !c->driver.qualify(context,C3_ROUTE_AFTER_RESTORE,c->generation)||
    !unchanged(s,c,C3_ROUTE_UNCERTAIN)||
    !read_matches(s,c,c->original_table,c->baseline,C3_ROUTE_UNCERTAIN)||
    !config_valid(s,c)) {
  s->config=saved;s->state=C3_ROUTE_UNCERTAIN;s->busy=false;return C3_ROUTE_UNCONFIRMED;
 }
 s->state=C3_ROUTE_RETIRED;s->busy=false;return C3_ROUTE_CONFIRMED;
}

c3_sched_route_result_t c3_sched_route_handoff_abort_install(c3_sched_route_handoff_t *s)
{
 if(!s||s->busy||s->state!=C3_ROUTE_UNCERTAIN||!s->install_abort_pending||
    !config_valid(s,&s->config))
  return C3_ROUTE_REFUSED;
 const c3_sched_route_handoff_config_t saved=s->config;
 const c3_sched_route_handoff_config_t *c=&saved;
 void *context=c->driver.context;
 s->busy=true;
 s->install_abort_pending=false;
 bool restored=c->driver.qualify(context,C3_ROUTE_BEFORE_ABORT,c->generation)&&
  unchanged(s,c,C3_ROUTE_UNCERTAIN)&&
  read_matches(s,c,c->replacement_table,&c->bundle->image,C3_ROUTE_UNCERTAIN)&&
  config_valid(s,c)&&
  c->driver.publish(context,c->replacement_table,c->original_table)&&
  unchanged(s,c,C3_ROUTE_UNCERTAIN)&&
  read_matches(s,c,c->original_table,c->baseline,C3_ROUTE_UNCERTAIN)&&
  c->driver.qualify(context,C3_ROUTE_AFTER_ABORT,c->generation)&&
  unchanged(s,c,C3_ROUTE_UNCERTAIN)&&
  read_matches(s,c,c->original_table,c->baseline,C3_ROUTE_UNCERTAIN)&&config_valid(s,c);
 s->config=saved;
 s->state=restored?C3_ROUTE_RETIRED:C3_ROUTE_UNCERTAIN;
 s->busy=false;
 return restored?C3_ROUTE_CONFIRMED:C3_ROUTE_UNCONFIRMED;
}
