#include "c3_bis_repetition.h"
#define COUNTER_MASK ((UINT64_C(1)<<39)-1)
bool c3_bis_copy_begin(c3_bis_copy_gate_t *g, uint8_t bis,
    uint64_t payload, uint8_t opportunities)
{
    if (!g || !bis || bis>31 || payload>COUNTER_MASK ||
        !opportunities || opportunities>3) return false;
    /* Reopening a live identity would permit duplicate delivery. */
    if (g->active && g->bis==bis && g->payload_counter==payload) return false;
    *g=(c3_bis_copy_gate_t){.payload_counter=payload,.bis=bis,
        .opportunities=opportunities,.active=true};
    return true;
}
c3_bis_copy_result_t c3_bis_copy_observe(c3_bis_copy_gate_t *g,
    uint8_t bis, uint64_t payload, uint8_t subevent, bool crc_valid)
{
    if (!g || !g->active || g->bis!=bis || g->payload_counter!=payload ||
        !subevent || subevent>g->opportunities) return C3_BIS_COPY_REJECTED;
    uint8_t bit=(uint8_t)(1u<<(subevent-1));
    if (g->seen & bit) return C3_BIS_COPY_REJECTED;
    g->seen|=bit;
    if (!crc_valid) return C3_BIS_COPY_INVALID;
    g->valid|=bit;
    if (g->delivered) return C3_BIS_COPY_DUPLICATE;
    g->delivered=true;
    return C3_BIS_COPY_DELIVER;
}
bool c3_bis_subevent_payload(uint64_t event, uint8_t bn,
    uint8_t nse, uint8_t irc, uint8_t pto, uint8_t subevent,
    uint64_t *payload, uint16_t *future)
{
    if (!payload || !future || event>COUNTER_MASK || bn<1 || bn>7 ||
        nse<1 || nse>31 || nse%bn || irc<1 || pto>15 ||
        subevent<1 || subevent>nse) return false;
    unsigned groups=nse/bn;
    if (irc>groups || (irc<groups && !pto)) return false;
    unsigned group=(subevent-1)/bn;
    unsigned ahead=group<irc?0:pto*(group-irc+1);
    uint64_t value=((event+ahead)*bn+(subevent-1)%bn)&COUNTER_MASK;
    *payload=value; *future=(uint16_t)ahead;
    return true;
}
