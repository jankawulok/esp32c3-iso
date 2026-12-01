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
