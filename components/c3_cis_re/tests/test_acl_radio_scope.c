#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../c3_activity_guard.c"
void poll_test_log(const char *fmt,...){(void)fmt;}
static uint16_t acl_id=C3_CIS_RE_DUAL_RECORD_BASE==2 ? 1u : 2u;
static TaskHandle_t current=(TaskHandle_t)1;
static bool isr,idle=true,released=true,retired=true,changed,failed;
static bool barrier_ok=true,publish_after_allocator,published;
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
static bool single_retired;
bool c3_acl_bis_single_retired(void){return single_retired;}
#endif
static unsigned captures,native_calls;
static uint8_t template_state=6;
static uint32_t generation=7;
uint8_t *lld_test_env,*lld_scan_env;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
int xPortInIsrContext(void){return isr;}
bool c3_sync_probe_retained_scan_idle(void){return false;}
bool c3_sync_probe_activity_released(void){return released;}
unsigned c3_sync_probe_manager_snapshot(uint8_t s[20],uint32_t *a)
{(void)s;*a=0;return 0;}
bool c3_rx_owner_idle(void){return idle;}
uint32_t c3_rx_owner_generation(void){return generation;}
bool c3_radio_callback_probe_stop_retired(void){return retired;}
unsigned __real_r_llm_activity_free_get(uint8_t *id){native_calls++;*id=3;return 0;}
bool c3_coex_acl_barrier(uint16_t handle)
{assert(handle==acl_id);if(publish_after_allocator)published=true;return barrier_ok;}
bool c3_coex_identity_capture(uint16_t handle,c3_coex_identity_t *s)
{
    *s=(c3_coex_identity_t){.count=9,.flags=7,.manager=0x3fcb0000,
        .link_env=0x3fcb1000,.record=0x3fcb2000,.link_id=(uint8_t)acl_id,.record_id=(uint16_t)(0x800u|acl_id),
        .link_mask=(uint16_t)(1u<<acl_id),.access_address=0x12345678,.crc_init=0xabcdef};
    s->states[0]=template_state;s->states[acl_id]=9;s->event_counter=(uint16_t)++captures;
    if(published)s->states[3]=1;
    if(changed)s->access_address++;
    return handle==acl_id && !failed;
}
int main(void)
{
    uint8_t id=99;
    assert(c3_activity_guard_acquire_acl_radio(acl_id));
    assert(c3_activity_guard_acl_radio_owned() && c3_activity_guard_acl_radio_ready());
    assert(__wrap_r_llm_activity_free_get(&id)==7 && id==9 && !native_calls);
    assert(!c3_activity_guard_release(true)); /* Old stop receipt is insufficient. */
    current=(TaskHandle_t)2;
    assert(!c3_activity_guard_acl_radio_owned() && c3_activity_guard_acl_radio_ready());
    assert(!c3_activity_guard_claim_acl_radio() && !c3_activity_guard_abort_acl_unstarted());
    current=(TaskHandle_t)1;
    changed=true;assert(!c3_activity_guard_acl_radio_ready());changed=false;
    failed=true;assert(!c3_activity_guard_acl_radio_ready());failed=false;
    assert(c3_activity_guard_abort_acl_unstarted());
    assert(!atomic_load(&active_count) && !owner);
    assert(c3_activity_guard_acquire_acl_radio(acl_id));
    assert(c3_activity_guard_claim_acl_radio());
    assert(!c3_activity_guard_claim_acl_radio() && !c3_activity_guard_abort_acl_unstarted());
    assert(!c3_activity_guard_release(true)); /* generation7 old retirement. */
    generation=8;idle=false;assert(!c3_activity_guard_release(true));idle=true;
    retired=false;assert(!c3_activity_guard_release(true));retired=true;
    lld_test_env=(uint8_t *)1;assert(!c3_activity_guard_release(true));lld_test_env=NULL;
    generation=9;assert(!c3_activity_guard_release(true));generation=8;
    assert(!c3_activity_guard_release(false) && c3_activity_guard_release(true));
    assert(!atomic_load(&active_count) && !owner && !acl_radio && !radio_claimed);
    assert(__wrap_r_llm_activity_free_get(&id)==0 && native_calls==1);
    released=false;assert(!c3_activity_guard_acquire_acl_radio(acl_id));released=true;
    idle=false;assert(!c3_activity_guard_acquire_acl_radio(acl_id));idle=true;
    isr=true;assert(!c3_activity_guard_acquire_acl_radio(acl_id));isr=false;
    atomic_store(&in_flight,1);assert(!c3_activity_guard_acquire_acl_radio(acl_id));atomic_store(&in_flight,0);
    assert(!atomic_load(&active_count));
    assert(!c3_activity_guard_acquire_acl_radio(acl_id==1u?2u:1u));
    barrier_ok=false;assert(!c3_activity_guard_acquire_acl_radio(acl_id));barrier_ok=true;
    assert(!atomic_load(&active_count));
    publish_after_allocator=true;assert(!c3_activity_guard_acquire_acl_radio(acl_id));
    assert(!atomic_load(&active_count));publish_after_allocator=published=false;
    assert(c3_activity_guard_acquire_acl_radio(acl_id));
    generation++;assert(!c3_activity_guard_abort_acl_unstarted());generation--;
    assert(c3_activity_guard_abort_acl_unstarted());
    assert(!c3_activity_guard_acquire_acl_constructor(acl_id)); /* state6 not FREE */
    template_state=0;
    assert(!c3_activity_guard_acquire_acl_radio(acl_id)); /* strict radio path unchanged */
    assert(c3_activity_guard_acquire_acl_constructor(acl_id));
    assert(c3_activity_guard_acl_constructor_owned() && c3_activity_guard_acl_radio_ready());
    assert(!c3_activity_guard_claim_acl_radio() && !radio_claimed);
    assert(!c3_activity_guard_release(true)); /* no fake retirement */
    id=99;assert(__wrap_r_llm_activity_free_get(&id)==7 && id==9);
    current=(TaskHandle_t)2;
    assert(!c3_activity_guard_acl_constructor_owned() && !c3_activity_guard_abort_acl_unstarted());
    current=(TaskHandle_t)1;
    changed=true;
    assert(!c3_activity_guard_acl_radio_ready() && !c3_activity_guard_abort_acl_unstarted());
    changed=false;template_state=6;
    assert(!c3_activity_guard_acl_radio_ready() && !c3_activity_guard_abort_acl_unstarted());
    template_state=0;
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    assert(!c3_activity_guard_retire_acl_single());
    current=(TaskHandle_t)2;
    assert(!c3_activity_guard_claim_acl_single());
    current=(TaskHandle_t)1;
    assert(c3_activity_guard_claim_acl_single());
    assert(!c3_activity_guard_claim_acl_single());
    assert(!c3_activity_guard_abort_acl_unstarted());
    assert(!c3_activity_guard_retire_acl_single());
    single_retired=true;
    current=(TaskHandle_t)2;
    assert(!c3_activity_guard_retire_acl_single());
    current=(TaskHandle_t)1;
    assert(c3_activity_guard_retire_acl_single());
    assert(!c3_activity_guard_retire_acl_single());
#endif
    assert(c3_activity_guard_abort_acl_unstarted());
    assert(!constructor_only && !acl_radio && !atomic_load(&active_count));
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
    single_retired=false;
    assert(c3_activity_guard_acquire_acl_constructor(acl_id));
    assert(c3_activity_guard_claim_acl_single());
    assert(!c3_activity_guard_retire_acl_single()); /* Previous receipt reset. */
    single_retired=true;
    assert(c3_activity_guard_retire_acl_single());
    assert(c3_activity_guard_abort_acl_unstarted());
#endif
    publish_after_allocator=true;
    assert(!c3_activity_guard_acquire_acl_constructor(acl_id));
    publish_after_allocator=published=false;
    barrier_ok=false;assert(!c3_activity_guard_acquire_acl_constructor(acl_id));barrier_ok=true;
    assert(!atomic_load(&active_count));
    uint8_t explicit_map[7];
    for(unsigned i=0;i<7u;++i)explicit_map[i]=c3_radio_jobs_dual_activity(C3_CIS_RE_DUAL_RECORD_BASE,i);
    uint8_t bad_map[7];memcpy(bad_map,explicit_map,7);bad_map[0]=(uint8_t)acl_id;
    assert(!c3_activity_guard_acquire_acl_constructor_map(acl_id,bad_map));
    assert(c3_activity_guard_acquire_acl_constructor_map(acl_id,explicit_map));
    explicit_map[0]=(uint8_t)acl_id; /* Acquirer retains its own map copy. */
    current=(TaskHandle_t)2;
    assert(c3_activity_guard_acl_constructor_authorized(acl_id));
    assert(!c3_activity_guard_acl_constructor_authorized(acl_id==1u?2u:1u));
    assert(!c3_activity_guard_abort_acl_unstarted());
    changed=true;assert(!c3_activity_guard_acl_constructor_authorized(acl_id));changed=false;
    current=(TaskHandle_t)1;assert(c3_activity_guard_abort_acl_unstarted());
    assert(!c3_activity_guard_acl_constructor_authorized(acl_id));
    /* The playback map can alias a different live ACL slot. Explicit maps
     * must fix that mismatch without relaxing the legacy map predicate. */
    acl_id=acl_id==1u?2u:1u;
    unsigned other_base=C3_CIS_RE_DUAL_RECORD_BASE==2u?3u:2u;
    for(unsigned i=0;i<7u;++i)explicit_map[i]=c3_radio_jobs_dual_activity(other_base,i);
    assert(!c3_activity_guard_acquire_acl_constructor(acl_id));
    assert(c3_activity_guard_acquire_acl_constructor_map(acl_id,explicit_map));
    assert(c3_activity_guard_acl_constructor_authorized(acl_id));
    assert(c3_activity_guard_abort_acl_unstarted());
    puts("ACL radio/constructor scope: PASS (native work modeled, no radio)");
}
