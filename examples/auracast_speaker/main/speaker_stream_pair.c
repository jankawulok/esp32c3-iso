#include "speaker_stream_pair.h"

#include <string.h>

void speaker_stream_pair_reset(speaker_stream_pair_t *w,
                               uint8_t channels,
                               uint8_t single_bis,
                               uint16_t sdu_bytes)
{
    if (!w) {
        return;
    }
    memset(w, 0, sizeof(*w));
    w->channels = (channels == 1u) ? 1u : 2u;
    w->single_bis = (single_bis == 2u) ? 2u : 1u;
    w->sdu_bytes = (sdu_bytes <= SPEAKER_PAIR_MAX_BYTES) ? sdu_bytes : 0u;
}

static void deliver_slot_dual(speaker_stream_pair_t *w, speaker_stream_deliver_fn deliver)
{
    if (!w->active || !deliver) {
        return;
    }
    speaker_pair_slot_t *slot = &w->slots[w->next_counter % SPEAKER_PAIR_SLOTS];
    c3_bis_receiver_frame_t frames[2] = {0};
    const uint8_t mask = (slot->counter == w->next_counter) ? slot->mask : 0u;
    for (unsigned ch = 0u; ch < 2u; ++ch) {
        frames[ch].event_counter = (uint16_t)(w->next_counter & 0xFFFFu);
        if ((mask & (1u << ch)) && slot->length[ch] == w->sdu_bytes) {
            frames[ch].valid = true;
            frames[ch].payload = slot->data[ch];
            frames[ch].length = slot->length[ch];
        } else {
            frames[ch].valid = false;
            frames[ch].payload = NULL;
            frames[ch].length = 0u;
        }
    }
    w->last_delivered_counter = w->next_counter;
    deliver(frames, 2u);
    slot->mask = 0u;
    w->next_counter = (w->next_counter + 1u) & SPEAKER_PAIR_MASK;
}

static void deliver_single_plc(speaker_stream_pair_t *w, uint64_t counter, speaker_stream_deliver_fn deliver)
{
    c3_bis_receiver_frame_t frame = {
        .payload = NULL,
        .length = 0u,
        .event_counter = (uint16_t)(counter & 0xFFFFu),
        .valid = false,
    };
    w->last_delivered_counter = counter;
    deliver(&frame, 1u);
}

