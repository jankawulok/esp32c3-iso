#include "c3_sched_route_image.h"
const uint16_t c3_sched_route_image_offsets[C3_SCHED_ROUTE_IMAGE_REQUIRED]={
 0x6a0,0x6a4,0x6a8,0x6ac,0x6b0,0x6b4,0x6b8,0x6bc,
 0x6d8,0x6dc,0x6e0,0x6e4,0x6e8,0x6ec,0x6f0,0x6f4,0x6f8,0x6fc,
 0x700,0x704,0x708,0x70c,0x710,0x714,0x718,0x71c,0x720,0x724,0x728,0x72c,0x730,
 0x860,0x864,0x908
};
_Static_assert(C3_SCHED_ROUTE_IMAGE_BYTES%4u==0,"Pinned table word extent");
static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool aligned(const void *p,size_t alignment){return (uintptr_t)p%alignment==0;}
static bool target(uint32_t a){return a&&!(a&1u);}
static int route_index(uint16_t offset)
{for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)if(c3_sched_route_image_offsets[i]==offset)return (int)i;return -1;}
static c3_sched_route_manifest_t manifest(uint64_t mask,unsigned count)
{
 c3_sched_route_manifest_t r={.replaced_mask=mask,
 .missing_required_mask=C3_SCHED_ROUTE_IMAGE_REQUIRED_MASK&~mask,
 .table_bytes=C3_SCHED_ROUTE_IMAGE_BYTES,.replaced_count=(uint16_t)count,
 .preserved_words=(uint16_t)(C3_SCHED_ROUTE_IMAGE_WORDS-count),
 .all_required_replaced=mask==C3_SCHED_ROUTE_IMAGE_REQUIRED_MASK};
 return r;
}
static bool buffers(const uint32_t *s,size_t words,const c3_sched_route_image_t *out,const c3_sched_route_manifest_t *m)
{
 return s&&out&&m&&words==C3_SCHED_ROUTE_IMAGE_WORDS&&
 aligned(s,_Alignof(uint32_t))&&aligned(out,_Alignof(c3_sched_route_image_t))&&
 aligned(m,_Alignof(c3_sched_route_manifest_t))&&
 !overlap(s,C3_SCHED_ROUTE_IMAGE_BYTES,out,sizeof *out)&&
 !overlap(s,C3_SCHED_ROUTE_IMAGE_BYTES,m,sizeof *m)&&!overlap(out,sizeof *out,m,sizeof *m);
}
bool c3_sched_route_image_build(const uint32_t *s,size_t words,const c3_sched_route_patch_t *patch,
 size_t count,c3_sched_route_image_t *out,c3_sched_route_manifest_t *m)
{
 if(!buffers(s,words,out,m)||count>C3_SCHED_ROUTE_IMAGE_REQUIRED||
    (count&&(!patch||!aligned(patch,_Alignof(c3_sched_route_patch_t))||
     overlap(patch,count*sizeof *patch,s,C3_SCHED_ROUTE_IMAGE_BYTES)||
     overlap(patch,count*sizeof *patch,out,sizeof *out)||overlap(patch,count*sizeof *patch,m,sizeof *m))))return false;
 uint64_t mask=0;
 for(size_t i=0;i<count;i++) {
  int idx=route_index(patch[i].offset);
  if(idx<0||!target(patch[i].expected_original)||!target(patch[i].replacement)||
     patch[i].replacement==patch[i].expected_original||
     s[patch[i].offset/4u]!=patch[i].expected_original)return false;
  uint64_t bit=UINT64_C(1)<<(unsigned)idx;
  if(mask&bit)return false;
  mask|=bit;
 }
 c3_sched_route_manifest_t result=manifest(mask,(unsigned)count);
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)out->words[i]=s[i];
 for(size_t i=0;i<count;i++)out->words[patch[i].offset/4u]=patch[i].replacement;
 *m=result;return true;
}
bool c3_sched_route_image_verify(const uint32_t *s,size_t words,const c3_sched_route_image_t *image,
 const c3_sched_route_manifest_t *m)
{
 if(!buffers(s,words,image,m))return false;
 uint64_t mask=0;unsigned count=0;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)if(image->words[i]!=s[i]) {
  int idx=route_index((uint16_t)(i*4u));
  if(idx<0||!target(s[i])||!target(image->words[i]))return false;
  mask|=UINT64_C(1)<<(unsigned)idx;count++;
 }
 c3_sched_route_manifest_t expected=manifest(mask,count);
 return m->replaced_mask==expected.replaced_mask&&m->missing_required_mask==expected.missing_required_mask&&
 m->table_bytes==expected.table_bytes&&m->replaced_count==expected.replaced_count&&
 m->preserved_words==expected.preserved_words&&m->all_required_replaced==expected.all_required_replaced;
}
