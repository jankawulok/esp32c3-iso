#ifndef C3_BASE_H
#define C3_BASE_H
#include <stddef.h>
#include <stdint.h>
/* Component API, public BAP wire format; BASE only, excluding AD/UUID. */
typedef struct {
    uint32_t presentation_delay_us, sample_rate_hz, channel_allocation;
    uint16_t frame_bytes;
    uint8_t bis_index, total_bis, subgroup_index;
} c3_base_selection_t;
typedef enum { C3_BASE_OK, C3_BASE_BAD_ARGUMENT, C3_BASE_MALFORMED,
    C3_BASE_NOT_FOUND, C3_BASE_UNSUPPORTED } c3_base_result_t;
/* expected_bis=BIGInfo.Num_BIS, 1..31. Output untouched on failure.
 * Task-only: supports mono LC3 10ms, one block/SDU, 16k/40, 24k/60, or 48k/100,120,155. */
c3_base_result_t c3_base_select(const uint8_t *data, size_t length,
    uint8_t wanted_bis, uint8_t expected_bis, c3_base_selection_t *out);
/* Locate BASE in complete AdvData (Service Data 0x16, UUID 0x1851).
 * Returned view borrows input. No HCI fragment reassembly. */
c3_base_result_t c3_base_find_ad(const uint8_t *data, size_t length,
    const uint8_t **base, size_t *base_length);
/* Complete extended AdvData: UUID0x1852 and little-endian24bit Broadcast_ID.
 * Additional service data permitted by BAP. Output unchanged on failure.
 * Identification only; no advertiser selection or fragment reassembly. */
c3_base_result_t c3_broadcast_find_ad(const uint8_t *data, size_t length,
    uint32_t *broadcast_id);
/* Stereo selection is codec topology only; does not enable radio reception.
 * Select one subgroup explicitly; FL/FR are Audio Location bits0/1.
 * channel[0]=L, channel[1]=R. Same BIS means two frames per SDU,
 * ordered L then R; distinct BISes each carry one frame. */
typedef struct {
    c3_base_selection_t channel[2];
    uint16_t sdu_bytes[2], frame_offset[2];
} c3_base_stereo_t;
c3_base_result_t c3_base_select_stereo(const uint8_t *data, size_t length,
    uint8_t subgroup, uint8_t expected_bis, c3_base_stereo_t *out);
/* Borrow two encoded channel views from one complete stereo SDU.
 * Refuses split-BIS layouts; pairing two BISes requires timing-aware queues.
 * Output pointers unchanged on failure. No decoding/ISOAL or radio access. */
c3_base_result_t c3_base_stereo_split(const c3_base_stereo_t *selection,
    uint8_t bis_index, const uint8_t *sdu, size_t length,
    const uint8_t **left, const uint8_t **right);
#endif

/* Restricted live receiver: BIS1 mono from a one/two-BIS BIG, or FL/FR packed in a one-BIS BIG.
 * Simultaneous separate-BIS stereo remains unsupported by this entry point. */
c3_base_result_t c3_base_select_receiver(const uint8_t *data,size_t length,
    uint8_t expected_bis,c3_base_selection_t *out);
