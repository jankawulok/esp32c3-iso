/* Deterministic host model of public operations, not radio/ABI qualification. */
#include "c3_bis_reacquire.h"
#include "c3_bis_handoff.h"
#include <assert.h>
#include <stdio.h>
static atomic_bool enabled,pause_request,pause_receipt,requested,established,reset_request;
static atomic_uint handle,reset_receipt;
static c3_bis_acquisition_state_t state={&enabled,&pause_request,&pause_receipt,
    &requested,&established,&handle};
static bool pause_ok,released,scanning,idle,race_establish,clear_pending,reset_ok;
static int scan_result,create_result,terminate_result;
static unsigned delays,cancels,creates,terminates,resets,starts;
static bool host_release,retained,changed;
static unsigned retained_checks;
bool c3_sync_probe_retained_scan_idle(void){return retained && !(changed && ++retained_checks==2u);}
void c3_bis_receiver_stopping(void) {}
void test_reacquire_log(const char *format,...) { (void)format; }
int xPortInIsrContext(void) { return 0; }
void *xTaskGetCurrentTaskHandle(void) { return &state; }
void vTaskDelay(unsigned ticks)
{
    assert(ticks==10);++delays;
    if(pause_ok && atomic_load(&pause_request)) atomic_store(&pause_receipt,true);
    if(reset_ok && atomic_load(&reset_request)) atomic_store(&reset_receipt,1);
    if(host_release && terminates) atomic_store(&established,false);
}
int ble_gap_disc_active(void) { return scanning; }
int ble_gap_disc_cancel(void)
{ ++cancels;if(!scan_result) scanning=false;return scan_result; }
int ble_gap_periodic_adv_sync_create_cancel(void)
{
    ++creates;
    if(!create_result) {
        if(race_establish) atomic_store(&established,true);
        else if(clear_pending) atomic_store(&requested,false);
    }
    return create_result;
}
int ble_gap_periodic_adv_sync_terminate(uint16_t h)
{ assert(h==17);++terminates;return terminate_result; }
bool c3_sync_probe_activity_released(void) { return released; }
bool c3_sync_probe_controller_idle(void) { return idle; }
void c3_sync_probe_log_manager_states(void) {}
void c3_sync_probe_set_established(bool value) { assert(!value); }
bool c3_bis_handoff_controller_reset(c3_bis_plan_t *plan)
{ assert(plan);++resets;idle=reset_ok;return reset_ok; }
static bool start(void *context)
{ assert(context==&state);++starts;scanning=true;return true; }
static void setup(void)
{
    atomic_store(&enabled,true);atomic_store(&pause_request,false);
    atomic_store(&pause_receipt,false);atomic_store(&requested,true);
    atomic_store(&established,false);atomic_store(&handle,17);
    atomic_store(&reset_request,false);atomic_store(&reset_receipt,0);
    pause_ok=released=scanning=idle=clear_pending=reset_ok=true;race_establish=false;
    scan_result=create_result=terminate_result=0;
    delays=cancels=creates=terminates=resets=starts=0;
    host_release=retained=changed=false;retained_checks=0;
}
int main(void)
{
    setup();assert(!c3_bis_acquisition_cancel(NULL) && cancels==0);
    setup();pause_ok=false;
    assert(!c3_bis_acquisition_cancel(&state) && delays==100 && cancels==0);
    setup();assert(c3_bis_acquisition_cancel(&state));
    assert(cancels==1 && creates==1 && terminates==0 && !atomic_load(&enabled));
    setup();race_establish=true;assert(c3_bis_acquisition_cancel(&state));
    assert(terminates==1 && !atomic_load(&established) && !atomic_load(&requested));
    setup();scan_result=99;assert(!c3_bis_acquisition_cancel(&state) && creates==0);
    setup();create_result=99;assert(!c3_bis_acquisition_cancel(&state) && terminates==0);
    setup();race_establish=true;terminate_result=99;
    assert(!c3_bis_acquisition_cancel(&state) && atomic_load(&established));
    setup();race_establish=true;released=false;
    assert(!c3_bis_acquisition_cancel(&state) && terminates==1 && delays==101);
    setup();clear_pending=false;
    assert(!c3_bis_acquisition_cancel(&state) && atomic_load(&requested) && delays==101);
    setup();assert(!c3_bis_reacquire(false,&reset_request,&reset_receipt,start,&state));
    assert(resets==0 && starts==0);
    setup();scanning=false;reset_ok=false;
    assert(!c3_bis_reacquire(true,&reset_request,&reset_receipt,start,&state));
    assert(starts==0 && delays==100);
    setup();scanning=false;idle=false;
#if C3_CIS_RE_HANDOFF_NO_RESET
    assert(!c3_bis_reacquire(true,&reset_request,&reset_receipt,start,&state));
    assert(!resets && !starts && !atomic_load(&reset_request));
#if C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG
    setup();scanning=false;idle=false;retained=true;
    assert(c3_bis_reacquire(true,&reset_request,&reset_receipt,start,&state));
    assert(!resets && starts==1 && delays==2);
    setup();scanning=false;idle=false;retained=changed=true;
    assert(!c3_bis_reacquire(true,&reset_request,&reset_receipt,start,&state));
    assert(!resets && !starts && !atomic_load(&reset_request));
#endif
#else
    assert(c3_bis_reacquire(true,&reset_request,&reset_receipt,start,&state));
    assert(resets==1 && starts==1 && atomic_load(&reset_receipt)==1);
#endif
    setup();atomic_store(&established,true);
    assert(!c3_bis_acquisition_release_for_rx(&enabled,&established,&handle));
    assert(terminates==1 && delays==100 && atomic_load(&established));
    setup();released=false;
    assert(!c3_bis_acquisition_release_for_rx(&enabled,&established,&handle));
    assert(delays==100 && !atomic_load(&enabled));
    setup();atomic_store(&established,true);host_release=true;
    assert(c3_bis_acquisition_release_for_rx(&enabled,&established,&handle));
    assert(delays==1 && !atomic_load(&enabled) && !atomic_load(&established));
    puts("PASS: cancellation/reacquisition and independent physical/host handoff receipts");
}
