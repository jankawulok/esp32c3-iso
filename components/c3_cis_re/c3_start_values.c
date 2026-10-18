#include "c3_start_values.h"
#include "c3_rx_owner.h"
#include "esp_attr.h"
#include <stddef.h>
#if C3_CIS_RE_RX_PINNED_HELPERS
extern uintptr_t *r_modules_funcs_p;
extern uint8_t rwip_rf[];
#endif
bool IRAM_ATTR c3_start_values_query(c3_start_values_t *out)
{
#if C3_CIS_RE_RX_PINNED_HELPERS
    if(!out || !c3_rx_owner_helpers_qualified())return false;
    /* r_lld_test_set_tx_power+18..1c swaps template/format before rf+28;
     * query closure is r_bt_rtp_get_txpwr_idx_by_act_hack. */
    uintptr_t power=*(volatile const uintptr_t *)(rwip_rf+28u);
    uintptr_t antenna=r_modules_funcs_p[480u/4u];
    register uintptr_t av0 __asm__("a0")=29u;
    register uintptr_t av1 __asm__("a1")=0u;
    __asm__ volatile("jalr ra, %2, 0" : "+r"(av0), "+r"(av1) : "r"(power)
        : "ra","a2","a3","a4","a5","a6","a7",
          "t0","t1","t2","t3","t4","t5","t6","memory");
    uint32_t index=(uint32_t)av0;
    uint8_t bit7=255u,bit6=255u;
    av0=29u;av1=0u;
    register uintptr_t av2 __asm__("a2")=(uintptr_t)&bit7;
    register uintptr_t av3 __asm__("a3")=(uintptr_t)&bit6;
    __asm__ volatile("jalr ra, %4, 0" : "+r"(av0), "+r"(av1), "+r"(av2), "+r"(av3)
        : "r"(antenna) : "ra","a4","a5","a6","a7",
          "t0","t1","t2","t3","t4","t5","t6","memory");
    if(index>255u || bit7>1u || bit6>1u)return false;
    *out=(c3_start_values_t){(uint8_t)index,bit7,bit6};
    return true;
#else
    (void)out;return false;
#endif
}