void speaker_stream_pair_offer(speaker_stream_pair_t *w,
                               uint8_t bis,
                               uint64_t counter,
                               const uint8_t *data,
                               uint16_t length,
                               int64_t now_us,
                               speaker_stream_can_deliver_fn can_deliver,
                               speaker_stream_deliver_fn deliver)
{
    if (!w || !w->sdu_bytes || !deliver || counter > SPEAKER_PAIR_MASK) {
        return;
    }
    if (length != 0u && (length != w->sdu_bytes || !data)) {
        return;
    }

    if (w->channels == 1u) {
        if (bis != w->single_bis) {
            return;
        }
        if (!w->active) {
            if (length == 0u) {
                return;
            }
            w->next_counter = counter;
            w->active = true;
        }
        uint64_t delta = (counter - w->next_counter) & SPEAKER_PAIR_MASK;
        if (delta >= (UINT64_C(1) << 38)) {
            return; /* Duplicate or stale counter. */
        }
        if (delta > SPEAKER_PAIR_MAX_PLC_GAP) {
            uint64_t skip = delta - SPEAKER_PAIR_MAX_PLC_GAP;
            w->next_counter = (w->next_counter + skip) & SPEAKER_PAIR_MASK;
            delta = SPEAKER_PAIR_MAX_PLC_GAP;
        }
        while (delta > 0u) {
            if (can_deliver && !can_deliver()) {
                return;
            }
            deliver_single_plc(w, w->next_counter, deliver);
            w->next_counter = (w->next_counter + 1u) & SPEAKER_PAIR_MASK;
            --delta;
        }
        if (can_deliver && !can_deliver()) {
            return;
        }
        if (length == w->sdu_bytes && data) {
            c3_bis_receiver_frame_t frame = {
                .payload = data,
                .length = length,
                .event_counter = (uint16_t)(counter & 0xFFFFu),
                .valid = true,
                .selected_subevent = w->single_bis,
            };
            w->last_delivered_counter = counter;
            deliver(&frame, 1u);
        } else {
            deliver_single_plc(w, counter, deliver);
        }
        w->next_counter = (counter + 1u) & SPEAKER_PAIR_MASK;
        return;
    }

    if (bis < 1u || bis > 2u || length != w->sdu_bytes || !data) {
        return;
    }
    if (!w->active) {
        w->next_counter = counter;
        w->active = true;
    }
    uint64_t delta = (counter - w->next_counter) & SPEAKER_PAIR_MASK;
    if (delta >= (UINT64_C(1) << 38)) {
        return;
    }
    if (delta >= SPEAKER_PAIR_SLOTS + SPEAKER_PAIR_MAX_PLC_GAP) {
        w->next_counter = (counter - (SPEAKER_PAIR_SLOTS - 1u)) & SPEAKER_PAIR_MASK;
        memset(w->slots, 0, sizeof(w->slots));
        delta = (counter - w->next_counter) & SPEAKER_PAIR_MASK;
    }
    while (delta >= SPEAKER_PAIR_SLOTS) {
        if (can_deliver && !can_deliver()) {
            return;
        }
        deliver_slot_dual(w, deliver);
        delta = (counter - w->next_counter) & SPEAKER_PAIR_MASK;
    }
    speaker_pair_slot_t *slot = &w->slots[counter % SPEAKER_PAIR_SLOTS];
    if (slot->mask == 0u || slot->counter != counter) {
        slot->counter = counter;
        slot->first_seen_us = now_us;
        slot->mask = 0u;
        slot->length[0] = 0u;
        slot->length[1] = 0u;
    }
    const unsigned ch = (unsigned)(bis - 1u);
    const uint8_t bit = (uint8_t)(1u << ch);
    if (!(slot->mask & bit)) {
        memcpy(slot->data[ch], data, length);
        slot->length[ch] = length;
        slot->mask |= bit;
    }
    speaker_stream_pair_flush(w, now_us, can_deliver, deliver);
}

void speaker_stream_pair_flush(speaker_stream_pair_t *w,
                               int64_t now_us,
                               speaker_stream_can_deliver_fn can_deliver,
                               speaker_stream_deliver_fn deliver)
{
    if (!w || w->channels != 2u || !w->active || !deliver) {
        return;
    }
    for (unsigned burst = 0u; burst < (SPEAKER_PAIR_SLOTS + 1u) && w->active; ++burst) {
        if (can_deliver && !can_deliver()) {
            break;
        }
        speaker_pair_slot_t *slot = &w->slots[w->next_counter % SPEAKER_PAIR_SLOTS];
        const bool same_counter = (slot->counter == w->next_counter);
        const bool both_ready = same_counter && (slot->mask == 3u);
        const int64_t deadline = (w->deadline_us > 0) ? w->deadline_us : SPEAKER_PAIR_DEADLINE_US;
        const bool timed_out = same_counter && (slot->mask != 0u) &&
            ((now_us - slot->first_seen_us) >= deadline);
        bool missing_skipped = false;
        if (!same_counter || slot->mask == 0u) {
            for (unsigned offset = 1u; offset < SPEAKER_PAIR_SLOTS; ++offset) {
                const uint64_t newer_ctr = (w->next_counter + offset) & SPEAKER_PAIR_MASK;
                const speaker_pair_slot_t *newer = &w->slots[newer_ctr % SPEAKER_PAIR_SLOTS];
                if (newer->counter == newer_ctr && newer->mask != 0u) {
                    missing_skipped = true;
                    break;
                }
            }
        }
        if (both_ready || timed_out || missing_skipped) {
            deliver_slot_dual(w, deliver);
        } else {
            break;
        }
    }
}
