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
