#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
/* Component observation epoch, not a native layout or scheduling lock.
 * Low8 bits count nested observed transitions; upper24 bits never wrap.
 * Overflow/unbalanced exit permanently faults until reboot. Default shared
 * observer is opt-in. Even a matching ticket is NOT native admission permission. */
typedef struct { atomic_uint word; } c3_acl_epoch_t;
#define C3_ACL_EPOCH_INITIALIZER { ATOMIC_VAR_INIT(256u) }
void c3_acl_epoch_begin(c3_acl_epoch_t *);
void c3_acl_epoch_end(c3_acl_epoch_t *);
bool c3_acl_epoch_read(const c3_acl_epoch_t *,uint32_t *ticket);
void c3_acl_epoch_transition_begin(void);
void c3_acl_epoch_transition_end(void);
bool c3_acl_epoch_current(uint32_t *ticket);

/* Separate allocation/cleanup observation: ordinary frame/arbiter transitions
 * do not invalidate this ticket. Still NOT a lifetime lock or complete runtime
 * coverage proof. Only qualified lifecycle hooks may bracket native changes. */
void c3_acl_lifetime_transition_begin(void);
void c3_acl_lifetime_transition_end(void);
bool c3_acl_lifetime_current(uint32_t *ticket);
