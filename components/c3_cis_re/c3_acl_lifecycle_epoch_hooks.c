#include <stdint.h>
#include "c3_acl_epoch.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define LIFECYCLE_IRAM IRAM_ATTR
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 register width");
#else
#define LIFECYCLE_IRAM
#endif
/* Raw register forwarding shims, not original native C prototypes. Pinned
 * start_eco saves incoming a0/a1 and returns status in a0. Cleanup consumes
 * a0/a1/a2; cited native callers ignore its return. Preserve raw a0 anyway.
 * No node reads, allocation, logging, scheduler mutation or retry here. */
extern uintptr_t __real_r_lld_con_start_eco(uintptr_t,uintptr_t);
extern uintptr_t __real_r_lld_con_cleanup(uintptr_t,uintptr_t,uintptr_t);
uintptr_t LIFECYCLE_IRAM __wrap_r_lld_con_start_eco(uintptr_t id,uintptr_t parameters)
{
 c3_acl_epoch_transition_begin();c3_acl_lifetime_transition_begin();
 uintptr_t result=__real_r_lld_con_start_eco(id,parameters);
 c3_acl_lifetime_transition_end();c3_acl_epoch_transition_end();return result;
}
uintptr_t LIFECYCLE_IRAM __wrap_r_lld_con_cleanup(uintptr_t id,uintptr_t mode,uintptr_t reason)
{
 c3_acl_epoch_transition_begin();c3_acl_lifetime_transition_begin();
 uintptr_t result=__real_r_lld_con_cleanup(id,mode,reason);
 c3_acl_lifetime_transition_end();c3_acl_epoch_transition_end();return result;
}
