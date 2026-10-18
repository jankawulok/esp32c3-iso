#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component-owned experiment callback, not an undocumented controller ABI. */
void c3_rx_param_probe_request_end(void);
#if C3_CIS_RE_RX_OWNED_END
/* Normal-task diagnostic after the owned radio/deadline timer has retired. */
void c3_rx_param_probe_owned_end_log(void);
#endif
/* Read-only component diagnostic: latest end request, no native memory reads.
 * Ten raw words: event,time2,mode_before,status_before,object_time2,
 * state/kind flags,observed_callback_time2. Returns false if interrupted. */
bool c3_rx_param_probe_end_observation(uint32_t out[10]);
/* Component-owned guarded fixture override, never a native ABI getter. */
unsigned c3_rx_param_probe_consumer_activity(void);
#include <stdint.h>
uint32_t c3_rx_param_probe_event_number(void);
#include <stdbool.h>
bool c3_rx_param_probe_completion_quota_reached(void);
/* Component-owned counter latched at RX start; not a ROM getter. */
uint16_t c3_rx_param_probe_bis_counter(void);
/* Zero-based selected opportunity, latched at RX start. */
uint8_t c3_rx_param_probe_bis_subevent(void);
uint32_t c3_rx_param_probe_bis_correction(void);
void c3_rx_param_probe_bis_anchor(uint32_t *coarse, uint32_t *fine,
                                 uint16_t *uncertainty_hus);
#include "esp_err.h"
esp_err_t c3_rx_param_probe_init(void);
void c3_rx_param_probe_stop_timer(void);
/* Task-only: retain the deadline across native TestEnd's programmed/start
 * transition. Disable it only after waiting for the native completion. */
void c3_rx_param_probe_begin_stop(void);

/* Confirmed controller time format: 28-bit coarse ticks, fine half-us. */
void c3_rx_param_probe_time(uint32_t *coarse, uint32_t *fine);

/* Raw qualified descriptor observation; does not assert CIS validity. */
void c3_rx_param_probe_note_received(void);
/* Component-owned observation, not a controller structure or RF guarantee. */
typedef struct {
    uint32_t samples, rejected;
    uint32_t scheduled_skips, skip_batches, maximum_skip_batch;
    int32_t minimum_hus, maximum_hus, latest_hus, filtered_hus;
} c3_rx_phase_stats_t;
void c3_rx_param_probe_observe_timestamp(const uint16_t words[10],
                                          uint32_t anchor_coarse, uint32_t anchor_fine,
                                          uint8_t subevent, uint16_t counter, uint32_t applied_hus);
void c3_rx_param_probe_phase_stats(c3_rx_phase_stats_t *stats);

#include "c3_bis_plan.h"
/* Task preparation before starting the owned idle fixture; immutable radio
 * parameters until TestEnd, except validated experimental map updates. Requires the acquired periodic slot to be free. */
bool c3_rx_param_probe_configure_bis(const c3_biginfo_t *info,
                                    const c3_bis_plan_t *plan);

/* Compact error-IRQ diagnostic, component API only. */
void c3_rx_param_probe_owner_observation(uint32_t out[5]);

/* Error-only raw RX ring evidence;37component words, no native ABI. */
void c3_rx_param_probe_ring_observation(uint32_t out[37]);

#include "c3_radio_jobs.h"
/* Guarded paired fixture preparation; values come from decoded BIGInfo. */
bool c3_rx_param_probe_triple_specs(c3_radio_job_spec_t specs[3]);
bool c3_rx_param_probe_third_backing(uint8_t channel);
void c3_rx_param_probe_job_activate(uint32_t coarse, uint32_t fine, uint8_t subevent, uint32_t event);
bool c3_rx_param_probe_pair_specs(c3_radio_job_spec_t specs[2]);
/* Prepare separate third backing before either descriptor is published. */
bool c3_rx_param_probe_pair_backing(uint8_t first_channel, uint8_t third_channel);
/* Advance component labels/deadline after first queue retirement; no arbiter
 * object timing or native queue words are modified here. */
void c3_rx_param_probe_pair_activate(uint32_t coarse, uint32_t fine);

/* Task-only read-only inventory before RX publication. Mapped records 0..3;
 * logical slot state is read only within configured controller capacity. */
bool c3_rx_param_probe_backing_inventory(void);

/* Component-only read-only trace; begin/end bracket native middle publication. */
#if C3_CIS_RE_RX_SUBMIT_TRACE
void c3_rx_param_probe_submit_begin(const uint32_t descriptor[8], uint32_t token);
void c3_rx_param_probe_submit_end(void);
#endif

/* Task producer / controller consumer, fixed one-entry map mailbox.
 * Duplicate suppression belongs to the single task producer. */
#include "c3_big_control.h"
bool c3_rx_param_probe_publish_map(const c3_big_channel_map_ind_t *update, uint8_t cssn);
bool c3_rx_param_probe_map_fault(void);

/* Logical slot3 is control, backed by native activity4. */
bool c3_rx_param_probe_control_spec(c3_radio_job_spec_t *spec);
bool c3_rx_param_probe_control_backing(uint8_t channel);

/* Task-only fail-closed request; the normal owned stop path must follow. */
void c3_rx_param_probe_map_fail(void);

/* Component-owned timing policy, not a ROM ABI. Select only before constructing
 * RX state on the owner task. Long-PDU build restores short timing for<=155B;
 * getters are IRAM and return session-fixed preallocated DRAM values. */
bool c3_rx_param_probe_select_payload_timing(unsigned sdu_bytes);
unsigned c3_rx_param_probe_window_us(void);
unsigned c3_rx_param_probe_deadline_us(void);

/* Serialized controller callback only: copy active full BN1 counter. Not a
 * normal-task query (64bit reads are not atomic on C3). Returns false before
 * configured acquisition. Packet consumers use copied job metadata instead. */
bool c3_rx_param_probe_payload_count(uint64_t *out);

#if C3_CIS_RE_DUAL_BIS_RECOVERY
bool c3_rx_param_probe_dual_specs(c3_radio_job_spec_t [7]);
bool c3_rx_param_probe_dual_backing(const c3_radio_job_spec_t [7]);
#endif

#if C3_CIS_RE_DUAL_RECORD_BASE >= 2
/* Task-side read-only 90-byte witness: map2 leaves record1, map3 record2. Capture only after
 * allocation freeze, compare after native radio retirement before release. */
bool c3_rx_param_probe_spare_record(bool begin);
#else
static inline bool c3_rx_param_probe_spare_record(bool begin){(void)begin;return true;}
#endif

#if C3_CIS_RE_SPLIT_RESERVATIONS
#include "c3_radio_jobs.h"
bool c3_rx_param_probe_planned_specs(c3_radio_job_spec_t specs[7]);
#endif
