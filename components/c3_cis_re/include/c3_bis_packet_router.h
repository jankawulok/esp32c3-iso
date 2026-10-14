#pragma once
#include "c3_big_control.h"
/* One normal-task owner; input comes from CRC-qualified, scheduled job records.
 * Slot/BIS/copy identity is metadata, never inferred from packet arrival order.
 * This router does not enqueue payloads, allocate, log, or touch radio registers. */
typedef struct {
    uint16_t counter,length;
    uint8_t header,slot,bis_index,copy_index;
    const uint8_t *payload;
} c3_bis_packet_t;
typedef enum {
    C3_BIS_PACKET_REJECTED, C3_BIS_PACKET_AUDIO, C3_BIS_PACKET_CONTROL,
    C3_BIS_PACKET_BLOCKED, C3_BIS_PACKET_FILTERED
} c3_bis_packet_kind_t;
typedef struct {
    c3_bis_packet_kind_t kind;
    bool control_decoded;
    c3_big_control_packet_t control;
    c3_big_control_apply_result_t applied;
} c3_bis_packet_result_t;
typedef struct {
    c3_big_control_watch_t watch;
    bool terminated,ready;
    c3_big_terminate_ind_t termination;
    uint16_t frame_bytes;
    uint8_t first_bis,channels,control_slot;
    bool (*publish_map)(const c3_big_channel_map_ind_t *,uint8_t,void *);
    /* Optional task-side diagnostic map filter; false simulates control loss.
     * Termination always bypasses this filter. NULL admits decoded maps. */
    bool (*admit_map)(const c3_big_control_packet_t *,void *);
    void *context;
} c3_bis_packet_router_t;
bool c3_bis_packet_router_init(c3_bis_packet_router_t *,uint8_t first_bis,
    uint8_t channels,uint16_t frame_bytes,uint8_t control_slot,
    bool (*publish_map)(const c3_big_channel_map_ind_t *,uint8_t,void *),
    bool (*admit_map)(const c3_big_control_packet_t *,void *),void *context);
c3_bis_packet_kind_t c3_bis_packet_route(c3_bis_packet_router_t *,
    const c3_bis_packet_t *,c3_bis_packet_result_t *);
