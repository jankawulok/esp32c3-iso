#pragma once
#include "c3_bis_sdu_view.h"
#include "esp_err.h"
typedef struct {
    uint32_t valid, lost, late, rejected, duplicate, stale;
    uint32_t late_duplicate; /* Late repeat with an earlier usable copy queued. */
    uint32_t input_drops, output_drops, pending;
    uint64_t maximum_lateness_hus;
} c3_bis_sdu_task_stats_t;
/* Reusable static worker. Serialized task-only start/stop and one producer/consumer.
 * Restart requires a stopped receipt and all previous output consumed.
 * Records remain a local BN1 fixture, not negotiated BAP presentation data. */
esp_err_t c3_bis_sdu_task_start(const c3_bis_timing_t *timing);
bool c3_bis_sdu_task_submit(uint16_t counter, uint64_t anchor_hus,
    uint8_t subevent, const uint8_t *payload, uint8_t length);
bool c3_bis_sdu_task_take(c3_bis_sdu_delivery_t *out);
/* Quiesce producer first. Drains accepted inputs through their SDU deadlines,
 * then publishes stable stats within50ms or returns TIMEOUT without freeing state.
 * Output remains readable after stop; consume it before restart. Static task is
 * retained. Queue/input pending differs from unread output records. */
esp_err_t c3_bis_sdu_task_stop(c3_bis_sdu_task_stats_t *stats);

/* Task-only receipt: worker stopped and previous output fully consumed. */
bool c3_bis_sdu_task_restart_ready(void);

/* Advisory live task-only counters; fields can span adjacent worker updates.
 * Residence measures output-ring wait, not DAC latency or ISO presentation. */
typedef struct {
    uint32_t input_depth, output_depth, input_drops, output_drops;
    uint32_t maximum_output_wait_hus;
} c3_bis_sdu_task_live_t;
bool c3_bis_sdu_task_observe(c3_bis_sdu_task_live_t *out);
