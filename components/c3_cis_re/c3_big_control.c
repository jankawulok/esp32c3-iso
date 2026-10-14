#include "c3_big_control.h"
#include "c3_bis_pdu.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define C3_MAP_IRAM IRAM_ATTR
#else
#define C3_MAP_IRAM
#endif
#include "c3_bis_channel.h"
#include "c3_bis_plan.h"
static bool map_valid(const uint8_t *map)
{
    if (!map || (map[4] & 0xe0u)) return false;
    unsigned used = 0;
    for (unsigned i = 0; i < 5; ++i)
        for (unsigned bit = 0; bit < 8; ++bit) used += (map[i] >> bit) & 1u;
    return used >= 2;
}
/* Core 6.1 Vol 6 Part B 2.6.3.1 Figure 2.84: opcode, ChM[5], Instant[2].
 * Integer octets follow public Link Layer little-endian convention.
 * Part B 5.5.2: modular distance >=32767 is a passed instant.
 * Do not enforce the transmitter's six-event lead time at reception: a receiver
 * may first hear a retransmission immediately before the instant. */
c3_big_map_result_t c3_big_channel_map_decode(const uint8_t *p,
    size_t n, uint16_t current, c3_big_channel_map_ind_t *out)
{
    if (!p || !out) return C3_BIG_MAP_BAD_ARGUMENT;
    if (!n) return C3_BIG_MAP_BAD_LENGTH;
    if (p[0] != 0) return C3_BIG_MAP_UNSUPPORTED;
    if (n != 8) return C3_BIG_MAP_BAD_LENGTH;
    if (!map_valid(p + 1)) return C3_BIG_MAP_INVALID;
    uint16_t instant = (uint16_t)p[6] | ((uint16_t)p[7] << 8);
    if ((uint16_t)(instant - current) >= 32767u)
        return C3_BIG_MAP_INSTANT_PASSED;
    c3_big_channel_map_ind_t next;
    memcpy(next.channel_map, p + 1, 5);
    next.instant = instant;
    *out = next;
    return C3_BIG_MAP_OK;
}

bool c3_big_terminate_decode(const uint8_t *p, size_t n,
    c3_big_terminate_ind_t *out)
{
    if (!p || !out || n != 4u || p[0] != 1u || p[1] == 0u) return false;
    c3_big_terminate_ind_t next = {0};
    next.reason = p[1];
    next.instant = (uint16_t)p[2] | ((uint16_t)p[3] << 8);
    *out = next;
    return true;
}

bool c3_big_control_plan(const c3_biginfo_t *info, uint64_t anchor,
    uint16_t counter, c3_big_control_plan_t *out)
{
    if (!info || !out || anchor >= C3_BT_CLOCK_WRAP_HUS || !info->num_bis ||
        info->num_bis > 31 || !info->nse || !info->sub_interval_us ||
        !info->bis_spacing_us || info->iso_interval < 4 || info->iso_interval > 3200)
        return false;
    /* Core Part B 4.4.6.4/7. Arrangement is encoded by spacing relations,
     * not by a private controller flag. All arithmetic widened first. */
    uint64_t sequential = (uint64_t)info->nse * info->sub_interval_us;
    uint64_t interleaved = (uint64_t)info->num_bis * info->bis_spacing_us;
    uint64_t offset;
    if (info->bis_spacing_us >= sequential) offset = interleaved;
    else if (info->sub_interval_us >= interleaved) offset = sequential;
    else return false;
    /* Remaining packet duration must additionally fit before the next anchor.
     * Caller qualifies its receive-window occupancy; this is just an anchor. */
    if (offset >= (uint64_t)info->iso_interval * 1250u) return false;
    c3_big_control_plan_t next = {0};
    next.offset_us = (uint32_t)offset;
    next.event_counter = counter;
    next.start_hus = (anchor + 2u * offset) % C3_BT_CLOCK_WRAP_HUS;
    if (!c3_biginfo_radio_parameters(info->seed_access_address,
            info->base_crc_init, 0, &next.access_address, &next.crc_init)) return false;
    c3_bis_channel_t channels;
    /* Control uses the event channel, not another BIS subevent-channel step.
     * Core Part B 4.5.8.3.1/2. */
    if (!c3_bis_channel_event(&channels, info->channel_map, next.access_address,
            counter, &next.channel)) return false;
    *out = next;
    return true;
}

