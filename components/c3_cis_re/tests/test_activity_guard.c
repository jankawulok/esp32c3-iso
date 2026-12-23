#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include "../c3_activity_guard.c"
void poll_test_log(const char *fmt,...){(void)fmt;}
static TaskHandle_t current=(TaskHandle_t)1;
static bool idle=true,isr,fail_second;
static unsigned count=8,native_calls,checks,delay_calls;
static bool release_on_yield;
static unsigned release_after_delays;
#if C3_CIS_RE_STANDALONE_STREAM
uint8_t *lld_test_env, *lld_scan_env;
static uint8_t s_mgr_table[10u * 68u];
bool c3_sync_probe_activity_released(void){return true;}
bool c3_rx_owner_idle(void){return true;}
#endif
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
int xPortInIsrContext(void){return isr;}
void vTaskDelay(TickType_t ticks)
{
    (void)ticks;
    ++delay_calls;
    if (release_on_yield && delay_calls >= release_after_delays) {
        atomic_store_explicit(&in_flight, 0u, memory_order_seq_cst);
    }
}
bool c3_sync_probe_retained_scan_idle(void){return idle && !(fail_second && ++checks==2);}
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *addr)
{
#if C3_CIS_RE_STANDALONE_STREAM
    for(unsigned i=0;i<20;i++)states[i]=0u;
    *addr=(uint32_t)(uintptr_t)s_mgr_table;
    return count;
#else
    (void)states;*addr=0x3fc90000;return count;
#endif
}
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
#if C3_CIS_RE_STANDALONE_STREAM
    {
        const uint8_t slots[1]={8u};
        delay_calls=0;release_on_yield=true;release_after_delays=3u;
        atomic_store(&in_flight,1u);
        assert(c3_activity_guard_acquire_standalone_slots(slots,1u));
        assert(delay_calls==3u);
        assert(c3_activity_guard_release_standalone());
        delay_calls=0;release_on_yield=false;
        atomic_store(&in_flight,1u);
        assert(!c3_activity_guard_acquire_standalone_slots(slots,1u));
        assert(delay_calls==200u);
        atomic_store(&in_flight,0u);
    }
#endif
    puts("activity allocation freeze: PASS (no native reservation)");
}
