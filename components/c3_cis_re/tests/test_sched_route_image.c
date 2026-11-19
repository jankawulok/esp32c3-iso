#include "c3_sched_route_image.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t source[C3_SCHED_ROUTE_IMAGE_WORDS];
static c3_sched_route_image_t image,before;
static c3_sched_route_manifest_t info,saved;
static c3_sched_route_patch_t patches[C3_SCHED_ROUTE_IMAGE_REQUIRED];
static void unchanged(void)
{assert(!memcmp(&image,&before,sizeof image));assert(!memcmp(&info,&saved,sizeof info));}
static void build_failure(c3_sched_route_patch_t p)
{
 before=image;saved=info;
 assert(!c3_sched_route_image_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,&p,1,&image,&info));unchanged();
}
int main(void)
{
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)source[i]=0x40000000u+i*2u;
 source[C3_SCHED_ROUTE_IMAGE_WORDS-1]=0xdeadbeef; /* opaque tail is DATA, not a target */
 assert(c3_sched_route_image_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,NULL,0,&image,&info));
 assert(!memcmp(image.words,source,sizeof source)&&info.replaced_count==0&&info.preserved_words==633);
 assert(!info.all_required_replaced&&info.missing_required_mask==C3_SCHED_ROUTE_IMAGE_REQUIRED_MASK);
 assert(c3_sched_route_image_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&image,&info));
 c3_sched_route_patch_t one={.offset=0x6b0,.expected_original=source[0x6b0/4],.replacement=0x40380002};
 assert(c3_sched_route_image_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,&one,1,&image,&info));
 assert(image.words[0x6b0/4]==one.replacement&&info.replaced_count==1&&!info.all_required_replaced);
 assert(info.replaced_mask==(UINT64_C(1)<<4));
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)if(i!=0x6b0/4)assert(image.words[i]==source[i]);
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)patches[i]=(c3_sched_route_patch_t){
  .offset=c3_sched_route_image_offsets[i],.expected_original=source[c3_sched_route_image_offsets[i]/4],.replacement=0x40380000+i*2};
 assert(c3_sched_route_image_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,patches,34,&image,&info));
 assert(info.all_required_replaced&&!info.missing_required_mask&&info.replaced_count==34&&info.preserved_words==599);
 assert(image.words[0x9e0/4]==0xdeadbeef);
 assert(c3_sched_route_image_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&image,&info));
 const unsigned preserved[]={0,0x42c,0x6c0,0x6c4,0x6c8,0x6cc,0x6d0,0x6d4,0x7a8,0x7ac,0x8fc,0x900,0x904,0x920,0x924,0x9e0};
 for(unsigned i=0;i<sizeof preserved/sizeof preserved[0];i++) {
  unsigned word=preserved[i]/4;assert(image.words[word]==source[word]);
  image.words[word]^=2;assert(!c3_sched_route_image_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&image,&info));image.words[word]^=2;
 }
 info.preserved_words--;assert(!c3_sched_route_image_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&image,&info));info.preserved_words++;
 image.words[0x6b0/4]|=1;assert(!c3_sched_route_image_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&image,&info));image.words[0x6b0/4]&=~1u;
 const uint16_t forbidden[]={0x6c8,0x7a8,0x8fc,0x904,0x920,0x42c,0x9e0,0x6b1,0xffff};
 for(unsigned i=0;i<sizeof forbidden/sizeof forbidden[0];i++) {
  c3_sched_route_patch_t p=one;p.offset=forbidden[i];build_failure(p);
 }
 c3_sched_route_patch_t p=one;p.replacement=0;build_failure(p);p.replacement=1;build_failure(p);
 p=one;p.replacement=p.expected_original;build_failure(p);p=one;p.expected_original^=2;build_failure(p);
 before=image;saved=info;
 assert(!c3_sched_route_image_build(source,632,NULL,0,&image,&info));unchanged();
 assert(!c3_sched_route_image_build(source,634,NULL,0,&image,&info));unchanged();
 assert(!c3_sched_route_image_build(source,633,NULL,1,&image,&info));unchanged();
 assert(!c3_sched_route_image_build(source,633,patches,35,&image,&info));unchanged();
 assert(!c3_sched_route_image_build(source,633,patches,1,(c3_sched_route_image_t *)source,&info));unchanged();
 assert(!c3_sched_route_image_build(source,633,patches,1,&image,(c3_sched_route_manifest_t *)&image));unchanged();
 c3_sched_route_patch_t duplicate[2]={one,one};
 assert(!c3_sched_route_image_build(source,633,duplicate,2,&image,&info));unchanged();
 patches[33].replacement=0;
 assert(!c3_sched_route_image_build(source,633,patches,34,&image,&info));unchanged();
 uint32_t original=source[one.offset/4];source[one.offset/4]=0;p=one;p.expected_original=0;
 assert(!c3_sched_route_image_build(source,633,&p,1,&image,&info));unchanged();source[one.offset/4]=original;
 puts("scheduler route image: PASS (633 words, 34-route coverage, opaque/programmer preservation and atomic refusal)");
}
