#include "c3_bis_isr_rearm.h"
#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif

static const uint8_t rearm_word_indices[5] = {6u, 7u, 8u, 9u, 11u};

bool c3_bis_isr_rearm_prepare(uintptr_t record_addr,
                              const uint16_t expected_record[45],
                              const uint16_t saved_record[45],
                              const uint16_t staged_rx_reset[3],
                              uint32_t next_aa,
                              uint32_t next_crc,
                              uint8_t next_channel,
                              c3_bis_isr_rearm_t *out)
{
    if (!record_addr || (record_addr & 1u) || !expected_record || !saved_record ||
        !staged_rx_reset || !out || next_channel > 36u || next_crc > 0xffffffu) {
        return false;
    }
    c3_bis_isr_rearm_t plan = {
        .record_addr = record_addr,
        .native_identity = expected_record[1],
        .saved_word43 = saved_record[43],
        .ready = true,
    };
    for (unsigned i = 0u; i < 5u; ++i) {
        plan.before_words[i] = expected_record[rearm_word_indices[i]];
    }
    plan.after_words[0] = (uint16_t)next_aa;
    plan.after_words[1] = (uint16_t)(next_aa >> 16);
    plan.after_words[2] = (uint16_t)next_crc;
    plan.after_words[3] = (uint16_t)((expected_record[9] & 0xff00u) | (next_crc >> 16));
    plan.after_words[4] = (uint16_t)((expected_record[11] & ~63u) | next_channel);
    for (unsigned i = 0u; i < 3u; ++i) {
        plan.rx_reset[i] = staged_rx_reset[i];
    }
    *out = plan;
    return true;
}

bool IRAM_ATTR c3_bis_isr_rearm_apply(c3_bis_isr_rearm_t *plan,
                                      volatile uint16_t *record,
                                      uint16_t expected_record[45])
{
    if (!plan || !plan->ready || !record || !expected_record ||
        (uintptr_t)record != plan->record_addr) {
        return false;
    }
    plan->ready = false;
    if (record[1] != plan->native_identity || expected_record[1] != plan->native_identity) {
        return false;
    }
    for (unsigned i = 0u; i < 5u; ++i) {
        uint8_t idx = rearm_word_indices[i];
        if (record[idx] != plan->before_words[i] || expected_record[idx] != plan->before_words[i]) {
            return false;
        }
    }
    uint16_t word43 = expected_record[43];
    for (unsigned k = 0u; k < 45u; ++k) {
        if (k == 37u || k == 38u || k == 39u) {
            continue;
        }
        uint16_t actual = record[k];
        if (k == 43u) {
            if (actual != expected_record[43]) {
                if ((actual == 0u || actual == 0x0100u) &&
                    (plan->saved_word43 == 0u || plan->saved_word43 == 0x0100u)) {
                    word43 = actual;
                } else {
                    return false;
                }
            }
            continue;
        }
        if (actual != expected_record[k]) {
            return false;
        }
    }
    expected_record[43] = word43;
    for (unsigned i = 0u; i < 5u; ++i) {
        uint8_t idx = rearm_word_indices[i];
        record[idx] = expected_record[idx] = plan->after_words[i];
    }
    for (unsigned i = 0u; i < 3u; ++i) {
        record[37u + i] = expected_record[37u + i] = plan->rx_reset[i];
    }
    for (unsigned i = 0u; i < 5u; ++i) {
        if (record[rearm_word_indices[i]] != plan->after_words[i]) {
            return false;
        }
    }
    for (unsigned i = 0u; i < 3u; ++i) {
        if (record[37u + i] != plan->rx_reset[i]) {
            return false;
        }
    }
    return true;
}
