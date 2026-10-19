#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include "../c3_activity_guard.c"
void poll_test_log(const char *fmt,...){(void)fmt;}
static TaskHandle_t current=(TaskHandle_t)1;
static bool isr,bad_second,extra_activity,barrier_fail;
static uint8_t template_state=6;
static unsigned captures,native_calls;
uint8_t *lld_test_env, *lld_scan_env;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
int xPortInIsrContext(void){return isr;}
bool c3_sync_probe_retained_scan_idle(void){return false;}
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *addr)
{(void)states;*addr=0;return 0;}
unsigned __real_r_llm_activity_free_get(uint8_t *id){native_calls++;*id=3;return 0;}
bool c3_coex_identity_capture(uint16_t handle,c3_coex_identity_t *s)
{
    *s=(c3_coex_identity_t){.count=9,.flags=7,.manager=0x3fcb0000,
        .link_env=0x3fcb1000,.record=0x3fcb2000,.link_id=2,.record_id=0x802,.link_mask=4};
    s->states[0]=template_state;s->states[2]=9;
    if(extra_activity)s->states[1]=1;
    if(bad_second && ++captures==2)s->link_env+=4;
    return handle==2;
}
bool c3_coex_acl_barrier(uint16_t handle){return handle==2 && !barrier_fail;}
int main(void)
{
    uint8_t id=99;
    assert(!c3_activity_guard_acquire()); /* RX admission remains ACL-idle. */
    assert(c3_activity_guard_acquire_acl_probe(2));
    assert(atomic_load(&active_count)==9 && acl_probe);
    assert(c3_activity_guard_acl_probe_owned());
    assert(!c3_activity_guard_acquire_acl_probe(2));
    assert(__wrap_r_llm_activity_free_get(&id)==7 && id==9 && !native_calls);
    assert(!c3_activity_guard_release(true)); /* Probe cannot claim radio retirement. */
    current=(TaskHandle_t)2;assert(!c3_activity_guard_acl_probe_owned());assert(!c3_activity_guard_release_acl_probe());current=(TaskHandle_t)1;
    isr=true;assert(!c3_activity_guard_release_acl_probe());isr=false;
    assert(c3_activity_guard_release_acl_probe());assert(!atomic_load(&active_count) && !owner && !acl_probe);
    assert(!c3_activity_guard_release_acl_probe());
    assert(__wrap_r_llm_activity_free_get(&id)==0 && id==3 && native_calls==1);
    extra_activity=true;assert(!c3_activity_guard_acquire_acl_probe(2));extra_activity=false;
    lld_test_env=(uint8_t *)1;assert(!c3_activity_guard_acquire_acl_probe(2));lld_test_env=NULL;
    lld_scan_env=(uint8_t *)1;assert(!c3_activity_guard_acquire_acl_probe(2));lld_scan_env=NULL;
    bad_second=true;captures=0;assert(!c3_activity_guard_acquire_acl_probe(2));bad_second=false;
    assert(!atomic_load(&active_count) && !owner && !acl_probe);
    atomic_store(&in_flight,1);assert(!c3_activity_guard_acquire_acl_probe(2));atomic_store(&in_flight,0);
    assert(!atomic_load(&active_count));
    isr=true;assert(!c3_activity_guard_acquire_acl_probe(2));isr=false;
    current=NULL;assert(!c3_activity_guard_acquire_acl_probe(2));current=(TaskHandle_t)1;
    assert(c3_activity_guard_acquire_acl_probe(2) && c3_activity_guard_release_acl_probe());
    template_state=0;
    assert(c3_activity_guard_acquire_acl_probe(2) && c3_activity_guard_release_acl_probe());
    barrier_fail=true;assert(!c3_activity_guard_acquire_acl_probe(2));barrier_fail=false;
    assert(!atomic_load(&active_count));
    template_state=1;assert(!c3_activity_guard_acquire_acl_probe(2));
    puts("ACL-only allocation freeze: PASS (no RX admission)");
}
