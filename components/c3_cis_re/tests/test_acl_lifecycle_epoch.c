#include "c3_acl_epoch.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
extern uintptr_t __wrap_r_lld_con_start_eco(uintptr_t,uintptr_t);
extern uintptr_t __wrap_r_lld_con_cleanup(uintptr_t,uintptr_t,uintptr_t);
static unsigned starts,cleanups;static bool nested;
static void blocked(void)
{uint32_t unchanged=99;assert(!c3_acl_epoch_current(&unchanged)&&unchanged==99);}
uintptr_t __real_r_lld_con_cleanup(uintptr_t id,uintptr_t mode,uintptr_t reason)
{
 assert(id==3&&mode==1&&reason==22);blocked();uint32_t ticket;assert(!c3_acl_lifetime_current(&ticket));cleanups++;
 /* Models arbitrary raw a0 return only; does not free or access hardware. */
 return 0x89abcdefu;
}
uintptr_t __real_r_lld_con_start_eco(uintptr_t id,uintptr_t parameters)
{
 assert(id==3&&parameters==0x3fcb1234u);blocked();uint32_t ticket;assert(!c3_acl_lifetime_current(&ticket));starts++;
 if(nested){assert(__wrap_r_lld_con_cleanup(id,1,22)==0x89abcdefu);blocked();}
 return 0x75u;
}
int main(void)
{
 uint32_t before,after,life,life_after;
 assert(c3_acl_lifetime_current(&life));
 c3_acl_epoch_transition_begin();c3_acl_epoch_transition_end();
 assert(c3_acl_lifetime_current(&life_after)&&life==life_after);
 assert(c3_acl_epoch_current(&before));
 assert(__wrap_r_lld_con_start_eco(3,0x3fcb1234u)==0x75u);
 assert(starts==1&&!cleanups&&c3_acl_epoch_current(&after)&&after>before);before=after;
 assert(c3_acl_lifetime_current(&life_after)&&life_after>life);life=life_after;
 assert(__wrap_r_lld_con_cleanup(3,1,22)==0x89abcdefu);
 assert(cleanups==1&&c3_acl_epoch_current(&after)&&after>before);before=after;
 assert(c3_acl_lifetime_current(&life_after)&&life_after>life);
 nested=true;assert(__wrap_r_lld_con_start_eco(3,0x3fcb1234u)==0x75u);
 assert(starts==2&&cleanups==2&&c3_acl_epoch_current(&after)&&after>before);
 /* A faulted observer must not suppress or change the original native call. */
 c3_acl_epoch_transition_end();blocked();
 assert(__wrap_r_lld_con_start_eco(3,0x3fcb1234u)==0x75u);blocked();
 assert(starts==3&&cleanups==3);
 puts("ACL lifecycle epoch: PASS (raw forwarding, nested invalidation, sticky fault; native calls mocked)");
}
