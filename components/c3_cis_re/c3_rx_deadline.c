#include "c3_rx_deadline.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define DEADLINE_IRAM IRAM_ATTR
#else
#define DEADLINE_IRAM
#endif
bool DEADLINE_IRAM c3_rx_deadline_delay_us(uint32_t now_coarse, uint32_t now_fine,
                                         uint32_t anchor_coarse, uint32_t anchor_fine,
                                         uint32_t budget_us, uint32_t *delay_us)
{
    if (!delay_us || now_coarse > 0x0fffffffu || anchor_coarse > 0x0fffffffu ||
        now_fine >= 625u || anchor_fine >= 625u || !budget_us || budget_us > 8000u)
        return false;
    uint32_t delta = (anchor_coarse - now_coarse) & 0x0fffffffu;
    /* Reject far-away anchors before multiplication. The supported horizon
     * is10ms; negative delta up to26ticks covers the largest8ms budget. */
    int32_t ticks;
    if (delta <= 32u) ticks = (int32_t)delta;
    else if (delta >= 0x0fffffe6u) ticks = (int32_t)delta - 0x10000000;
    else return false;
    int32_t remaining = ticks * 625 + (int32_t)anchor_fine - (int32_t)now_fine +
                        (int32_t)(budget_us * 2u);
    if (remaining <= 0 || remaining > 20000) return false;
    *delay_us = ((uint32_t)remaining + 1u) / 2u;
    return true;
}
