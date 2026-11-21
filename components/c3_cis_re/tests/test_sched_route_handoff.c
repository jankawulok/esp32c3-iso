#include "c3_sched_route_handoff_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 uint32_t pointer,generation;
 c3_sched_route_image_t live;
 c3_sched_route_handoff_t *transaction;
 const c3_sched_route_bundle_t *bundle;
 unsigned reads,stores,checks,activations,fail_read,corrupt_read,wrong_pointer_read,fail_stage;
 unsigned mutate_stage,deactivations;
 bool fail_deactivation,publish_false,publish_no_write,reenter,corrupt_after_check,fail_activation;
} fixture_t;
static c3_sched_route_image_t baseline;
static c3_sched_entry_catalog_t expected,replacement;
static c3_sched_route_bundle_t bundle;
static c3_sched_route_handoff_t transaction;
static c3_sched_route_handoff_config_t config;
static fixture_t f;
static bool qualify(void *p,c3_sched_route_stage_t stage,uint32_t generation)
{
 fixture_t *x=p;x->checks++;
 if((unsigned)stage==x->mutate_stage)x->transaction->config.generation++;
 if(stage==C3_ROUTE_AFTER_STORE)assert(x->activations==1);
 if(x->reenter)assert(c3_sched_route_handoff_run(x->transaction)==C3_ROUTE_REFUSED);
 if(stage==C3_ROUTE_AFTER_STORE&&x->corrupt_after_check)x->live.words[C3_SCHED_ROUTE_IMAGE_WORDS-1]^=2;
 return generation==x->generation&&(unsigned)stage!=x->fail_stage;
}
static bool read_image(void *p,uint32_t *at,c3_sched_route_image_t *image)
{
 fixture_t *x=p;x->reads++;
 if(x->reads==x->fail_read)return false;
 *at=x->pointer;*image=x->live;
 if(x->reads==x->corrupt_read)image->words[C3_SCHED_ROUTE_IMAGE_WORDS-1]^=2;
 if(x->reads==x->wrong_pointer_read)*at+=4;
 return true;
}
static bool publish(void *p,uint32_t before,uint32_t after)
{
 fixture_t *x=p;x->stores++;assert(x->stores<=2);
 assert(x->transaction->state==C3_ROUTE_UNCERTAIN);
 assert(x->pointer==before);
 assert(before==(x->stores==1?config.original_table:config.replacement_table));
 assert(after==(x->stores==1?config.replacement_table:config.original_table));
 if(x->stores==2)assert(x->deactivations==1||x->fail_activation);
 if(!x->publish_no_write){x->pointer=after;x->live=x->stores==1?x->bundle->image:baseline;}
 return !x->publish_false;
}
static bool activate(void *p,uint32_t generation)
{
 fixture_t *x=p;x->activations++;
 assert(x->activations==1&&x->pointer==0x3fc90000&&x->reads>=3);
 assert(generation==x->generation&&x->transaction->state==C3_ROUTE_UNCERTAIN);
 return !x->fail_activation;
}
static void setup(bool preserve_rom_hook)
{
 memset(&transaction,0,sizeof transaction);memset(&f,0,sizeof f);
 f.pointer=0x3fc80000;f.generation=7;f.live=baseline;f.transaction=&transaction;f.bundle=&bundle;
 config=(c3_sched_route_handoff_config_t){.baseline=&baseline,.expected=&expected,
  .replacement=&replacement,.bundle=&bundle,.original_table=f.pointer,.replacement_table=0x3fc90000,
  .generation=7,.preserve_rom_hook=preserve_rom_hook,.driver={&f,qualify,read_image,publish,activate}};
 assert(c3_sched_route_handoff_prepare(&transaction,&config));
 assert(f.reads==0&&f.stores==0&&f.checks==0);
}
static void sticky(void)
{
 assert(transaction.state==C3_ROUTE_UNCERTAIN&&!transaction.busy);
 unsigned reads=f.reads,stores=f.stores,checks=f.checks;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED);
 assert(!c3_sched_route_handoff_prepare(&transaction,&config));
 assert(f.reads==reads&&f.stores==stores&&f.checks==checks);
}
/* Stock teardown frees the currently published pointer. Model its ownership
 * prerequisite without invoking the controller allocator in the host fixture. */
