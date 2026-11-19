#include "c3_sched_acl_capture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_sched_acl_capture_t capture,saved;
static c3_sched_acl_capture_image_t image,image_saved;
static void put(uint8_t *p,uint32_t v)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
int main(void)
{
 for(unsigned id=0;id<10;id++)for(unsigned fine=0;fine<625;fine++) {
  memset(&image,0,sizeof image);
  put(image.environment+4,0x12345);put(image.environment+8,fine);put(image.environment+16,2000);
  image.environment[22]=7;put(image.environment+24,0x40381000);put(image.environment+32,0x40382000);
  image.environment[142]=id;image.environment[143]=1;image.environment[124]=0x34;image.environment[125]=0x12;
  image.radio[2]=id;image.radio[3]=8;put(image.radio+4,0x1014);put(image.radio+12,0x11223344);put(image.radio+16,0xaa667788);
  c3_coex_identity_t m={.count=10,.flags=7,.manager=0x3fcb0000,.link_env=0x3fcb1000,.record=0x3fcb2000,
   .link_mask=(uint16_t)(1u<<id),.queue_callback=0xdeadbeef,.outstanding=99};m.states[id]=9;
  c3_acl_timing_snapshot_t result;
  assert(c3_sched_acl_capture_decode(&image,&m,0x400010cc,256,0x12300,624,&result));
  assert(result.scheduled_coarse==0x12345&&result.scheduled_fine==fine&&result.identity.link_id==id);
  assert(result.identity.record_id==(0x800u|id)&&result.identity.event_counter==0x1234);
  assert(result.identity.access_address==0x11223344&&result.identity.crc_init==0x667788);
  assert(!result.identity.outstanding&&!result.identity.queue_callback&&!result.calculation_valid);
  assert(c3_sched_acl_capture_decode(&image,&m,0x400010cc,256,0x12300,624,&image.source));
  if(fine==0) {
   c3_acl_timing_snapshot_t saved_result=result;
#define REFUSE(epoch,c,f) do {assert(!c3_sched_acl_capture_decode(&image,&m,0x400010cc,epoch,c,f,&result));assert(!memcmp(&result,&saved_result,sizeof result));} while(0)
   REFUSE(0,0,0);REFUSE(257,0,0);REFUSE(256,0x10000000,0);REFUSE(256,0,625);
   image.environment[142]^=1;REFUSE(256,0,0);image.environment[142]^=1;
   image.radio[3]^=1;REFUSE(256,0,0);image.radio[3]^=1;
   put(image.environment+8,625);REFUSE(256,0,0);put(image.environment+8,0);
   assert(!c3_sched_acl_capture_decode(&image,&m,0x400010cc,256,0,0,(void *)image.environment));
   assert(!c3_sched_acl_capture_decode(&image,&m,0x400010cc,256,0,0,(void *)&m));
#undef REFUSE
  }
 }

 memset(&capture,0x5a,sizeof capture);saved=capture;
 memset(&image,0xa5,sizeof image);image_saved=image;
 assert(!c3_sched_acl_capture_native_prepare(&capture,NULL,NULL,1,(c3_sched_acl_capture_routes_t){0}));
 assert(!memcmp(&capture,&saved,sizeof capture));
 assert(!c3_sched_acl_capture_native_read(&capture,NULL,&image));
 assert(!memcmp(&capture,&saved,sizeof capture)&&!memcmp(&image,&image_saved,sizeof image));
 assert(!c3_sched_acl_capture_native_read(NULL,NULL,NULL));
 puts("ACL copied-image decoder: PASS (6250 ID/fine cases, stale metadata ignored, failure preservation)");
 puts("ACL native capture OFF: PASS (no context/output mutation or native execution)");
}
