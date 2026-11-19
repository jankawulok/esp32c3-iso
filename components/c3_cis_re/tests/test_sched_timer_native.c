#include "c3_sched_timer_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 c3_sched_timer_service_t out={0},saved=out;c3_sched_timer_native_t context={0};
 assert(!c3_sched_timer_native_bind(&context,&out));assert(!memcmp(&out,&saved,sizeof out));
 assert(!c3_sched_timer_native_bind(NULL,&out));assert(!c3_sched_timer_native_bind(&context,NULL));
 c3_sched_timer_readback_t r={0},before=r;
 assert(!c3_sched_timer_native_readback(NULL,&r));assert(!memcmp(&r,&before,sizeof r));
 puts("native timer binding disabled: PASS (no service exposed, output unchanged)");
}
