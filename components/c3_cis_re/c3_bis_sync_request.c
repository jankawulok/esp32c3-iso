#include "c3_bis_sync_request.h"
#include <stddef.h>
bool c3_bis_sync_request_publish(c3_bis_sync_request_t *s,const c3_broadcast_source_t *source)
{
    if (!s || !source || source->sid>15u || source->address_type>1u) return false;
    unsigned expected=0;
    if (!atomic_compare_exchange_strong_explicit(&s->state,&expected,1,
            memory_order_acquire,memory_order_relaxed)) return false;
    s->source=*source;
    atomic_store_explicit(&s->state,2,memory_order_release);
    return true;
}
bool c3_bis_sync_request_take(c3_bis_sync_request_t *s,c3_broadcast_source_t *source)
{
    if (!s || !source) return false;
    unsigned expected=2;
    if (!atomic_compare_exchange_strong_explicit(&s->state,&expected,3,
            memory_order_acquire,memory_order_relaxed)) return false;
    *source=s->source;
    atomic_store_explicit(&s->state,0,memory_order_release);
    return true;
}
void c3_bis_sync_request_reset(c3_bis_sync_request_t *s)
{
    if (s) atomic_store_explicit(&s->state,0,memory_order_release);
}
