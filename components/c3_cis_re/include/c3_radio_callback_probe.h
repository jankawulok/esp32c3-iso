#pragma once
#include <stdint.h>
#include <stdbool.h>
/* Exclusive single-job qualification, no controller ABI structure. */
bool c3_radio_callback_probe_prepare(uintptr_t descriptor, uint8_t channel);
void c3_radio_callback_probe_commit(bool published, uintptr_t descriptor);
bool c3_radio_callback_probe_publication_begin(uintptr_t descriptor);
/* Called under producer serialization after publishing the first descriptor. */
bool c3_radio_callback_probe_publish_pair_tail(void);
void c3_radio_callback_probe_claim(uint8_t cursor, uint8_t activity);
bool c3_radio_callback_probe_owns_activity(uintptr_t activity);
/* A copied packet may request end only from a still-QUEUED RX callback.
 * EOF draining already runs in FINISHING and must not reassert hardware end. */
bool c3_radio_callback_probe_packet_end_allowed(void);
/* Component-owned packet labels, never a controller structure. Latched before
 * publication; read only by the matching callback after descriptor claim. */
typedef struct {
    uint32_t event, anchor_coarse, anchor_fine;
    uint32_t applied_hus;
    uint16_t bis_counter, uncertainty_hus;
    uint64_t payload_count;
    bool payload_count_valid;
    uint8_t subevent, activity, channel, bis_index, copy_index;
} c3_radio_packet_metadata_t;
bool c3_radio_callback_probe_metadata(uintptr_t activity,
                                      c3_radio_packet_metadata_t *metadata);
void c3_radio_callback_probe_log(void);
/* Task request; receipt is published only after EOF and native queue retirement. */
void c3_radio_callback_probe_request_stop(void);
bool c3_radio_callback_probe_stop_retired(void);
/* Serialized constructor boundary: forbid acquisition while jobs remain owned
 * and invalidate any retirement receipt from the preceding stream. */
bool c3_radio_callback_probe_owner_begin(void);
/* Read-only entry matching before native completion; retirement report after
 * the handler returns. These arguments are recovered queue words, not an ABI. */
uint32_t c3_radio_callback_probe_queue_token(uintptr_t callback, uintptr_t context);
void c3_radio_callback_probe_queue_retired(uint32_t token, unsigned slot, bool confirmed);

/* Require active arbiter object and matching native queue entry/job token. */
bool c3_radio_callback_probe_deadline_owned(uint32_t event);

/* Error-only component counter snapshot. */
void c3_radio_callback_probe_fault_observation(uint32_t out[6]);

/* Normal-task diagnostic only; never call from radio callbacks. */
void c3_radio_callback_probe_control_log(void);
void c3_radio_callback_probe_queue_log(void);

#if C3_CIS_RE_SPLIT_RESERVATION_PROBE
#include "c3_radio_jobs.h"
bool c3_radio_callback_probe_retired_specs(c3_radio_job_spec_t specs[7]);
#endif

#if C3_CIS_RE_SPLIT_DEFERRED_PUBLISH
bool c3_radio_callback_probe_publish_slot(unsigned slot);
#endif
