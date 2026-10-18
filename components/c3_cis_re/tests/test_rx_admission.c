#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
TaskHandle_t xTaskGetHandle(const char *);
TickType_t xTaskGetTickCount(void);
#include "../c3_rx_admission.c"
const uint8_t f_hci_le_enh_rx_test_cmd_handler[32]={[16]=0x83,0xa7,0xc7,0x50,
    0x06,0xce,0xae,0x84,0x2a,0x84,0x82,0x97,0xb1,0x45};
static bool cache=true,idle=true,isr;
static TaskHandle_t current=(TaskHandle_t)1;
static TickType_t ticks=10;
static unsigned native_calls;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
TaskHandle_t xTaskGetHandle(const char *s){assert(!strcmp(s,"btController"));return (TaskHandle_t)2;}
TickType_t xTaskGetTickCount(void){return ticks;}
int xPortInIsrContext(void){return isr;}
bool spi_flash_cache_enabled(void){return cache;}
bool c3_sync_probe_retained_scan_idle(void){return idle;}
unsigned __real_r_llm_no_activity(void){native_calls++;return 0;}
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
static bool probe_owned=true,changed_identity,capture_failed,wrong_map;
bool c3_activity_guard_acl_probe_owned(void){return probe_owned;}
bool c3_coex_identity_capture(uint16_t handle,c3_coex_identity_t *s)
{
    *s=(c3_coex_identity_t){.count=9,.flags=7,.manager=0x3fcb0000,
        .link_env=0x3fcb1000,.record=0x3fcb2000,.record_id=0x802,.link_id=2,.link_mask=4};
    s->states[0]=6;s->states[2]=9;
    if(changed_identity)s->link_env+=4;
    if(wrong_map)s->states[1]=1;
    return !capture_failed && handle==2;
}
static void shadow_arm(void)
{
    current=(TaskHandle_t)1;idle=false;isr=false;cache=true;
    assert(c3_rx_admission_arm_acl_shadow(2));current=(TaskHandle_t)2;
}
#endif
static uintptr_t caller(void){return (uintptr_t)f_hci_le_enh_rx_test_cmd_handler+28;}
#if C3_CIS_RE_ACL_RADIO_SCOPE
static bool radio_owned,radio_ready=true,radio_claimed;
bool c3_activity_guard_acl_radio_owned(void){return radio_owned;}
bool c3_activity_guard_acl_radio_ready(void){return radio_ready;}
bool c3_activity_guard_claim_acl_radio(void)
{if(!radio_ready || radio_claimed)return false;radio_claimed=true;return true;}
static void radio_arm(void)
{
    current=(TaskHandle_t)1;radio_owned=radio_ready=true;radio_claimed=false;
    idle=false;cache=true;isr=false;assert(c3_rx_admission_arm());current=(TaskHandle_t)2;
}
#endif
static void arm(void){current=(TaskHandle_t)1;idle=cache=true;isr=false;assert(c3_rx_admission_arm());current=(TaskHandle_t)2;}
int main(void)
{
    assert(callsite_valid());
    assert(filter(0,caller())==0); /* no request */
    arm();assert(!c3_rx_admission_arm());
    assert(filter(0,caller()+2)==0); /* unrelated caller cannot consume */
    assert(filter(0,caller())==1);assert(filter(0,caller())==0);
    arm();idle=false;assert(filter(0,caller())==0);idle=true;assert(filter(0,caller())==0);
    arm();current=(TaskHandle_t)3;assert(filter(0,caller())==0);
    arm();ticks+=101;assert(filter(0,caller())==0);
    arm();assert(filter(1,caller())==1);assert(filter(0,caller())==0);
    arm();c3_rx_admission_disarm();assert(filter(0,caller())==0);
    arm();cache=false;assert(__wrap_r_llm_no_activity()==0);assert(native_calls==1);
    cache=true;isr=true;assert(__wrap_r_llm_no_activity()==0);assert(native_calls==2);
    isr=false;c3_rx_admission_disarm();
    current=(TaskHandle_t)1;idle=false;assert(!c3_rx_admission_arm());
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
    shadow_arm();assert(filter(0,caller())==0);
    assert(c3_rx_admission_acl_shadow_result()==3); /* Qualified yet rejected. */
    assert(filter(0,caller())==0); /* One use. */
    shadow_arm();assert(filter(1,caller())==0);
    assert(c3_rx_admission_acl_shadow_result()==7); /* Still reject native idle. */
    shadow_arm();assert(filter(0,caller()+2)==0);
    assert(!c3_rx_admission_acl_shadow_result());
    assert(filter(0,caller())==0 && c3_rx_admission_acl_shadow_result()==3);
    shadow_arm();changed_identity=true;assert(filter(0,caller())==0);
    assert(c3_rx_admission_acl_shadow_result()==1);changed_identity=false;
    shadow_arm();capture_failed=true;assert(filter(0,caller())==0);
    assert(c3_rx_admission_acl_shadow_result()==1);capture_failed=false;
    shadow_arm();ticks+=101;assert(filter(0,caller())==0);
    assert(c3_rx_admission_acl_shadow_result()==1);
    shadow_arm();current=(TaskHandle_t)3;assert(filter(0,caller())==0);
    assert(c3_rx_admission_acl_shadow_result()==1);
    current=(TaskHandle_t)1;probe_owned=false;
    assert(!c3_rx_admission_arm_acl_shadow(2));probe_owned=true;
    wrong_map=true;assert(!c3_rx_admission_arm_acl_shadow(2));wrong_map=false;
    assert(!c3_rx_admission_arm_acl_shadow(1));
#endif
#if C3_CIS_RE_ACL_RADIO_SCOPE
    radio_arm();assert(filter(0,caller())==1 && radio_claimed);
    assert(filter(0,caller())==0);
    radio_arm();radio_ready=false;assert(filter(0,caller())==0);
    radio_arm();assert(filter(1,caller())==0); /* Contradictory native idle. */
    radio_arm();ticks+=101;assert(filter(0,caller())==0);
    radio_arm();current=(TaskHandle_t)3;assert(filter(0,caller())==0);
    current=(TaskHandle_t)1;radio_ready=false;radio_claimed=false;assert(!c3_rx_admission_arm());
    radio_owned=false;
#endif
    puts("scoped RX admission: PASS (no radio)");
}
