#include "c3_native_receiver_stream.h"
bool c3_native_receiver_stream_config_valid(const c3_native_stream_config_t *c)
{
    return c && c->discovery && c->big && c->drain_period_ms &&
        c->delivery_budget<=8u && c->selection_timeout_ms<=10000u && c->lead_hus<=1000000u;
}
