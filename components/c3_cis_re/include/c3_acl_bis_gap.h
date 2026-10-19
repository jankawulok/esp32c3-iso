#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component geometry only. The native snapshot may name the NEXT ACL anchor.
 * Project at most one preceding interval; do not extrapolate arbitrary future
 * slots. Caller independently checks fresh identity, lead and radio ownership.
 * Units HUS: 1.25ms guards, 1.5ms receive reservation. */
static inline bool c3_acl_bis_gap_fits(int64_t offset,uint32_t duration,uint32_t interval)
{
    if(!interval || duration>=interval)return false;
    if(offset<0) {
        if(offset<-(int64_t)interval)return false;
        offset+=interval;
    }
    if(offset>=(int64_t)interval)return false;
    return offset>=(int64_t)duration+2500 && offset+3000+2500<interval;
}
