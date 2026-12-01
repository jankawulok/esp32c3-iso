#include "sdkconfig.h"
#include "c3_acl_epoch.h"
#include "esp_attr.h"
#if C3_CIS_RE_ACL_STREAM_BOUNDARY_TRACE
#include "c3_acl_boundary_trace.h"
#define BOUNDARY(k,a,b,c) c3_acl_boundary_record(k,a,b,c)
#else
#define BOUNDARY(k,a,b,c) ((void)0)
#endif
/* Same raw register shims already evidenced in c3_acl_trace.c. No new native
 * prototype inference. These wrappers add no logging or pointer dereferences. */
#if !CONFIG_C3_CIS_RE_ACL_TRACE
extern uintptr_t __real_r_lld_con_evt_start_cbk_eco(uintptr_t);
extern uintptr_t __real_r_lld_con_frm_cbk(uintptr_t,uintptr_t,uintptr_t);
uintptr_t IRAM_ATTR __wrap_r_lld_con_evt_start_cbk_eco(uintptr_t env)
{
    BOUNDARY(1u,env,0u,0u);
    c3_acl_epoch_transition_begin();
    uintptr_t result=__real_r_lld_con_evt_start_cbk_eco(env);
    c3_acl_epoch_transition_end();BOUNDARY(2u,env,0u,0u);return result;
}
uintptr_t IRAM_ATTR __wrap_r_lld_con_frm_cbk(uintptr_t a,uintptr_t b,uintptr_t c)
{
    BOUNDARY(3u,a,b,c);
    c3_acl_epoch_transition_begin();
    uintptr_t result=__real_r_lld_con_frm_cbk(a,b,c);
    c3_acl_epoch_transition_end();BOUNDARY(4u,a,b,c);return result;
}
#if !C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
#if !CONFIG_C3_CIS_RE_RX_PARAM_PROBE
extern uintptr_t __real_r_sch_arb_insert(uintptr_t);
uintptr_t IRAM_ATTR __wrap_r_sch_arb_insert(uintptr_t object)
{
    c3_acl_epoch_transition_begin();
    uintptr_t result=__real_r_sch_arb_insert(object);
    c3_acl_epoch_transition_end();return result;
}
#endif
#if !C3_CIS_RE_RX_JOB_CALLBACK
extern uintptr_t __real_r_sch_arb_remove(uintptr_t,uintptr_t);
uintptr_t IRAM_ATTR __wrap_r_sch_arb_remove(uintptr_t object,uintptr_t mode)
{
    c3_acl_epoch_transition_begin();
    uintptr_t result=__real_r_sch_arb_remove(object,mode);
    c3_acl_epoch_transition_end();return result;
}
#endif
#endif
#endif
