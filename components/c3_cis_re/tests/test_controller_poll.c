#include "c3_controller_poll_probe.h"
#include "c3_sync_probe.h"
#include "poll_host.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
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
    /* Consumer rearm while producer writes must not request a second writer. */
    c3_controller_poll_probe_drain();
    return 3;
}
void poll_test_log(const char *format,...){assert(format);logs++;}
void poll_test_hex(const void *bytes,unsigned count)
{const uint8_t *p=bytes;assert(count==3 && p[0]==5 && !p[1] && p[2]==14);hexes++;}
static void poll(void){unsigned before=native_calls;__wrap_r_rwip_schedule();assert(native_calls==before+1);}
int main(void)
{
    cache_enabled=false;poll();assert(!snapshots);cache_enabled=true;
    isr=true;poll();assert(!snapshots);isr=false;
    task=NULL;poll();assert(!snapshots);task=&primary;
    poll();assert(snapshots==1);poll();assert(snapshots==1);
    c3_controller_poll_probe_drain();assert(logs==1 && hexes==1);
    task=&foreign;poll();assert(snapshots==1);task=&primary;
    while(snapshots<8) {poll();c3_controller_poll_probe_drain();}
    assert(logs==8 && hexes==8);
    for(unsigned i=0;i<20;i++){poll();c3_controller_poll_probe_drain();}
    assert(snapshots==8 && logs==8 && hexes==8);
    puts("controller poll observer: PASS (OS/manager mocked, no radio)");
}
