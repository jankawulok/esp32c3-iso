#pragma once
#include "c3_bis_plan.h"
#include "c3_rmt_sequencer.h"
#include <stdbool.h>
#include <stdint.h>

#define C3_RMT_REC_TAG_DEADLINE_BASE 0x1000u
#define C3_RMT_REC_DEFAULT_RX_DEADLINE_US 580u
#define C3_RMT_REC_COPY_DURATION_HUS 1750u
#define C3_RMT_REC_MIN_SLOT_DIST_HUS C3_RMT_REC_COPY_DURATION_HUS
#define C3_RMT_REC_MIN_HOP_US 500u

typedef enum {
    C3_RMT_REC_ACT_NONE = 0,
    C3_RMT_REC_ACT_ABORT_RX,
    C3_RMT_REC_ACT_REARM_NEXT,
    C3_RMT_REC_ACT_STOP_AND_DONE,
    C3_RMT_REC_ACT_SKIP_RF,
} c3_rmt_rec_action_t;

typedef struct {
    c3_rmt_seq_program_t rmt_prog;
    uint8_t channels[3];
    uint8_t copy_indices[3];
    uint8_t copy_count;
    uint32_t safety_timeout_us;
    bool valid;
} c3_rmt_copy_recovery_plan_t;

typedef struct {
    uint8_t active_idx;
    uint8_t last_em_idx;
    uint8_t retired_mask;
    bool active;
    bool recovered;
    bool finished;
    uint32_t started;
    uint32_t copy1_good;
    uint32_t copy2_recovered;
    uint32_t copy3_recovered;
    uint32_t all_missed;
    uint32_t deadlines_fired;
    uint32_t rearms_applied;
    uint32_t skips_after_win;
    uint32_t skips_late;
    uint32_t early_cancels;
} c3_rmt_copy_recovery_state_t;

bool c3_rmt_copy_recovery_build(const c3_bis_plan_t *plan,
                                uint8_t start_copy,
                                uint32_t initial_lead_us,
                                uint32_t rx_deadline_us,
                                c3_rmt_copy_recovery_plan_t *out);

void c3_rmt_rec_begin(c3_rmt_copy_recovery_state_t *st,
                      const c3_rmt_copy_recovery_plan_t *plan);

c3_rmt_rec_action_t c3_rmt_rec_on_hop(c3_rmt_copy_recovery_state_t *st,
                                      const c3_rmt_copy_recovery_plan_t *plan,
                                      uint16_t hop_tag);

c3_rmt_rec_action_t c3_rmt_rec_on_copy_eof(c3_rmt_copy_recovery_state_t *st,
                                           const c3_rmt_copy_recovery_plan_t *plan,
                                           bool packet_good);

c3_rmt_rec_action_t c3_rmt_rec_on_copy_retired(c3_rmt_copy_recovery_state_t *st,
                                               const c3_rmt_copy_recovery_plan_t *plan,
                                               uint8_t *out_next_idx,
                                               uint8_t *out_from_em_idx);

void c3_rmt_rec_note_em_armed(c3_rmt_copy_recovery_state_t *st, uint8_t em_idx);
void c3_rmt_rec_note_canceled(c3_rmt_copy_recovery_state_t *st, unsigned count);

c3_rmt_rec_action_t c3_rmt_rec_on_slot_start(c3_rmt_copy_recovery_state_t *st,
                                             const c3_rmt_copy_recovery_plan_t *plan,
                                             uint8_t copy_idx,
                                             bool lead_ok);

/* Interleaved 2-BIS (0x01) chronological slot recovery state machine:
 * slots are [B1c0, B2c0, B1c1, B2c1] (4-slot) or
 *           [B1c0, B2c0, B1c1, B2c1, B1c2, B2c2] (6-slot). */
#define C3_RMT_ILV_EM_STEPS 15u

static inline unsigned c3_rmt_ilv_em_index(uint8_t from_slot, uint8_t to_slot)
{
    return (unsigned)to_slot * (unsigned)(to_slot - 1u) / 2u + (unsigned)from_slot;
}

typedef struct {
    uint8_t slot_count;
    uint8_t slot_bis[6];
    uint8_t slot_copy[6];
    uint8_t last_slot[2];
    uint8_t active_slot;
    uint8_t em_slot;
    bool active;
    bool started[2];
    bool good[2];
    bool done[2];
    bool skipped_all[2];
} c3_rmt_ilv_state_t;

bool c3_rmt_ilv_init(c3_rmt_ilv_state_t *ilv,
                     const uint8_t slot_bis[6],
                     const uint8_t slot_copy[6],
                     uint8_t slot_count);

void c3_rmt_ilv_on_rf_start(c3_rmt_ilv_state_t *ilv,
                            c3_rmt_copy_recovery_state_t stats[2],
                            uint8_t slot);

bool c3_rmt_ilv_on_hop(const c3_rmt_ilv_state_t *ilv,
                       c3_rmt_copy_recovery_state_t stats[2],
                       uint16_t hop_tag);

bool c3_rmt_ilv_on_eof(c3_rmt_ilv_state_t *ilv,
                       c3_rmt_copy_recovery_state_t stats[2],
                       bool packet_good,
                       uint8_t *out_cancel_bis);

c3_rmt_rec_action_t c3_rmt_ilv_on_slot_start(c3_rmt_ilv_state_t *ilv,
                                             c3_rmt_copy_recovery_state_t stats[2],
                                             uint8_t slot,
                                             bool lead_ok,
                                             uint8_t *out_from_em_slot);

void c3_rmt_ilv_on_slot_cancel(c3_rmt_ilv_state_t *ilv,
                               c3_rmt_copy_recovery_state_t stats[2],
                               uint8_t slot);

void c3_rmt_ilv_note_em_armed(c3_rmt_ilv_state_t *ilv,
                              c3_rmt_copy_recovery_state_t stats[2],
                              uint8_t slot);
