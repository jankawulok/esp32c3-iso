/* Real task handoff code, mocked clocks/host and manager observations. No MMIO. */
#include "c3_bis_handoff.h"
#include "freertos/task.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static bool acl,manager,released=true,scan;
static unsigned waits,resets,advances,retained_reads;
static bool unstable;
static int task,context;
int xPortInIsrContext(void){return 0;}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return &task;}
void vTaskDelay(TickType_t ticks){assert(ticks==pdMS_TO_TICKS(10));waits++;}
void test_reacquire_log(const char *format,...){(void)format;}
bool c3_sync_probe_activity_released(void){return released;}
bool c3_sync_probe_controller_idle(void){return manager;}
bool c3_sync_probe_retained_scan_idle(void){retained_reads++;return !unstable || retained_reads%2u;}
void c3_sync_probe_log_manager_states(void){}
int ble_gap_disc_active(void){return scan;}
int ble_hs_startup_go(void){resets++;manager=true;return 0;}
int64_t esp_timer_get_time(void){return 1000;}
void c3_bt_probe_time_read(uint32_t *c,uint32_t *f){*c=100;*f=20;}
static bool idle(void *c){assert(c==&context);return acl;}
bool c3_bis_plan_advance(c3_bis_plan_t *p,const c3_biginfo_t *i,uint64_t now,uint32_t lead)
{assert(p && i && now==62520 && lead==40000);advances++;return true;}
bool c3_sync_probe_get_bis_candidate(c3_biginfo_t *i,c3_bis_plan_t *p)
{(void)i;(void)p;return false;}
bool c3_biginfo_not_older(const c3_biginfo_t *a,const c3_biginfo_t *b)
{(void)a;(void)b;return false;}
bool c3_bis_rx_candidate_refresh(const c3_bis_rx_candidate_t *a,const c3_biginfo_t *b,c3_bis_rx_candidate_t *c)
{(void)a;(void)b;(void)c;return false;}
int main(void)
{
    c3_biginfo_t info={0};c3_bis_plan_t plan={.anchor_hus=1234},saved=plan;
    uint32_t coarse=9,fine=8;
    /* A live ACL refuses before any wait/reset/clock/plan operation, even if
     * the raw manager snapshot says idle. */
    manager=true;
    assert(!c3_bis_handoff_prepare(&info,&plan,idle,&context,40000,&coarse,&fine));
    assert(!waits && !resets && !advances && coarse==9 && fine==8 && !memcmp(&plan,&saved,sizeof plan));
    acl=true;
    assert(c3_bis_handoff_prepare(&info,&plan,idle,&context,40000,&coarse,&fine));
    assert(!resets && advances==1 && coarse==100 && fine==20);
    advances=0;manager=false;coarse=9;fine=8;
#if C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG
    assert(c3_bis_handoff_prepare(&info,&plan,idle,&context,40000,&coarse,&fine));
    assert(waits==1 && !resets && advances==1 && retained_reads==2);
    unstable=true;retained_reads=waits=resets=advances=0;coarse=9;fine=8;
    assert(!c3_bis_handoff_prepare(&info,&plan,idle,&context,40000,&coarse,&fine));
    assert(waits==1 && !resets && !advances && coarse==9 && fine==8 && !memcmp(&plan,&saved,sizeof plan));
#elif C3_CIS_RE_HANDOFF_NO_RESET
    assert(!c3_bis_handoff_prepare(&info,&plan,idle,&context,40000,&coarse,&fine));
    assert(waits==20 && !resets && !advances && coarse==9 && fine==8 && !memcmp(&plan,&saved,sizeof plan));
#else
    assert(c3_bis_handoff_prepare(&info,&plan,idle,&context,40000,&coarse,&fine));
    assert(waits==20 && resets==1 && advances==1);
#endif
    puts("handoff policy: PASS (no radio)");return 0;
}