static bool stock_table_can_be_destroyed(void)
{
 return f.pointer==config.original_table &&
        (transaction.state==C3_ROUTE_READY || transaction.state==C3_ROUTE_RETIRED) && !transaction.busy;
}

static bool deactivate(void *p,uint32_t generation)
{
 fixture_t *x=p;
 assert(x->pointer==config.replacement_table&&x->transaction->busy);
 assert(x->transaction->state==C3_ROUTE_UNCERTAIN&&generation==x->generation);
 assert(c3_sched_route_handoff_retire(x->transaction,deactivate)==C3_ROUTE_REFUSED);
 x->deactivations++;
 return !x->fail_deactivation;
}

int main(void)
{
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)baseline.words[i]=0x40000000u+4*i;
 assert(c3_sched_entry_catalog_decode(baseline.words,C3_SCHED_ROUTE_IMAGE_WORDS,&expected));
 replacement=expected;
 for(unsigned i=0;i<34;i++)replacement.core[i].target=0x40380000u+4*i;
 for(unsigned i=0;i<4;i++)replacement.programmer[i].target=0x40380200u+4*(i==3?0:i);
 assert(c3_sched_route_bundle_build(baseline.words,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 setup(false);assert(stock_table_can_be_destroyed());f.reenter=true;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_CONFIRMED);
 assert(transaction.state==C3_ROUTE_INSTALLED&&f.stores==1&&f.reads==4&&f.checks==3&&f.activations==1);
 assert(!stock_table_can_be_destroyed());
 unsigned reads=f.reads;assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED&&f.reads==reads);
 f.fail_stage=C3_ROUTE_BEFORE_RETIRE;
 assert(c3_sched_route_handoff_retire(&transaction,deactivate)==C3_ROUTE_REFUSED);
 assert(f.stores==1&&f.deactivations==0);
 f.fail_stage=0;
 assert(c3_sched_route_handoff_retire(&transaction,deactivate)==C3_ROUTE_CONFIRMED);
 assert(stock_table_can_be_destroyed()&&f.stores==2&&f.deactivations==1);
 assert(c3_sched_route_handoff_retire(&transaction,deactivate)==C3_ROUTE_REFUSED);
 assert(f.stores==2&&f.deactivations==1);
 for(unsigned fault=0;fault<4;fault++) {
  setup(false);
  assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_CONFIRMED);
  if(fault==0)f.fail_deactivation=true;
  if(fault==1)f.publish_false=true;
  if(fault==2)f.corrupt_read=f.reads+3;
  if(fault==3)f.fail_stage=C3_ROUTE_AFTER_RESTORE;
  assert(c3_sched_route_handoff_retire(&transaction,deactivate)==C3_ROUTE_UNCONFIRMED);
  assert(!stock_table_can_be_destroyed()&&f.deactivations==1);
  sticky();
  assert(c3_sched_route_handoff_retire(&transaction,deactivate)==C3_ROUTE_REFUSED);
 }
 for(unsigned stage=1;stage<=2;stage++) {
  setup(false);f.fail_stage=stage;
  assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED);
  assert(f.stores==0&&f.pointer==config.original_table&&transaction.state==C3_ROUTE_READY);
  f.fail_stage=0;assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_CONFIRMED);
 }
 for(unsigned r=1;r<=4;r++)for(unsigned kind=0;kind<3;kind++) {
  setup(false);if(kind==0)f.fail_read=r;else if(kind==1)f.corrupt_read=r;else f.wrong_pointer_read=r;
  assert(c3_sched_route_handoff_run(&transaction)==(r<=2?C3_ROUTE_REFUSED:C3_ROUTE_UNCONFIRMED));
  if(r<=2)assert(!f.stores&&transaction.state==C3_ROUTE_READY);else {assert(f.stores==1);sticky();}
 }
 setup(false);f.fail_stage=C3_ROUTE_AFTER_STORE;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_UNCONFIRMED);sticky();
 setup(false);f.mutate_stage=C3_ROUTE_BEFORE_STORE;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED);
 assert(f.stores==0&&transaction.config.generation==7);
 setup(false);f.mutate_stage=C3_ROUTE_AFTER_STORE;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_UNCONFIRMED);
 assert(transaction.config.generation==7);sticky();
 setup(false);f.fail_activation=true;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_UNCONFIRMED);assert(f.checks==2);sticky();
 assert(f.pointer==config.replacement_table&&!stock_table_can_be_destroyed());
 assert(c3_sched_route_handoff_abort_install(&transaction)==C3_ROUTE_CONFIRMED);
 assert(stock_table_can_be_destroyed()&&f.stores==2);
 assert(c3_sched_route_handoff_abort_install(&transaction)==C3_ROUTE_REFUSED);
 setup(false);f.fail_activation=true;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_UNCONFIRMED);
 f.fail_stage=C3_ROUTE_BEFORE_ABORT;
 assert(c3_sched_route_handoff_abort_install(&transaction)==C3_ROUTE_UNCONFIRMED);
 assert(f.stores==1&&!stock_table_can_be_destroyed());
 assert(c3_sched_route_handoff_abort_install(&transaction)==C3_ROUTE_REFUSED);
 setup(false);f.corrupt_after_check=true;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_UNCONFIRMED);sticky();
 for(unsigned wrote=0;wrote<2;wrote++) {
  setup(false);f.publish_false=true;f.publish_no_write=!wrote;
  assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_UNCONFIRMED);
  assert(f.pointer==(wrote?config.replacement_table:config.original_table));sticky();
  assert(f.activations==0);
  assert(!stock_table_can_be_destroyed());
 }
 setup(false);f.generation++;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED&&!f.stores);
 setup(false);bundle.image.words[0]^=2;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED&&!f.stores&&!f.checks);
 bundle.image.words[0]^=2;
 memset(&transaction,0,sizeof transaction);
 c3_sched_route_handoff_t old=transaction;
 c3_sched_route_handoff_config_t bad=config;bad.generation=0;
 assert(!c3_sched_route_handoff_prepare(&transaction,&bad)&&!memcmp(&old,&transaction,sizeof old));
 bad=config;bad.original_table=bad.replacement_table;
 assert(!c3_sched_route_handoff_prepare(&transaction,&bad));
 bad=config;bad.replacement_table=bad.original_table+4;
 assert(!c3_sched_route_handoff_prepare(&transaction,&bad));
 bad=config;bad.original_table=0xfffffff0u;
 assert(!c3_sched_route_handoff_prepare(&transaction,&bad));
 bad=config;bad.driver.qualify=NULL;assert(!c3_sched_route_handoff_prepare(&transaction,&bad));
 bad=config;bad.driver.activate=NULL;assert(!c3_sched_route_handoff_prepare(&transaction,&bad));
 bad=config;bad.baseline=(void *)&transaction;assert(!c3_sched_route_handoff_prepare(&transaction,&bad));
 assert(!memcmp(&old,&transaction,sizeof old));
 static c3_sched_route_handoff_native_t native,native_before;
 native_before=native;
 assert(!c3_sched_route_handoff_native_prepare(&native,&baseline,config.original_table,&expected,&replacement,&bundle));
 assert(!c3_sched_route_handoff_native_install(&native));
 assert(!c3_sched_route_handoff_native_retire(&native));
 assert(!c3_sched_route_handoff_native_can_disable(&native));
 assert(!memcmp(&native,&native_before,sizeof native));
 baseline.words[0x6b0/4]=0x40001500u;
 baseline.words[0x860/4]=0x40001ce0u;
 assert(c3_sched_entry_catalog_decode(baseline.words,C3_SCHED_ROUTE_IMAGE_WORDS,&expected));
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  if(replacement.core[i].offset==0x860u)replacement.core[i].target=baseline.words[0x860/4];
 assert(c3_sched_route_bundle_build_rom(baseline.words,C3_SCHED_ROUTE_IMAGE_WORDS,&expected,&replacement,&bundle));
 setup(true);
 transaction.config.preserve_rom_hook=false;
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_REFUSED&&!f.stores);
 setup(true);
 assert(c3_sched_route_handoff_run(&transaction)==C3_ROUTE_CONFIRMED);
 assert(f.live.words[0x860/4]==baseline.words[0x860/4]);
 assert(c3_sched_route_handoff_retire(&transaction,deactivate)==C3_ROUTE_CONFIRMED);
 assert(stock_table_can_be_destroyed()&&f.stores==2);
 assert(!memcmp(&f.live,&baseline,sizeof baseline));
 puts("route handoff: PASS (full image receipts, install and retirement, fault injection, sticky uncertainty, native OFF)");
 return 0;
}
