#include "c3_sched_route_bundle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t source[C3_SCHED_ROUTE_IMAGE_WORDS];
static c3_sched_entry_catalog_t expected,replacement;
static c3_sched_route_bundle_t bundle,before,changed;
static void refuse(const c3_sched_entry_catalog_t *e,const c3_sched_entry_catalog_t *r)
{
 before=bundle;
 assert(!c3_sched_route_bundle_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,e,r,&bundle));
 assert(!memcmp(&bundle,&before,sizeof bundle));
}
int main(void)
{
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)source[i]=0x40010000u+4*i;
 expected.core_count=replacement.core_count=C3_SCHED_ROUTE_IMAGE_REQUIRED;
 expected.programmer_count=replacement.programmer_count=C3_SCHED_ENTRY_PROGRAMMER_COUNT;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++) {
  uint16_t o=c3_sched_route_image_offsets[i];
  expected.core[i]=(c3_sched_entry_address_t){o,source[o/4u]};
  replacement.core[i]=(c3_sched_entry_address_t){o,0x40380000u+4*i};
 }
 const uint16_t po[]={0x6c0,0x6c8,0x6d0,0x904};
 for(unsigned i=0;i<4;i++) {
  expected.programmer[i]=(c3_sched_entry_address_t){po[i],source[po[i]/4u]};
  replacement.programmer[i]=(c3_sched_entry_address_t){po[i],0x40380200u+4*(i==3?0:i)};
 }
 assert(c3_sched_entry_catalog_decode(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected));
 assert(c3_sched_route_bundle_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 assert(c3_sched_route_bundle_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 /* The old core-only verifier must continue rejecting programmer patches.
  * Full candidates require the new, explicitly broader bundle contract. */
 assert(!c3_sched_route_image_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&bundle.image,&bundle.core));
 assert(bundle.changed_words==38&&bundle.preserved_words==595&&bundle.core.preserved_words==599);
 /* Every copied or replaced word is checked, including opaque tail and all
  * LLD/TX/RX/programmer helpers left native. No forged manifest can hide it. */
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++) {
  changed=bundle;changed.image.words[i]^=2;
  assert(!c3_sched_route_bundle_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&changed));
 }
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++) {
  c3_sched_entry_catalog_t bad=expected;bad.core[i].target+=2;refuse(&bad,&replacement);
  bad=replacement;bad.core[i].target=expected.core[i].target;refuse(&expected,&bad);
  bad=replacement;bad.core[i].target|=1;refuse(&expected,&bad);
 }
 for(unsigned i=0;i<4;i++) {
  c3_sched_entry_catalog_t bad=expected;bad.programmer[i].target+=2;refuse(&bad,&replacement);
  bad=replacement;bad.programmer[i].offset=0x6d4;refuse(&expected,&bad);
 }
 c3_sched_entry_catalog_t bad=replacement;bad.programmer[3].target+=2;refuse(&expected,&bad);
 bad=replacement;bad.core_count--;refuse(&expected,&bad);
 refuse(NULL,&replacement);refuse(&expected,NULL);
 before=bundle;
 assert(!c3_sched_route_bundle_build(source,C3_SCHED_ROUTE_IMAGE_WORDS-1,&expected,&replacement,&bundle));
 assert(!c3_sched_route_bundle_build(bundle.image.words,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 assert(!c3_sched_route_bundle_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,(void *)&bundle,&replacement,&bundle));
 assert(!c3_sched_route_bundle_build(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,(void *)&bundle,&bundle));
 assert(!memcmp(&bundle,&before,sizeof bundle));
 changed=bundle;changed.programmer_mask=7;
 assert(!c3_sched_route_bundle_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&changed));
 changed=bundle;changed.core.all_required_replaced=false;
 assert(!c3_sched_route_bundle_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&changed));
 changed=bundle;changed.changed_words=34;
 assert(!c3_sched_route_bundle_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&changed));
 assert(bundle.image.words[0x6cc/4]==source[0x6cc/4]);
 assert(bundle.image.words[0x6d4/4]==source[0x6d4/4]);
 assert(bundle.image.words[0x7a8/4]==source[0x7a8/4]);
 assert(bundle.image.words[0x7ac/4]==source[0x7ac/4]);
 source[0x6b0/4]=0x40001500u;
 source[0x860/4]=0x40001ce0u;
 assert(c3_sched_entry_catalog_decode(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected));
 unsigned hook=0;
 while(replacement.core[hook].offset!=0x860u)++hook;
 replacement.core[hook].target=source[0x860/4];
 refuse(&expected,&replacement);
 assert(c3_sched_route_bundle_build_rom(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 assert(bundle.changed_words==37&&bundle.preserved_words==596);
 assert(bundle.image.words[0x860/4]==0x40001ce0u);
 assert(c3_sched_route_bundle_verify_rom(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 assert(!c3_sched_route_bundle_verify(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++) {
  changed=bundle;changed.image.words[i]^=2;
  assert(!c3_sched_route_bundle_verify_rom(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&changed));
 }
 before=bundle;
 source[0x6b0/4]+=2;
 assert(c3_sched_entry_catalog_decode(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected));
 assert(!c3_sched_route_bundle_build_rom(source,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 assert(!memcmp(&bundle,&before,sizeof bundle));
 puts("scheduler route bundle: PASS (38 exact changes, 595 preserved words, END alias, atomic refusal)");
 return 0;
}
