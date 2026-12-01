#include "c3_bis_isr_rearm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fill_baseline(uint16_t record[45], uint16_t expected[45], uint16_t saved[45])
{
    for (unsigned i = 0u; i < 45u; ++i) {
        record[i] = (uint16_t)(0x1000u + i);
        saved[i] = record[i];
        expected[i] = record[i];
    }
    record[1] = saved[1] = expected[1] = 0x0801u;
    record[9] = saved[9] = expected[9] = 0xab12u;
    record[11] = saved[11] = expected[11] = 0xc005u;
    record[43] = saved[43] = expected[43] = 0x0000u;
}

int main(void)
{
    uint16_t record[45], expected[45], saved[45];
    const uint16_t rx_reset[3] = {0x1111u, 0x2222u, 0x3333u};
    const uint32_t next_aa = 0x12345678u;
    const uint32_t next_crc = 0x9abcdeu;
    const uint8_t next_ch = 29u;

    fill_baseline(record, expected, saved);
    c3_bis_isr_rearm_t plan;

    /* Invalid prepare arguments fail closed. */
    assert(!c3_bis_isr_rearm_prepare(0u, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    assert(!c3_bis_isr_rearm_prepare(((uintptr_t)record) | 1u, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    assert(!c3_bis_isr_rearm_prepare((uintptr_t)record, NULL, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    assert(!c3_bis_isr_rearm_prepare((uintptr_t)record, expected, NULL, rx_reset, next_aa, next_crc, next_ch, &plan));
    assert(!c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, NULL, next_aa, next_crc, next_ch, &plan));
    assert(!c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, NULL));
    assert(!c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, 37u, &plan));
    assert(!c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, 0x1000000u, next_ch, &plan));

    /* Happy path prepare + apply updates only {6,7,8,9,11,37,38,39}. */
    assert(c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    assert(plan.ready);
    /* Hardware mutated RX halfwords 37..39 and tolerant bit on 43 before apply. */
    record[37] = 0xdeadu;
    record[38] = 0xbeefu;
    record[39] = 0xcafeu;
    record[43] = 0x0100u;
    assert(c3_bis_isr_rearm_apply(&plan, record, expected));
    assert(!plan.ready);
    assert(record[6] == 0x5678u && expected[6] == 0x5678u);
    assert(record[7] == 0x1234u && expected[7] == 0x1234u);
    assert(record[8] == 0xbcdeu && expected[8] == 0xbcdeu);
    assert(record[9] == 0xab9au && expected[9] == 0xab9au);
    assert(record[11] == (0xc000u | next_ch) && expected[11] == (0xc000u | next_ch));
    assert(record[37] == rx_reset[0] && expected[37] == rx_reset[0]);
    assert(record[38] == rx_reset[1] && expected[38] == rx_reset[1]);
    assert(record[39] == rx_reset[2] && expected[39] == rx_reset[2]);
    assert(record[43] == 0x0100u && expected[43] == 0x0100u);
    for (unsigned k = 0u; k < 45u; ++k) {
        if (k == 6u || k == 7u || k == 8u || k == 9u || k == 11u ||
            k == 37u || k == 38u || k == 39u || k == 43u) {
            continue;
        }
        assert(record[k] == saved[k]);
        assert(expected[k] == saved[k]);
    }

    /* Double-apply is refused once ready becomes false. */
    assert(!c3_bis_isr_rearm_apply(&plan, record, expected));

    /* Fail-closed checks without writing EM on refusal. */
    uint16_t snapshot[45];
    uint16_t other_record[45];
    fill_baseline(record, expected, saved);
    memcpy(snapshot, record, sizeof snapshot);
    memcpy(other_record, record, sizeof other_record);

    assert(c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    assert(!c3_bis_isr_rearm_apply(NULL, record, expected));
    assert(!c3_bis_isr_rearm_apply(&plan, NULL, expected));
    assert(!c3_bis_isr_rearm_apply(&plan, record, NULL));
    assert(!c3_bis_isr_rearm_apply(&plan, other_record, expected));
    assert(memcmp(record, snapshot, sizeof snapshot) == 0);

    /* Identity mismatch fails closed and disarms plan. */
    assert(c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    record[1] ^= 1u;
    assert(!c3_bis_isr_rearm_apply(&plan, record, expected));
    assert(!plan.ready);
    record[1] = snapshot[1];

    /* Before-word mismatch fails closed. */
    assert(c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    record[6] ^= 1u;
    assert(!c3_bis_isr_rearm_apply(&plan, record, expected));
    assert(!plan.ready);
    assert(record[37] == snapshot[37]);
    record[6] = snapshot[6];

    /* Extraneous EM mutation fails closed with zero EM writes. */
    assert(c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    record[20] ^= 0x0001u;
    assert(!c3_bis_isr_rearm_apply(&plan, record, expected));
    assert(record[6] == snapshot[6] && record[37] == snapshot[37]);
    record[20] = snapshot[20];

    /* Unexpected k == 43 value fails closed. */
    assert(c3_bis_isr_rearm_prepare((uintptr_t)record, expected, saved, rx_reset, next_aa, next_crc, next_ch, &plan));
    record[43] = 0x0200u;
    assert(!c3_bis_isr_rearm_apply(&plan, record, expected));
    assert(record[6] == snapshot[6] && expected[43] == 0x0000u);

    puts("BIS ISR rearm: PASS");
    return 0;
}
