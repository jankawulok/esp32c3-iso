#include "c3_rmt_copy_recovery.h"

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#endif

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

bool IRAM_ATTR c3_rmt_copy_recovery_build(const c3_bis_plan_t *plan,
                                          uint8_t start_copy,
                                          uint32_t initial_lead_us,
                                          uint32_t rx_deadline_us,
                                          c3_rmt_copy_recovery_plan_t *out)
{
    if (!plan || !out || plan->count < 1u || plan->count > C3_BIS_PLAN_SUBEVENTS ||
        start_copy >= plan->count || rx_deadline_us < 200u) {
        return false;
    }

    uint8_t copy_count = (uint8_t)(plan->count - start_copy);
    if (copy_count < 1u || copy_count > 3u) {
        return false;
    }

    uint32_t off_us[3] = {0u, 0u, 0u};
    c3_rmt_seq_hop_t hops[3];
    for (unsigned i = 0u; i < 3u; ++i) {
        hops[i] = (c3_rmt_seq_hop_t){0};
    }

    uint64_t base_hus = plan->start_hus[start_copy];
    for (uint8_t k = 0u; k < copy_count; ++k) {
        uint8_t src = (uint8_t)(start_copy + k);
        uint64_t off_hus = (plan->start_hus[src] + C3_BT_CLOCK_WRAP_HUS - base_hus) %
                           C3_BT_CLOCK_WRAP_HUS;
        if (off_hus >= C3_BT_CLOCK_WRAP_HUS / 2u) {
            return false;
        }
        off_us[k] = (uint32_t)((off_hus + 1u) / 2u);
        uint32_t d_us = (k == 0u) ? (initial_lead_us + rx_deadline_us)
                                  : (off_us[k] - off_us[k - 1u]);
        if ((k == 0u && (d_us < C3_RMT_SEQ_MIN_DELAY_US || d_us > C3_RMT_SEQ_MAX_DELAY_US)) ||
            (k > 0u && (d_us < C3_RMT_REC_MIN_HOP_US || d_us > C3_RMT_SEQ_MAX_DELAY_US))) {
            return false;
        }
        hops[k] = (c3_rmt_seq_hop_t){
            .delay_us = d_us,
            .tag = (uint16_t)(C3_RMT_REC_TAG_DEADLINE_BASE | k),
            .bis = plan->bis_index,
            .copy = src,
            .channel = plan->channel[src],
        };
    }

    c3_rmt_copy_recovery_plan_t tmp;
    uint8_t *dst = (uint8_t *)&tmp;
    for (size_t i = 0u; i < sizeof(tmp); ++i) {
        dst[i] = 0u;
    }

    if (!c3_rmt_seq_build_program(hops, copy_count, 1u, &tmp.rmt_prog)) {
        return false;
    }

    for (uint8_t k = 0u; k < copy_count; ++k) {
        uint8_t src = (uint8_t)(start_copy + k);
        tmp.channels[k] = plan->channel[src];
        tmp.copy_indices[k] = src;
    }
    tmp.copy_count = copy_count;
    tmp.safety_timeout_us = initial_lead_us + off_us[copy_count - 1u] + rx_deadline_us + 400u;
    tmp.valid = true;
    *out = tmp;
    return true;
}

void IRAM_ATTR c3_rmt_rec_begin(c3_rmt_copy_recovery_state_t *st,
                                const c3_rmt_copy_recovery_plan_t *plan)
{
    if (!st || !plan || !plan->valid) {
        return;
    }
    st->active_idx = 0u;
    st->last_em_idx = 0u;
    st->retired_mask = 0u;
    st->active = true;
    st->recovered = false;
    st->finished = false;
    ++st->started;
}

c3_rmt_rec_action_t IRAM_ATTR c3_rmt_rec_on_hop(c3_rmt_copy_recovery_state_t *st,
                                                const c3_rmt_copy_recovery_plan_t *plan,
                                                uint16_t hop_tag)
{
    if (!st || !plan || !plan->valid || !st->active || st->finished || st->recovered) {
        return C3_RMT_REC_ACT_NONE;
    }
    if (hop_tag == (uint16_t)(C3_RMT_REC_TAG_DEADLINE_BASE | st->active_idx) &&
        !(st->retired_mask & (1u << st->active_idx))) {
        ++st->deadlines_fired;
        return C3_RMT_REC_ACT_ABORT_RX;
    }
    return C3_RMT_REC_ACT_NONE;
}

c3_rmt_rec_action_t IRAM_ATTR c3_rmt_rec_on_copy_eof(c3_rmt_copy_recovery_state_t *st,
                                                     const c3_rmt_copy_recovery_plan_t *plan,
                                                     bool packet_good)
{
    if (!st || !plan || !plan->valid || !st->active) {
        return C3_RMT_REC_ACT_NONE;
    }
    if (packet_good) {
        st->recovered = true;
        st->finished = true;
        ++st->early_cancels;
        if (st->active_idx == 0u) {
            ++st->copy1_good;
        } else if (st->active_idx == 1u) {
            ++st->copy2_recovered;
        } else {
            ++st->copy3_recovered;
        }
        return C3_RMT_REC_ACT_STOP_AND_DONE;
    }
    if ((unsigned)st->active_idx + 1u >= plan->copy_count) {
        st->finished = true;
        ++st->all_missed;
        return C3_RMT_REC_ACT_STOP_AND_DONE;
    }
    return C3_RMT_REC_ACT_NONE;
}

