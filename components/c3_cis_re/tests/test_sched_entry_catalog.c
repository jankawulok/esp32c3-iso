#include "c3_sched_entry_bootstrap.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 c3_sched_entry_catalog_t c={.core_count=34,.programmer_count=4};
 for(unsigned i=0;i<34;i++)c.core[i]=(c3_sched_entry_address_t){c3_sched_route_image_offsets[i],0x40380000+2*i};
 const uint16_t offsets[]={0x6c0,0x6c8,0x6d0,0x904};
 for(unsigned i=0;i<4;i++)c.programmer[i]=(c3_sched_entry_address_t){offsets[i],0x40380100+2*i};
 assert(c3_sched_entry_catalog_complete(&c));
 for(unsigned i=0;i<34;i++) {
  c3_sched_entry_catalog_t bad=c;bad.core[i].target=0;assert(!c3_sched_entry_catalog_complete(&bad));
  bad=c;bad.core[i].target|=1;assert(!c3_sched_entry_catalog_complete(&bad));
  bad=c;bad.core[i].offset=0x6d4;assert(!c3_sched_entry_catalog_complete(&bad)); /* TX cannot substitute scheduler entry */
 }
 for(unsigned i=0;i<4;i++) {
  c3_sched_entry_catalog_t bad=c;bad.programmer[i].target=0;assert(!c3_sched_entry_catalog_complete(&bad));
  bad=c;bad.programmer[i].offset=0x6d4;assert(!c3_sched_entry_catalog_complete(&bad));
 }
 c.core_count=33;assert(!c3_sched_entry_catalog_complete(&c));c.core_count=34;
 c.programmer_count=3;assert(!c3_sched_entry_catalog_complete(&c));c.programmer_count=4;
 c3_sched_entry_catalog_t old=c;assert(!c3_sched_entry_catalog_native_collect(&c)&&!memcmp(&c,&old,sizeof c));
 assert(!c3_sched_entry_catalog_native_collect_rom(&c,&old)&&!memcmp(&c,&old,sizeof c));
 uint32_t table[C3_SCHED_ROUTE_IMAGE_WORDS];
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)table[i]=0x40000000u+4*i;
 assert(c3_sched_entry_catalog_decode(table,C3_SCHED_ROUTE_IMAGE_WORDS,&c));
 for(unsigned i=0;i<34;i++)assert(c.core[i].target==table[c.core[i].offset/4u]);
 for(unsigned i=0;i<4;i++)assert(c.programmer[i].target==table[c.programmer[i].offset/4u]);
 old=c;
 assert(!c3_sched_entry_catalog_decode(table,C3_SCHED_ROUTE_IMAGE_WORDS-1,&c));
 assert(!c3_sched_entry_catalog_decode(table,C3_SCHED_ROUTE_IMAGE_WORDS,(void *)table));
 table[0x908/4]=0;
 assert(!c3_sched_entry_catalog_decode(table,C3_SCHED_ROUTE_IMAGE_WORDS,&c));
 assert(!memcmp(&c,&old,sizeof c));
 c3_sched_entry_bootstrap_t bootstrap={0};
 assert(!c3_sched_entry_bootstrap_preflight(&bootstrap,NULL,&c));
 assert(!c3_sched_entry_bootstrap_activate(&bootstrap,NULL,1));
 assert(!bootstrap.attempted&&!bootstrap.complete);
 bootstrap.complete=true;
 bootstrap.step_completed=C3_BOOTSTRAP_RUNTIME_ARM;
 c3_sched_entry_bootstrap_t prior=bootstrap;
 assert(!c3_sched_entry_bootstrap_release(&bootstrap,NULL,NULL));
 assert(!memcmp(&bootstrap,&prior,sizeof bootstrap));
 puts("entry catalog: PASS (34 scheduler routes, four distinct prerequisites, TX preservation, native OFF)");return 0;
}
