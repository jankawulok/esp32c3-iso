#include "c3_sched_route_bundle.h"

static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool aligned(const void *p,size_t a){return (uintptr_t)p%a==0;}
static bool inputs(const uint32_t *s,size_t n,const c3_sched_entry_catalog_t *e,
 const c3_sched_entry_catalog_t *r,const c3_sched_route_bundle_t *b)
{
 if(!s||!e||!r||!b||n!=C3_SCHED_ROUTE_IMAGE_WORDS||
    !aligned(s,_Alignof(uint32_t))||!aligned(e,_Alignof(c3_sched_entry_catalog_t))||
    !aligned(r,_Alignof(c3_sched_entry_catalog_t))||!aligned(b,_Alignof(c3_sched_route_bundle_t))||
    overlap(s,C3_SCHED_ROUTE_IMAGE_BYTES,b,sizeof *b)||
    overlap(e,sizeof *e,b,sizeof *b)||overlap(r,sizeof *r,b,sizeof *b)||
    !c3_sched_entry_catalog_complete(e)||!c3_sched_entry_catalog_complete(r)||
    r->programmer[0].target!=r->programmer[3].target)return false;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  if(s[e->core[i].offset/4u]!=e->core[i].target||e->core[i].target==r->core[i].target)return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  if(s[e->programmer[i].offset/4u]!=e->programmer[i].target||
     e->programmer[i].target==r->programmer[i].target)return false;
 return true;
}

bool c3_sched_route_bundle_build(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,c3_sched_route_bundle_t *b)
{
 if(!inputs(s,n,e,r,b))return false;
 c3_sched_route_patch_t patch[C3_SCHED_ROUTE_IMAGE_REQUIRED];
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  patch[i]=(c3_sched_route_patch_t){e->core[i].offset,e->core[i].target,r->core[i].target};
 /* Existing core builder validates everything before its first output store.
  * Programmer checks already passed; there are no fallible steps afterward. */
 if(!c3_sched_route_image_build(s,n,patch,C3_SCHED_ROUTE_IMAGE_REQUIRED,&b->image,&b->core))return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  b->image.words[r->programmer[i].offset/4u]=r->programmer[i].target;
 b->programmer_mask=(1u<<C3_SCHED_ENTRY_PROGRAMMER_COUNT)-1u;
 b->changed_words=C3_SCHED_ROUTE_IMAGE_REQUIRED+C3_SCHED_ENTRY_PROGRAMMER_COUNT;
 b->preserved_words=C3_SCHED_ROUTE_IMAGE_WORDS-b->changed_words;
 return true;
}

bool c3_sched_route_bundle_verify(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,const c3_sched_route_bundle_t *b)
{
 if(!inputs(s,n,e,r,b)||b->programmer_mask!=((1u<<C3_SCHED_ENTRY_PROGRAMMER_COUNT)-1u)||
    b->changed_words!=C3_SCHED_ROUTE_IMAGE_REQUIRED+C3_SCHED_ENTRY_PROGRAMMER_COUNT||
    b->preserved_words!=C3_SCHED_ROUTE_IMAGE_WORDS-b->changed_words||
    b->core.replaced_mask!=C3_SCHED_ROUTE_IMAGE_REQUIRED_MASK||b->core.missing_required_mask||
    b->core.table_bytes!=C3_SCHED_ROUTE_IMAGE_BYTES||
    b->core.replaced_count!=C3_SCHED_ROUTE_IMAGE_REQUIRED||
    b->core.preserved_words!=C3_SCHED_ROUTE_IMAGE_WORDS-C3_SCHED_ROUTE_IMAGE_REQUIRED||
    !b->core.all_required_replaced)return false;
 /* inputs() has already verified the exact ordered offsets in each catalog.
  * Walk both lists once so verification under exclusion scales with words. */
 unsigned core=0,programmer=0;
 for(unsigned word=0;word<C3_SCHED_ROUTE_IMAGE_WORDS;word++) {
  uint32_t wanted=s[word];
  if(core<C3_SCHED_ROUTE_IMAGE_REQUIRED&&r->core[core].offset/4u==word)
   wanted=r->core[core++].target;
  if(programmer<C3_SCHED_ENTRY_PROGRAMMER_COUNT&&r->programmer[programmer].offset/4u==word)
   wanted=r->programmer[programmer++].target;
  if(b->image.words[word]!=wanted)return false;
 }
 if(core!=C3_SCHED_ROUTE_IMAGE_REQUIRED||programmer!=C3_SCHED_ENTRY_PROGRAMMER_COUNT)
  return false;
 return true;
}