c3_rmt_rec_action_t IRAM_ATTR c3_rmt_rec_on_copy_retired(c3_rmt_copy_recovery_state_t *st,
                                                         const c3_rmt_copy_recovery_plan_t *plan,
                                                         uint8_t *out_next_idx,
                                                         uint8_t *out_from_em_idx)
{
    if (!st || !plan || !plan->valid || !st->active) {
        return C3_RMT_REC_ACT_NONE;
    }
    st->retired_mask |= (uint8_t)(1u << st->active_idx);
    if (st->finished) {
        st->active = false;
        return C3_RMT_REC_ACT_STOP_AND_DONE;
    }
    uint8_t next = (uint8_t)(st->active_idx + 1u);
    if (next >= plan->copy_count) {
        st->finished = true;
        st->active = false;
        return C3_RMT_REC_ACT_STOP_AND_DONE;
    }
    if (out_next_idx) {
        *out_next_idx = next;
    }
    if (out_from_em_idx) {
        *out_from_em_idx = st->last_em_idx;
    }
    st->active_idx = next;
    ++st->rearms_applied;
    return C3_RMT_REC_ACT_REARM_NEXT;
}

void IRAM_ATTR c3_rmt_rec_note_em_armed(c3_rmt_copy_recovery_state_t *st, uint8_t em_idx)
{
    if (st) {
        st->last_em_idx = em_idx;
    }
}

void IRAM_ATTR c3_rmt_rec_note_canceled(c3_rmt_copy_recovery_state_t *st, unsigned count)
{
    if (st) {
        st->skips_after_win += count;
    }
}

