#include "c3_controller_poll_probe.h"
#include "c3_sync_probe.h"
#include "poll_host.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
static unsigned native_calls,snapshots,logs,hexes;
static bool isr,cache_enabled=true;
bool spi_flash_cache_enabled(void){return cache_enabled;}
static int primary,foreign;
static TaskHandle_t task=&primary;
void __wrap_r_rwip_schedule(void);
void __real_r_rwip_schedule(void){native_calls++;}
int xPortInIsrContext(void){return isr;}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return task;}
const char *pcTaskGetName(TaskHandle_t value){assert(value==&primary);return "mock_ctrl";}
TickType_t xTaskGetTickCount(void){return snapshots+100;}
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *address)
{
    snapshots++;*address=0x3fc90000;states[0]=5;states[1]=0;states[2]=14;
    /* Draining during an in-progress write cannot observe the unpublished record. */
    c3_controller_poll_probe_drain();
    return 3;
}
void poll_test_log(const char *format,...)
{
    assert(format);
    if(strncmp(format,"sample=",7))return;
    va_list args;va_start(args,format);
    unsigned sample=va_arg(args,unsigned);
    uintptr_t captured_task=va_arg(args,uintptr_t);
    const char *name=va_arg(args,const char *);
    unsigned stage=va_arg(args,unsigned);
    assert(sample==logs+1 && stage==logs && captured_task==(uintptr_t)&primary && !strcmp(name,"mock_ctrl"));
    va_end(args);logs++;
}
void poll_test_hex(const void *bytes,unsigned count)
{const uint8_t *p=bytes;assert(count==3 && p[0]==5 && !p[1] && p[2]==14);hexes++;}
static void poll(void){unsigned before=native_calls;__wrap_r_rwip_schedule();assert(native_calls==before+1);}
int main(void)
{
    cache_enabled=false;poll();assert(!snapshots);cache_enabled=true;
    isr=true;poll();assert(!snapshots);
    assert(!c3_controller_poll_probe_mark(C3_POLL_DISCOVERY));isr=false;
    task=NULL;poll();assert(!snapshots);
    assert(!c3_controller_poll_probe_mark(C3_POLL_DISCOVERY));task=&primary;
    assert(!c3_controller_poll_probe_mark((c3_controller_poll_stage_t)255));
    assert(!c3_controller_poll_probe_mark(C3_POLL_BOOT));
    poll();assert(snapshots==1);poll();assert(snapshots==1);
    c3_controller_poll_probe_drain();assert(logs==1 && hexes==1);
    assert(c3_controller_poll_probe_mark(C3_POLL_DISCOVERY));
    assert(!c3_controller_poll_probe_mark(C3_POLL_DISCOVERY));
    assert(c3_controller_poll_probe_mark(C3_POLL_PA_ESTABLISHED));
    task=&foreign;poll();assert(snapshots==1);task=&primary;
    poll();assert(snapshots==2);c3_controller_poll_probe_drain();
    poll();assert(snapshots==3);c3_controller_poll_probe_drain();
    for(unsigned i=C3_POLL_HANDOFF_BEGIN;i<C3_POLL_STAGE_COUNT;i++)
        assert(c3_controller_poll_probe_mark((c3_controller_poll_stage_t)i));
    while(snapshots<8) {poll();c3_controller_poll_probe_drain();}
    assert(logs==8 && hexes==8);
    for(unsigned i=0;i<20;i++){poll();c3_controller_poll_probe_drain();}
    for(unsigned i=0;i<C3_POLL_STAGE_COUNT;i++)
        assert(!c3_controller_poll_probe_mark((c3_controller_poll_stage_t)i));
    assert(snapshots==8 && logs==8 && hexes==8);
    puts("controller lifecycle observer: PASS (OS/manager mocked, no radio)");
}
