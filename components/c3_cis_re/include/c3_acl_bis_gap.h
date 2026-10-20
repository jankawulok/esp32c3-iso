#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component geometry only. The native snapshot may name the NEXT ACL anchor.
 * Project at most one preceding interval; do not extrapolate arbitrary future
 * slots. Caller independently checks fresh identity, lead and radio ownership.
 * Units HUS: 1.25ms guards, 1.5ms receive reservation. */
enum { C3_ACL_GAP_INVALID=1u,C3_ACL_GAP_LEADING=2u,C3_ACL_GAP_TRAILING=4u };
/* Diagnostic reason bits, not native scheduler status. Same fixed geometry. */
static inline unsigned c3_acl_bis_gap_reasons(int64_t offset,uint32_t duration,uint32_t interval)
{
    if(!interval || duration>=interval)return C3_ACL_GAP_INVALID;
    if(offset<0) {
        if(offset<-(int64_t)interval)return C3_ACL_GAP_INVALID;
        offset+=interval;
    }
    if(offset>=(int64_t)interval)return C3_ACL_GAP_INVALID;
    unsigned reasons=0;
    if(offset<(int64_t)duration+2500)reasons|=C3_ACL_GAP_LEADING;
    if(offset+3000+2500>=interval)reasons|=C3_ACL_GAP_TRAILING;
    return reasons;
}

static inline bool c3_acl_bis_gap_fits(int64_t offset,uint32_t duration,uint32_t interval)
{ return c3_acl_bis_gap_reasons(offset,duration,interval)==0u; }

/* Read-only hypothetical policy. All offsets relative to the SAME confirmed
 * retired ACL anchor. Never a radio ownership or scheduling authorization. */
static inline bool c3_acl_bis_retired_shadow(int64_t target,int64_t now,
    int64_t retired,int64_t scheduled,uint32_t interval)
{
    if(!interval || (scheduled!=0 && scheduled!=(int64_t)interval) ||
       retired<0 || now<retired || now>=(int64_t)interval || target<now ||
       target>=(int64_t)interval)return false;
    return target>=retired+2500 && target+3000+2500<(int64_t)interval;
}

/* Alternate observation using the exact native next anchor, not a nominal
 * interval projection. Caller must bind it to matching event identity and a
 * receipt invalidated at the next ACL start. No scheduling authorization. */
static inline bool c3_acl_bis_native_next_shadow(int64_t target,int64_t now,
    int64_t retired,int64_t next,uint32_t interval)
{
    if(!interval || next<=0 || next>2*(int64_t)interval || retired<0 ||
       now<retired || now>=next || target<now || target>=next)return false;
    return target>=retired+2500 && target+3000+2500<next;
}
