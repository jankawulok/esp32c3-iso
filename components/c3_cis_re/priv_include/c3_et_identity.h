#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component observation format, NOT a native layout or stop authorization.
 * Stable means repeated sampled values agree; hardware ABA remains possible. */
typedef struct {
    uint32_t callback,token,head,raw2_mask;
    unsigned consumer,count;
    bool available,stable,valid,published,eof;
} c3_et_identity_t;
enum {
    C3_ET_UNAVAILABLE=1u, C3_ET_CHANGED=2u, C3_ET_QUEUE=4u,
    C3_ET_LIFETIME=8u, C3_ET_CALLBACK=16u, C3_ET_TOKEN=32u,
    C3_ET_REFERENCE=64u, C3_ET_STATE=128u, C3_ET_MULTIPLE=256u
};
static inline __attribute__((always_inline)) uint32_t c3_et_identity_errors(
    const c3_et_identity_t *s,uint32_t callback,uint32_t token,uint16_t reference)
{
    if(!s || !s->available)return C3_ET_UNAVAILABLE;
    uint32_t e=0;
    if(!s->stable)e|=C3_ET_CHANGED;
    if(s->consumer>=16u || !s->count || s->count>16u || !s->valid)e|=C3_ET_QUEUE;
    if(!s->published || s->eof)e|=C3_ET_LIFETIME;
    if(!callback || s->callback!=callback)e|=C3_ET_CALLBACK;
    if(!token || s->token!=token)e|=C3_ET_TOKEN;
    if((uint16_t)(s->head>>16)!=reference)e|=C3_ET_REFERENCE;
    if(((s->head>>3)&7u)!=2u)e|=C3_ET_STATE;
    if(s->consumer>=16u || s->raw2_mask!=(1u<<s->consumer))e|=C3_ET_MULTIPLE;
    return e;
}
