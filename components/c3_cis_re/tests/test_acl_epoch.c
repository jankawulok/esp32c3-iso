#include "c3_acl_epoch.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    c3_acl_epoch_t s=C3_ACL_EPOCH_INITIALIZER;uint32_t a,b=99;
    assert(c3_acl_epoch_read(&s,&a) && a==256);
    c3_acl_epoch_begin(&s);assert(!c3_acl_epoch_read(&s,&b) && b==99);
    c3_acl_epoch_begin(&s);c3_acl_epoch_end(&s);assert(!c3_acl_epoch_read(&s,&b));
    c3_acl_epoch_end(&s);assert(c3_acl_epoch_read(&s,&b) && b!=a);
    c3_acl_epoch_end(&s);assert(!c3_acl_epoch_read(&s,&a));
    c3_acl_epoch_begin(&s);c3_acl_epoch_end(&s);assert(!c3_acl_epoch_read(&s,&a));
    atomic_store(&s.word,0xfffffd00u);c3_acl_epoch_begin(&s);c3_acl_epoch_end(&s);
    assert(!c3_acl_epoch_read(&s,&a));
    atomic_store(&s.word,256u);
    for(unsigned i=0;i<255u;++i)c3_acl_epoch_begin(&s);
    c3_acl_epoch_begin(&s);assert(atomic_load(&s.word)==UINT32_MAX);
    assert(!c3_acl_epoch_read(NULL,&a));assert(!c3_acl_epoch_read(&s,NULL));
    puts("ACL epoch: PASS");
}
