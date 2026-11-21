#include "c3_bis_sdu_queue.h"
#include <string.h>
#define INTERVAL_HUS 20000u
static uint64_t elapsed(uint64_t now, uint64_t then)
{
    return (now + C3_BIS_SDU_CLOCK_WRAP - then) % C3_BIS_SDU_CLOCK_WRAP;
}
bool c3_bis_sdu_queue_init(c3_bis_sdu_queue_t *q, uint32_t delay_us)
{
    if (!q || !delay_us || delay_us > 30000u) return false;
    memset(q, 0, sizeof(*q));
    q->delay_hus = 2u * delay_us;
    return true;
}
c3_bis_sdu_offer_t c3_bis_sdu_queue_offer(c3_bis_sdu_queue_t *q,
    uint16_t counter, uint64_t anchor, uint64_t now, uint8_t subevent,
    const uint8_t *payload, uint8_t length)
{
    if (!q || !q->delay_hus || !payload || !length || length > C3_BIS_SDU_BYTES ||
        subevent > 2u || anchor >= C3_BIS_SDU_CLOCK_WRAP || now >= C3_BIS_SDU_CLOCK_WRAP)
        return C3_BIS_SDU_REJECTED;
    uint16_t delta = q->active ? (uint16_t)(counter - q->next) : 0;
    if (delta >= 0x8000u) return C3_BIS_SDU_STALE;
    if (delta >= C3_BIS_SDU_SLOTS) {
        c3_bis_sdu_window_receipt_t receipt = {
            .offered=counter,.cursor=q->next,.copy=subevent,
            .anchor_hus=anchor,.cursor_hus=q->anchor_hus,.now_hus=now,
        };
        if (!q->window_rejected) q->first_window_reject=receipt;
        if (!q->window_rejected ||
            delta > (uint16_t)(q->worst_window_reject.offered-q->worst_window_reject.cursor))
            q->worst_window_reject=receipt;
        ++q->window_rejected;
        return C3_BIS_SDU_REJECTED;
    }
    uint64_t age = elapsed(now, anchor);
    bool late=age < C3_BIS_SDU_CLOCK_WRAP/2 && age >= q->delay_hus;
    if (q->active) {
        uint64_t predicted = (q->anchor_hus + delta * INTERVAL_HUS) % C3_BIS_SDU_CLOCK_WRAP;
        uint64_t phase = elapsed(anchor, predicted);
        if (phase > 800u && phase < C3_BIS_SDU_CLOCK_WRAP-800u) {
            ++q->phase_rejected;
            return C3_BIS_SDU_REJECTED;
        }
    }
    c3_bis_sdu_slot_t *slot = &q->slots[counter % C3_BIS_SDU_SLOTS];
    if (slot->valid) {
        if (slot->counter!=counter) {
            ++q->slot_rejected;
            return C3_BIS_SDU_REJECTED;
        }
        /* Existing usable copy remains queued; this late repeat cannot cause
         * a missed SDU. Keep it distinct from a late first arrival. */
        return late ? C3_BIS_SDU_LATE_DUPLICATE : C3_BIS_SDU_DUPLICATE;
    }
    if (late) return C3_BIS_SDU_LATE;
    if (!q->active) { q->active = true; q->next = counter; }
    /* Follow the captured corrected reference, including while filling a
     * future slot. No newer global controller timestamp is substituted. */
    q->anchor_hus = (anchor + C3_BIS_SDU_CLOCK_WRAP - delta * INTERVAL_HUS) % C3_BIS_SDU_CLOCK_WRAP;
    *slot = (c3_bis_sdu_slot_t){.counter=counter,.length=length,.subevent=subevent,.valid=true};
    memcpy(slot->payload, payload, length);
    return C3_BIS_SDU_ACCEPTED;
}
bool c3_bis_sdu_queue_poll(c3_bis_sdu_queue_t *q, uint64_t now,
                          c3_bis_sdu_slot_t *out, uint64_t *reference)
{
    if (!q || !out || !reference || !q->active || now >= C3_BIS_SDU_CLOCK_WRAP) return false;
    uint64_t age = elapsed(now, q->anchor_hus);
    if (age >= C3_BIS_SDU_CLOCK_WRAP/2 || age < q->delay_hus) return false;
    c3_bis_sdu_slot_t *slot = &q->slots[q->next % C3_BIS_SDU_SLOTS];
    *out = (c3_bis_sdu_slot_t){.counter=q->next};
    if (slot->valid && slot->counter == q->next) *out = *slot;
    slot->valid = false;
    *reference = q->anchor_hus;
    ++q->next;
    q->anchor_hus = (q->anchor_hus + INTERVAL_HUS) % C3_BIS_SDU_CLOCK_WRAP;
    return true;
}
