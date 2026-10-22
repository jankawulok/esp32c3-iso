#include "c3_acl_controller_preflight.h"
#include "c3_acl_epoch.h"
#include "c3_backing_observation.h"
#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static unsigned depth,captures,checks,logs,epoch=256,cycles;
static int isr,change;
static char last[512];
void ctrl_test_enter(void *m){assert(m && depth==0);depth++;}
void ctrl_test_exit(void *m){assert(m && depth==1);depth--;}
int xPortInIsrContext(void){return isr;}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return (void *)0x1000;}
TickType_t xTaskGetTickCount(void){return 7;}
const char *pcTaskGetName(TaskHandle_t t){assert(t==(void *)0x1000);return "host-controller-substitute";}
uint32_t esp_cpu_get_cycle_count(void){return ++cycles;}
void poll_test_log(const char *s,...){assert(s && !depth);va_list ap;va_start(ap,s);vsnprintf(last,sizeof(last),s,ap);va_end(ap);logs++;}
bool c3_acl_epoch_current(uint32_t *out){*out=epoch;return true;}
bool c3_coex_acl_timing_capture(uint16_t handle,c3_acl_timing_snapshot_t *out)
{
    assert(depth==1 && handle==1);captures++;*out=(c3_acl_timing_snapshot_t){.lifecycle_epoch=epoch};
    if(change)epoch+=256;return true;
}
bool c3_acl_protection_before_anchor(const c3_iso_scheduler_t *s,uint32_t g,
    const c3_acl_timing_snapshot_t *a,const c3_acl_timing_snapshot_t *b,uint16_t handle,
    uint64_t now,uint32_t age,uint32_t setup,uint32_t tail,uint32_t lead)
{
    (void)b;(void)now;assert(depth==1 && s->generation==7 && g==7 && a->lifecycle_epoch==256);
    assert(handle==1 && age==2000 && setup==2500 && tail==2500 && lead==3075);checks++;return true;
}
/* Native mapper is substituted here; real layouts are covered by the
 * backing validator tests and the bounded on-device diagnostic. */
bool c3_coex_backing_preview(uint16_t handle,const c3_acl_timing_snapshot_t *t,
    c3_backing_observation_t *out)
{
    assert(depth==1 && handle==1 && t && out);return true;
}
bool c3_backing_observation_validate(const c3_backing_observation_t *o,uint16_t h,
    const uint8_t *ids,unsigned n,uint16_t *mask)
{
    assert(depth==1 && o && h==1 && n==7 && ids[0]==2 && ids[6]==7);
    *mask=0x1fc;return true;
}
int main(void)
{
    c3_acl_timing_snapshot_t t={.lifecycle_epoch=256};c3_iso_scheduler_t s={.generation=7};
    assert(!c3_acl_controller_preflight_offer(1,NULL,&s));
    assert(c3_acl_controller_preflight_offer(1,&t,&s));
    t.lifecycle_epoch=999;s.generation=999; /* Caller storage is borrowed only during offer. */
    assert(!c3_acl_controller_preflight_offer(1,&t,&s));
    isr=1;c3_acl_controller_preflight_poll();assert(!captures);isr=0;
    c3_acl_controller_preflight_poll();assert(captures==1 && checks==1 && !depth);
    c3_acl_controller_preflight_poll();assert(captures==1);
    assert(!c3_acl_controller_preflight_offer(1,&t,&s));
    c3_acl_controller_preflight_drain();assert(logs==1 && strstr(last,"fit=1"));
    c3_acl_controller_preflight_drain();assert(logs==1 && strstr(last,"fit=1"));
    t.lifecycle_epoch=256;s.generation=7;
    assert(c3_acl_controller_preflight_offer(1,&t,&s));epoch=512;
    c3_acl_controller_preflight_poll();assert(captures==1 && checks==1);
    c3_acl_controller_preflight_drain();assert(logs==2 && strstr(last,"fit=0") && strstr(last,"captured=0"));
    epoch=256;change=1;assert(c3_acl_controller_preflight_offer(1,&t,&s));
    c3_acl_controller_preflight_poll();assert(captures==2 && checks==2 && !depth);
    c3_acl_controller_preflight_drain();assert(logs==3 && strstr(last,"fit=0"));
    puts("controller ACL mailbox: PASS");
}