bool c3_big_map_init(c3_big_map_state_t *state, const uint8_t map[5])
{
    if (!state || !map_valid(map)) return false;
    c3_big_map_state_t next = {0};
    memcpy(next.active_map, map, 5);
    *state = next;
    return true;
}

c3_big_map_stage_result_t c3_big_map_stage(c3_big_map_state_t *state,
    const uint8_t *payload, size_t length, uint8_t cssn, uint16_t current)
{
    c3_big_channel_map_ind_t next;
    if (!state || cssn > 7 || !map_valid(state->active_map) ||
        c3_big_channel_map_decode(payload, length, current, &next) != C3_BIG_MAP_OK)
        return C3_BIG_MAP_REJECTED;
    if (state->pending) {
        if (cssn == state->cssn && next.instant == state->next.instant &&
            !memcmp(next.channel_map, state->next.channel_map, 5))
            return C3_BIG_MAP_DUPLICATE;
        return C3_BIG_MAP_CONFLICT;
    }
    state->next = next;
    state->cssn = cssn;
    state->pending = true;
    return C3_BIG_MAP_STAGED;
}

c3_big_map_apply_result_t C3_MAP_IRAM c3_big_map_apply(c3_big_map_state_t *state,
    uint16_t counter)
{
    if (!state || !state->pending) return C3_BIG_MAP_UNCHANGED;
    uint16_t remaining = (uint16_t)(state->next.instant - counter);
    if (remaining >= 32767u) return C3_BIG_MAP_MISSED;
    if (remaining) return C3_BIG_MAP_UNCHANGED;
    for (unsigned i=0; i<5u; ++i) state->active_map[i]=state->next.channel_map[i];
    state->pending = false;
    return C3_BIG_MAP_APPLIED;
}

bool c3_big_control_packet_decode(uint8_t raw,const uint8_t *payload,
    size_t length,uint16_t current,c3_big_control_packet_t *out)
{
    if (!payload || !out || length>255u) return false;
    c3_bis_header_t header;
    c3_bis_header_decode((uint16_t)raw | ((uint16_t)length<<8),&header);
    if (header.llid!=3u || header.rfu || header.cstf) return false;
    c3_big_control_packet_t value={.cssn=header.cssn,
        .kind=C3_BIG_CONTROL_REJECTED,.map_result=C3_BIG_MAP_UNSUPPORTED};
    if (c3_big_terminate_decode(payload,length,&value.termination))
        value.kind=C3_BIG_CONTROL_TERMINATE;
    else {
        value.map_result=c3_big_channel_map_decode(payload,length,current,&value.map);
        if(value.map_result==C3_BIG_MAP_OK) value.kind=C3_BIG_CONTROL_MAP;
    }
    *out=value;
    return true;
}

c3_big_control_apply_result_t c3_big_control_apply(
    const c3_big_control_packet_t *packet,c3_big_control_watch_t *watch,
    bool *terminated,c3_big_terminate_ind_t *termination,
    bool (*publish_map)(const c3_big_channel_map_ind_t *,uint8_t,void *),void *context)
{
    if(!packet || !watch || !terminated || !termination || packet->cssn>7u)
        return C3_BIG_CONTROL_APPLY_INVALID;
    if(packet->kind==C3_BIG_CONTROL_TERMINATE) {
        if(*terminated) return C3_BIG_CONTROL_APPLY_DUPLICATE;
        *termination=packet->termination;
        *terminated=true;
        c3_big_control_watch_accepted(watch,packet->cssn);
        return C3_BIG_CONTROL_APPLY_TERMINATE;
    }
    if(packet->kind==C3_BIG_CONTROL_REJECTED) return C3_BIG_CONTROL_APPLY_REJECTED;
    if(packet->kind!=C3_BIG_CONTROL_MAP || packet->map_result!=C3_BIG_MAP_OK || !publish_map)
        return C3_BIG_CONTROL_APPLY_INVALID;
    if(!publish_map(&packet->map,packet->cssn,context)) return C3_BIG_CONTROL_APPLY_MAP_FAILED;
    c3_big_control_watch_accepted(watch,packet->cssn);
    return C3_BIG_CONTROL_APPLY_MAP;
}
