#pragma once
#include "c3_native_iso_relay.h"
#include "c3_bis_timing.h"
#include "freertos/FreeRTOS.h"
#include <stdbool.h>
#include <stdint.h>

#define C3_NATIVE_CONCURRENT_RING_CAP 16u
#define C3_NATIVE_CONCURRENT_MAX_GAP 8u

typedef bool (*c3_native_concurrent_anchor_fn_t)(uint64_t counter,
                                                 uint64_t *out_anchor_hus,
                                                 void *ctx);

typedef struct {
    uint64_t counter;
    uint64_t anchor_hus;
    uint16_t length;
    uint8_t bis;
    bool have_anchor;
    uint8_t data[C3_BIS_SDU_BYTES];
} c3_native_concurrent_sdu_t;

typedef struct {
    c3_biginfo_t info;
    uint16_t sdu_bytes;
    uint32_t interval_hus;
    c3_native_concurrent_anchor_fn_t anchor_fn;
    void *anchor_ctx;
    portMUX_TYPE lock;
    c3_native_concurrent_sdu_t ring[C3_NATIVE_CONCURRENT_RING_CAP];
    unsigned head;
    unsigned tail;
    uint64_t next_counter[2];
    uint64_t last_anchor_hus[2];
    bool have_counter[2];
    bool have_anchor[2];
    bool active;
    uint32_t rx_queued;
    uint32_t ring_drops;
    uint32_t drained_valid;
    uint32_t drained_lost;
} c3_native_concurrent_bis_t;

esp_err_t c3_native_concurrent_bis_init(c3_native_concurrent_bis_t *ctx,
                                        const c3_biginfo_t *info,
                                        uint16_t sdu_bytes,
                                        c3_native_concurrent_anchor_fn_t anchor_fn,
                                        void *anchor_ctx);

bool c3_native_concurrent_bis_on_rx(uint8_t bis,
                                    uint64_t counter,
                                    const uint8_t *data,
                                    unsigned length,
                                    void *context);

unsigned c3_native_concurrent_bis_drain(c3_native_concurrent_bis_t *ctx,
                                        unsigned max_items);

void c3_native_concurrent_bis_finish(c3_native_concurrent_bis_t *ctx,
                                     uint8_t reason);
