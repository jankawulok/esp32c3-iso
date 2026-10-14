#ifndef C3_BIG_CONTROL_H
#define C3_BIG_CONTROL_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "c3_biginfo.h"
/* Public unencrypted BIG_CHANNEL_MAP_IND payload, not a controller ABI.
 * Caller must first validate LLID=3, RFU, CRC and BIG identity. No MIC accepted.
 * Decode is transactional: output remains unchanged on rejection. */
typedef struct {
    uint8_t channel_map[5];
    uint16_t instant;
} c3_big_channel_map_ind_t;
typedef enum {
    C3_BIG_MAP_OK, C3_BIG_MAP_BAD_ARGUMENT, C3_BIG_MAP_UNSUPPORTED,
    C3_BIG_MAP_BAD_LENGTH, C3_BIG_MAP_INVALID, C3_BIG_MAP_INSTANT_PASSED
} c3_big_map_result_t;
c3_big_map_result_t c3_big_channel_map_decode(const uint8_t *payload,
    size_t length, uint16_t current_event, c3_big_channel_map_ind_t *out);
/* Core6.1 Vol6 PartB2.6.3.2: opcode1, Reason[1], Instant[2].
 * Caller validates the unencrypted BIG identity/header/CRC. Receiver stops
 * synchronization on receipt; instant is retained for diagnostics, not a task
 * alarm or a reason to continue RX until the broadcaster stops. */
typedef struct { uint8_t reason; uint16_t instant; } c3_big_terminate_ind_t;
bool c3_big_terminate_decode(const uint8_t *payload, size_t length,
    c3_big_terminate_ind_t *out);
/* Task-side classification of an already CRC-qualified, unencrypted control
 * opportunity. False means invalid arguments/header and leaves output unchanged.
 * A valid control header with rejected/unknown payload reports its map decode
 * result for diagnostics. No map publication, stop request, allocation or log. */
typedef enum { C3_BIG_CONTROL_MAP, C3_BIG_CONTROL_TERMINATE,
               C3_BIG_CONTROL_REJECTED } c3_big_control_kind_t;
typedef struct {
    c3_big_control_kind_t kind;
    uint8_t cssn;
    c3_big_map_result_t map_result;
    c3_big_channel_map_ind_t map;
    c3_big_terminate_ind_t termination;
} c3_big_control_packet_t;
bool c3_big_control_packet_decode(uint8_t header,const uint8_t *payload,
    size_t length,uint16_t current_event,c3_big_control_packet_t *out);
/* Logical receive plan only. No scheduler insertion or native backing. */
typedef struct {
    uint64_t start_hus;
    uint32_t offset_us, access_address, crc_init;
    uint16_t event_counter;
    uint8_t channel;
} c3_big_control_plan_t;
bool c3_big_control_plan(const c3_biginfo_t *info, uint64_t anchor_hus,
    uint16_t event_counter, c3_big_control_plan_t *out);
/* Single-owner component state, not shared directly with controller callbacks.
 * Caller applies before programming any job for the specified event. */
typedef struct {
    uint8_t active_map[5], cssn;
    c3_big_channel_map_ind_t next;
    bool pending;
} c3_big_map_state_t;
typedef enum {
    C3_BIG_MAP_STAGED, C3_BIG_MAP_DUPLICATE, C3_BIG_MAP_CONFLICT,
    C3_BIG_MAP_REJECTED
} c3_big_map_stage_result_t;
typedef enum {
    C3_BIG_MAP_UNCHANGED, C3_BIG_MAP_APPLIED, C3_BIG_MAP_MISSED
} c3_big_map_apply_result_t;
bool c3_big_map_init(c3_big_map_state_t *state, const uint8_t map[5]);
c3_big_map_stage_result_t c3_big_map_stage(c3_big_map_state_t *state,
    const uint8_t *payload, size_t length, uint8_t cssn, uint16_t current_event);
c3_big_map_apply_result_t c3_big_map_apply(c3_big_map_state_t *state,
    uint16_t event_counter);
/* Single normal-task owner applies a decoded CRC-qualified packet. Publication
 * callback owns the existing fixed map mailbox. No logging/allocation/radio
 * access in this helper; only acknowledge CSSN after confirmed publication.
 * Termination is latched once. Duplicate termination preserves first receipt. */
#include "c3_big_control_watch.h"
typedef enum { C3_BIG_CONTROL_APPLY_INVALID, C3_BIG_CONTROL_APPLY_REJECTED,
    C3_BIG_CONTROL_APPLY_MAP, C3_BIG_CONTROL_APPLY_MAP_FAILED,
    C3_BIG_CONTROL_APPLY_TERMINATE, C3_BIG_CONTROL_APPLY_DUPLICATE
} c3_big_control_apply_result_t;
c3_big_control_apply_result_t c3_big_control_apply(
    const c3_big_control_packet_t *,c3_big_control_watch_t *,bool *terminated,
    c3_big_terminate_ind_t *,
    bool (*publish_map)(const c3_big_channel_map_ind_t *,uint8_t,void *),void *);
#endif
