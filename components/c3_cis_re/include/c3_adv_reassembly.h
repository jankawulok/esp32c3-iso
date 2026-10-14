#ifndef C3_ADV_REASSEMBLY_H
#define C3_ADV_REASSEMBLY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define C3_ADV_REASSEMBLY_CAPACITY 512
#define C3_ADV_REASSEMBLY_TIMEOUT_US 500000u
/* Task-owned, one selected periodic sync. Zero initialize. Bind handle on
 * first report; reset object outside callbacks before selecting another sync.
 * sequence must increment for every callback, including locally dropped ones.
 * No heap. Complete view borrows buffer until next feed. */
typedef struct {
    uint8_t data[C3_ADV_REASSEMBLY_CAPACITY];
    uint64_t last_us;
    uint32_t sequence;
    uint16_t handle, length;
    bool bound, active, discard;
} c3_adv_reassembly_t;
typedef enum { C3_ADV_WAIT, C3_ADV_COMPLETE, C3_ADV_DROPPED } c3_adv_result_t;
/* status0 complete,1 more,2 truncated,255 RXfailed (public HCI).
 * On non-COMPLETE output pointers unchanged. */
c3_adv_result_t c3_adv_reassembly_feed(c3_adv_reassembly_t *state,
    uint16_t handle, uint32_t sequence, uint64_t now_us, uint8_t status,
    const uint8_t *data, size_t length, const uint8_t **out, size_t *out_length);
/* Task-owned acquisition adapter. Epoch identifies one sync lifetime; stale
 * queued reports cannot modify current assembly. Zero initialize/reset only
 * from the drain owner after excluding producers. Complete data is borrowed. */
typedef struct {
    c3_adv_reassembly_t assembly;
    uint32_t epoch;
} c3_adv_sync_assembly_t;
c3_adv_result_t c3_adv_sync_assembly_feed(c3_adv_sync_assembly_t *state,
    uint32_t current_epoch,uint32_t report_epoch,uint16_t handle,
    uint32_t sequence,uint64_t now_us,uint8_t status,
    const uint8_t *data,size_t length,const uint8_t **out,size_t *out_length);
#endif