c3_rmt_rec_action_t IRAM_ATTR c3_rmt_rec_on_slot_start(c3_rmt_copy_recovery_state_t *st,
                                                       const c3_rmt_copy_recovery_plan_t *plan,
                                                       uint8_t copy_idx,
                                                       bool lead_ok)
{
    if (!st || !plan || !plan->valid || copy_idx == 0u || copy_idx >= plan->copy_count) {
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (st->recovered || st->finished || !st->active) {
        ++st->skips_after_win;
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (!lead_ok) {
        ++st->skips_late;
        st->retired_mask |= (uint8_t)(1u << copy_idx);
        if ((unsigned)copy_idx + 1u >= plan->copy_count) {
            st->finished = true;
            st->active = false;
            ++st->all_missed;
        } else {
            st->active_idx = (uint8_t)(copy_idx + 1u);
        }
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (copy_idx == st->active_idx && (st->retired_mask & (uint8_t)(1u << (copy_idx - 1u)))) {
        return C3_RMT_REC_ACT_NONE;
    }
    return C3_RMT_REC_ACT_SKIP_RF;
}

bool IRAM_ATTR c3_rmt_ilv_init(c3_rmt_ilv_state_t *ilv,
                               const uint8_t slot_bis[6],
                               const uint8_t slot_copy[6],
                               uint8_t slot_count)
{
    if (!ilv || !slot_bis || !slot_copy ||
        (slot_count != 3u && slot_count != 4u && slot_count != 6u)) {
        return false;
    }
    bool seen[2] = {false, false};
    uint8_t last_slot[2] = {0u, 0u};
    int8_t prev_copy[2] = {-1, -1};
    for (uint8_t s = 0u; s < slot_count; ++s) {
        uint8_t bi = slot_bis[s];
        uint8_t ci = slot_copy[s];
        if (bi >= 2u || ci >= 3u || (int8_t)ci <= prev_copy[bi]) {
            return false;
        }
        prev_copy[bi] = (int8_t)ci;
        seen[bi] = true;
        last_slot[bi] = s;
    }
    if (!seen[0] || !seen[1]) {
        return false;
    }
    /* For 4-slot and 6-slot batches, preserve strict alternating interleaved order
     * (sequential 4/6-slot [B1c0,B1c1,B1c2,B2...] uses the dedicated recovery engine). */
    if (slot_count == 4u || slot_count == 6u) {
        for (uint8_t s = 0u; s < slot_count; ++s) {
            if (slot_bis[s] != (uint8_t)(s & 1u) || slot_copy[s] != (uint8_t)(s >> 1)) {
                return false;
            }
        }
    }
    *ilv = (c3_rmt_ilv_state_t){
        .slot_count = slot_count,
        .last_slot = {last_slot[0], last_slot[1]},
        .active_slot = 0u,
        .em_slot = 0u,
        .active = true,
    };
    for (uint8_t s = 0u; s < slot_count; ++s) {
        ilv->slot_bis[s] = slot_bis[s];
        ilv->slot_copy[s] = slot_copy[s];
    }
    return true;
}

void IRAM_ATTR c3_rmt_ilv_on_rf_start(c3_rmt_ilv_state_t *ilv,
                                      c3_rmt_copy_recovery_state_t stats[2],
                                      uint8_t slot)
{
    if (!ilv || !ilv->active || slot >= ilv->slot_count) {
        return;
    }
    ilv->active_slot = slot;
    uint8_t bi = ilv->slot_bis[slot];
    if (bi < 2u && !ilv->started[bi]) {
        ilv->started[bi] = true;
        if (stats) {
            ++stats[bi].started;
        }
    }
}

bool IRAM_ATTR c3_rmt_ilv_on_hop(const c3_rmt_ilv_state_t *ilv,
                                 c3_rmt_copy_recovery_state_t stats[2],
                                 uint16_t hop_tag)
{
    if (!ilv || !ilv->active || ilv->active_slot >= ilv->slot_count) {
        return false;
    }
    if (hop_tag == (uint16_t)(C3_RMT_REC_TAG_DEADLINE_BASE | ilv->active_slot)) {
        uint8_t bi = ilv->slot_bis[ilv->active_slot];
        if (stats && bi < 2u) {
            ++stats[bi].deadlines_fired;
        }
        return true;
    }
    return false;
}

bool IRAM_ATTR c3_rmt_ilv_on_eof(c3_rmt_ilv_state_t *ilv,
                                 c3_rmt_copy_recovery_state_t stats[2],
                                 bool packet_good,
                                 uint8_t *out_cancel_bis)
{
    if (!ilv || !ilv->active || ilv->active_slot >= ilv->slot_count) {
        return false;
    }
    uint8_t s = ilv->active_slot;
    uint8_t bi = ilv->slot_bis[s];
    uint8_t ci = ilv->slot_copy[s];
    if (bi >= 2u) {
        return false;
    }
    if (packet_good) {
        bool has_more = (s < ilv->last_slot[bi]);
        ilv->good[bi] = true;
        ilv->done[bi] = true;
        if (stats) {
            if (has_more) {
                ++stats[bi].early_cancels;
            }
            if (ci == 0u) {
                ++stats[bi].copy1_good;
            } else if (ci == 1u) {
                ++stats[bi].copy2_recovered;
            } else {
                ++stats[bi].copy3_recovered;
            }
        }
        if (has_more && out_cancel_bis) {
            *out_cancel_bis = bi;
        }
        return has_more;
    }
    if (s == ilv->last_slot[bi]) {
        ilv->done[bi] = true;
        if (stats) {
            ++stats[bi].all_missed;
        }
    }
    return false;
}

c3_rmt_rec_action_t IRAM_ATTR c3_rmt_ilv_on_slot_start(c3_rmt_ilv_state_t *ilv,
                                                       c3_rmt_copy_recovery_state_t stats[2],
                                                       uint8_t slot,
                                                       bool lead_ok,
                                                       uint8_t *out_from_em_slot)
{
    if (!ilv || !ilv->active || slot >= ilv->slot_count) {
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    uint8_t bi = ilv->slot_bis[slot];
    if (bi >= 2u) {
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (ilv->done[bi]) {
        if (stats) {
            ++stats[bi].skips_after_win;
        }
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (!lead_ok) {
        if (stats) {
            ++stats[bi].skips_late;
        }
        if (slot == ilv->last_slot[bi]) {
            ilv->done[bi] = true;
            if (!ilv->good[bi] && stats) {
                ++stats[bi].all_missed;
            }
            if (!ilv->started[bi]) {
                ilv->skipped_all[bi] = true;
            }
        }
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (slot == 0u) {
        return C3_RMT_REC_ACT_NONE;
    }
    if (ilv->em_slot >= slot) {
        return C3_RMT_REC_ACT_SKIP_RF;
    }
    if (out_from_em_slot) {
        *out_from_em_slot = ilv->em_slot;
    }
    return C3_RMT_REC_ACT_REARM_NEXT;
}

void IRAM_ATTR c3_rmt_ilv_on_slot_cancel(c3_rmt_ilv_state_t *ilv,
                                         c3_rmt_copy_recovery_state_t stats[2],
                                         uint8_t slot)
{
    if (!ilv || !ilv->active || slot >= ilv->slot_count) {
        return;
    }
    uint8_t bi = ilv->slot_bis[slot];
    if (bi >= 2u || ilv->done[bi]) {
        return;
    }
    if (stats) {
        ++stats[bi].skips_late;
    }
    if (slot == ilv->last_slot[bi]) {
        ilv->done[bi] = true;
        if (!ilv->good[bi] && stats) {
            ++stats[bi].all_missed;
        }
        if (!ilv->started[bi]) {
            ilv->skipped_all[bi] = true;
        }
    }
}

void IRAM_ATTR c3_rmt_ilv_note_em_armed(c3_rmt_ilv_state_t *ilv,
                                        c3_rmt_copy_recovery_state_t stats[2],
                                        uint8_t slot)
{
    if (!ilv || slot >= ilv->slot_count) {
        return;
    }
    ilv->em_slot = slot;
    uint8_t bi = ilv->slot_bis[slot];
    if (stats && bi < 2u && ilv->slot_copy[slot] > 0u) {
        ++stats[bi].rearms_applied;
    }
}
