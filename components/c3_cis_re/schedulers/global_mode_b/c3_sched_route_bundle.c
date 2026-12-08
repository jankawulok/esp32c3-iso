#include "c3_sched_route_bundle.h"

static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool aligned(const void *p,size_t a){return (uintptr_t)p%a==0;}
enum { ROM_HOOK_INDEX = 31 };
static const uint64_t rom_hook_bit = UINT64_C(1) << ROM_HOOK_INDEX;

static bool inputs(const uint32_t *s,size_t n,const c3_sched_entry_catalog_t *e,
 const c3_sched_entry_catalog_t *r,const c3_sched_route_bundle_t *b,bool preserve_rom_hook)
{
 if(!s||!e||!r||!b||n!=C3_SCHED_ROUTE_IMAGE_WORDS||
    !aligned(s,_Alignof(uint32_t))||!aligned(e,_Alignof(c3_sched_entry_catalog_t))||
    !aligned(r,_Alignof(c3_sched_entry_catalog_t))||!aligned(b,_Alignof(c3_sched_route_bundle_t))||
    overlap(s,C3_SCHED_ROUTE_IMAGE_BYTES,b,sizeof *b)||
    overlap(e,sizeof *e,b,sizeof *b)||overlap(r,sizeof *r,b,sizeof *b)||
    !c3_sched_entry_catalog_complete(e)||!c3_sched_entry_catalog_complete(r)||
    r->programmer[0].target!=r->programmer[3].target)return false;
 if(preserve_rom_hook&&(s[0x6b0u/4u]!=0x40001500u||
    e->core[ROM_HOOK_INDEX].offset!=0x860u||s[0x860u/4u]!=0x40001ce0u))return false;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  if(s[e->core[i].offset/4u]!=e->core[i].target||
     (e->core[i].target==r->core[i].target)!=(preserve_rom_hook&&i==ROM_HOOK_INDEX))return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  if(s[e->programmer[i].offset/4u]!=e->programmer[i].target||
     e->programmer[i].target==r->programmer[i].target)return false;
 return true;
}

static bool build(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,c3_sched_route_bundle_t *b,bool preserve_rom_hook)
{
 if(!inputs(s,n,e,r,b,preserve_rom_hook))return false;
 c3_sched_route_patch_t patch[C3_SCHED_ROUTE_IMAGE_REQUIRED];
 unsigned count=0;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++) {
  if(preserve_rom_hook&&i==ROM_HOOK_INDEX)continue;
  patch[count++]=(c3_sched_route_patch_t){e->core[i].offset,e->core[i].target,r->core[i].target};
 }
 /* Existing core builder validates everything before its first output store.
  * Programmer checks already passed; there are no fallible steps afterward. */
 if(!c3_sched_route_image_build(s,n,patch,count,&b->image,&b->core))return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  b->image.words[r->programmer[i].offset/4u]=r->programmer[i].target;
 b->programmer_mask=(1u<<C3_SCHED_ENTRY_PROGRAMMER_COUNT)-1u;
 b->changed_words=count+C3_SCHED_ENTRY_PROGRAMMER_COUNT;
 b->preserved_words=C3_SCHED_ROUTE_IMAGE_WORDS-b->changed_words;
 return true;
}

static bool verify(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,const c3_sched_route_bundle_t *b,bool preserve_rom_hook)
{
 const unsigned count=C3_SCHED_ROUTE_IMAGE_REQUIRED-(preserve_rom_hook?1u:0u);
 const uint64_t missing=preserve_rom_hook?rom_hook_bit:0;
 if(!inputs(s,n,e,r,b,preserve_rom_hook)||b->programmer_mask!=((1u<<C3_SCHED_ENTRY_PROGRAMMER_COUNT)-1u)||
    b->changed_words!=count+C3_SCHED_ENTRY_PROGRAMMER_COUNT||
    b->preserved_words!=C3_SCHED_ROUTE_IMAGE_WORDS-b->changed_words||
    b->core.replaced_mask!=(C3_SCHED_ROUTE_IMAGE_REQUIRED_MASK&~missing)||
    b->core.missing_required_mask!=missing||
    b->core.table_bytes!=C3_SCHED_ROUTE_IMAGE_BYTES||
    b->core.replaced_count!=count||
    b->core.preserved_words!=C3_SCHED_ROUTE_IMAGE_WORDS-count||
    b->core.all_required_replaced==preserve_rom_hook)return false;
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

bool c3_sched_route_bundle_build(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,c3_sched_route_bundle_t *b)
{return build(s,n,e,r,b,false);}

bool c3_sched_route_bundle_verify(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,const c3_sched_route_bundle_t *b)
{return verify(s,n,e,r,b,false);}

bool c3_sched_route_bundle_build_rom(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,c3_sched_route_bundle_t *b)
{return build(s,n,e,r,b,true);}

bool c3_sched_route_bundle_verify_rom(const uint32_t *s,size_t n,
 const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r,const c3_sched_route_bundle_t *b)
{return verify(s,n,e,r,b,true);}
