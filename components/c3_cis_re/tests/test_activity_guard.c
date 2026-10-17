#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include "../c3_activity_guard.c"
void poll_test_log(const char *fmt,...){(void)fmt;}
static TaskHandle_t current=(TaskHandle_t)1;
static bool idle=true,isr,fail_second;
static unsigned count=8,native_calls,checks;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
int xPortInIsrContext(void){return isr;}
bool c3_sync_probe_retained_scan_idle(void){return idle && !(fail_second && ++checks==2);}
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *addr)
{(void)states;*addr=0x3fc90000;return count;}
unsigned __real_r_llm_activity_free_get(uint8_t *id){native_calls++;*id=3;return 0;}
int main(void)
{
    uint8_t id=99;
    assert(__wrap_r_llm_activity_free_get(&id)==0 && id==3 && native_calls==1);
    assert(c3_activity_guard_acquire());assert(!c3_activity_guard_acquire());
    assert(__wrap_r_llm_activity_free_get(&id)==7 && id==8 && native_calls==1);
    assert(!c3_activity_guard_release(false));
    current=(TaskHandle_t)2;assert(!c3_activity_guard_release(true));current=(TaskHandle_t)1;
    isr=true;assert(!c3_activity_guard_release(true));isr=false;
    assert(c3_activity_guard_release(true));assert(!c3_activity_guard_release(true));
    assert(__wrap_r_llm_activity_free_get(&id)==0 && native_calls==2);
    atomic_store(&in_flight,1);assert(!c3_activity_guard_acquire());assert(!atomic_load(&active_count));atomic_store(&in_flight,0);
    fail_second=true;checks=0;assert(!c3_activity_guard_acquire());assert(!atomic_load(&active_count));fail_second=false;
    idle=false;assert(!c3_activity_guard_acquire());idle=true;
    count=11;assert(!c3_activity_guard_acquire());count=7;assert(!c3_activity_guard_acquire());
    count=10;assert(c3_activity_guard_acquire());assert(__wrap_r_llm_activity_free_get(&id)==7 && id==10);
    assert(c3_activity_guard_release(true));assert(atomic_load(&in_flight)==0);
    puts("activity allocation freeze: PASS (no native reservation)");
}
