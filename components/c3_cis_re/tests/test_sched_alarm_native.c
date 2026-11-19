#include "c3_sched_alarm_native.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
 c3_sched_alarm_native_t context={0};c3_sched_alarm_service_t out={0},saved=out;
 assert(!c3_sched_alarm_native_bind(&context,&out));assert(!memcmp(&out,&saved,sizeof out));
 assert(!c3_sched_alarm_native_bind(NULL,&out));assert(!c3_sched_alarm_native_bind(&context,NULL));
 c3_sched_alarm_readback_t raw={0},before=raw;
 assert(!c3_sched_alarm_native_readback(NULL,&raw));assert(!memcmp(&raw,&before,sizeof raw));
 assert(!c3_sched_alarm_native_readback(NULL,NULL));
 puts("native alarm binding OFF: PASS (no service/readback exposure or output changes)");
}
