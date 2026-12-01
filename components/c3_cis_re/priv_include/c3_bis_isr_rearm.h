#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uintptr_t record_addr;
    uint16_t native_identity;
    uint16_t before_words[5]; /* expected record[6,7,8,9,11] for BIS1 */
    uint16_t after_words[5];  /* pre-staged record[6,7,8,9,11] for BIS2 */
    uint16_t rx_reset[3];     /* pre-staged record[37,38,39] */
    uint16_t saved_word43;    /* saved record[43] for {0, 0x0100} tolerance */
    bool ready;
} c3_bis_isr_rearm_t;

bool c3_bis_isr_rearm_prepare(uintptr_t record_addr,
                              const uint16_t expected_record[45],
                              const uint16_t saved_record[45],
                              const uint16_t staged_rx_reset[3],
                              uint32_t next_aa,
                              uint32_t next_crc,
                              uint8_t next_channel,
                              c3_bis_isr_rearm_t *out);

bool c3_bis_isr_rearm_apply(c3_bis_isr_rearm_t *plan,
                            volatile uint16_t *record,
                            uint16_t expected_record[45]);
