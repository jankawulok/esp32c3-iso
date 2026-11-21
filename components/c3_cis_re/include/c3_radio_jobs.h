#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Component-owned state, never a controller layout. Caller serializes task
 * preparation and controller callbacks. No allocation or logging here. */
#define C3_RADIO_JOB_COUNT 2u /* Default pair helper width; explicit sets can contain four. */
#if C3_CIS_RE_DUAL_BIS_RECOVERY
#define C3_RADIO_JOB_CAPACITY 8u
#define C3_RADIO_TOKEN_BITS 3u
#else
#define C3_RADIO_JOB_CAPACITY 4u
#define C3_RADIO_TOKEN_BITS 2u
#endif
#define C3_RADIO_TOKEN_MASK ((1u<<C3_RADIO_TOKEN_BITS)-1u)
/* Component-owned observation, not a native queue layout. No pointer is
 * dereferenced by the predicate; the backend captures these under its existing
 * controller/ISR serialization. A snapshot is not a reservation. */
typedef struct {
    uintptr_t owner, environment, active, callback, expected_callback;
    uint32_t token, event;
    uint8_t consumer, outstanding, valid;
} c3_radio_head_observation_t;
typedef enum {
    C3_RADIO_JOB_FREE, C3_RADIO_JOB_PREPARED, C3_RADIO_JOB_QUEUED,
    C3_RADIO_JOB_FINISHING, C3_RADIO_JOB_DONE,
    C3_RADIO_JOB_PUBLISHING
} c3_radio_job_state_t;
typedef struct {
    uint32_t coarse, fine;
    uint16_t bis_counter;
    uint64_t payload_count;
    bool payload_count_valid; /* Exact BN1 nonce reference, not controller ABI. */
    uint8_t activity, subevent, channel;
    uint8_t copy_index; /* Actual audio subevent0..2, independent of job slot. */
    uint8_t bis_index; /* Component label:1..31 audio;0 control/unassigned legacy. */
} c3_radio_job_spec_t;

/* One bit per programmer activity selector. Read-only preflight. */
bool c3_radio_jobs_backing_available(const c3_radio_job_spec_t *specs,
                                     unsigned count, const uint32_t busy[8]);
typedef struct {
    c3_radio_job_spec_t spec;
    uint32_t token;
    c3_radio_job_state_t state;
    bool native_pending;
} c3_radio_job_t;
typedef struct {
    c3_radio_job_t jobs[C3_RADIO_JOB_CAPACITY];
    uint32_t generation, rejected_callbacks;
    uint32_t rx_owner_token;
    uint8_t rx_cursor, active_count;
} c3_radio_jobs_t;
typedef struct {
    uint32_t token;
    uint8_t activity, subevent, raw_status, bis_index;
    bool poll_rx, finish;
} c3_radio_job_action_t;

/* Validate both identities before changing either; neither may still be owned.
 * This function supplies no lock: caller must exclude callbacks throughout.
 * Specs are first/third for one BIG counter, distinct activities 1 and 2.
 * This does not reserve logical activities or publish baseband records. */
/* Offline/component ownership preparation. Count2 is first/third; count3
 * is first/middle/third, with distinct activity identities. Count4 adds logical control slot3. Neither count3 nor count4
 * reserve native backing or authorize a radio submission. */
/* Offline/shared-owner preparation boundary: explicit noncontiguous record IDs.
 * Mask bits1..9 describe records independently claimed/validated by the caller;
 * zero/template record0 is never allowed. This function only validates/stages
 * component jobs. It does NOT read or reserve controller slots, map exchange
 * memory, prevent native allocator reuse or authorize hardware coexistence.
 * Same subevent convention as prepare_set (count2:0/2, otherwise0..N-1).
 * Existing pool/token/claim/retirement checks and transactional failure remain.
 * Dual recovery uses this validation boundary with its existing1..7 map.
 * Alternate IDs still require independently serialized native ownership. */
bool c3_radio_jobs_prepare_mapped(c3_radio_jobs_t *pool,
    const c3_radio_job_spec_t *specs,unsigned count,uint16_t available_activity_mask);
bool c3_radio_jobs_prepare_set(c3_radio_jobs_t *pool,
                               const c3_radio_job_spec_t *specs, unsigned count);
bool c3_radio_jobs_prepare(c3_radio_jobs_t *pool,
                          const c3_radio_job_spec_t specs[C3_RADIO_JOB_COUNT]);
/* Call only after the native programmer has accepted this job, while callbacks
 * remain excluded across submission and this state transition. */
bool c3_radio_jobs_queued(c3_radio_jobs_t *pool, uint32_t token);
/* Before calling the native programmer, while callbacks remain excluded.
 * PUBLISHING cannot be discarded: a failed/ambiguous receipt may mean that
 * hardware already owns the record. These are component states, not native ABI. */
bool c3_radio_jobs_publication_begin(c3_radio_jobs_t *pool, uint32_t token);
typedef struct {
    uint8_t producer, outstanding;
} c3_radio_queue_snapshot_t;
/* Both producer and outstanding must advance by one across the serialized
 * native call. Producer is modulo16; outstanding is the native byte increment.
 * Failure retains PUBLISHING; it never proves that submission was rejected.
 * No controller reads or writes occur here. */
bool c3_radio_jobs_publication_confirm(c3_radio_jobs_t *pool, uint32_t token,
                                       c3_radio_queue_snapshot_t before,
                                       c3_radio_queue_snapshot_t after);
/* Rollback only for a job that was never submitted. */
bool c3_radio_jobs_discard_prepared(c3_radio_jobs_t *pool, uint32_t token);
/* Raw status contracts from scheduler_layout.md: RX=2, EOF=0/1, skip=4.
 * The backend must check activity before copying/freeing shared descriptors.
 * Finish remains pending until native descriptor/arbiter release succeeds.
 * DONE does not imply reusable: native_pending survives callback completion
 * until the separate post-handler retirement receipt. */
bool c3_radio_jobs_frame(c3_radio_jobs_t *pool, uint32_t token,
                         uint32_t raw_status, c3_radio_job_action_t *action);
bool c3_radio_jobs_released(c3_radio_jobs_t *pool, uint32_t token,
                            bool native_release_confirmed);
/* Separate from callback/arbiter completion. Only a confirmed native queue
 * retirement can clear ownership acquired before publication. */
bool c3_radio_jobs_native_retired(c3_radio_jobs_t *pool, uint32_t token,
                                 bool retirement_confirmed);
bool c3_radio_jobs_reusable(const c3_radio_jobs_t *pool);
/* After native activity-matching check, before copying/freeing the shared
 * descriptor. Caller serializes all consumers. Pending RX blocks job reuse. */
bool c3_radio_jobs_rx_claim(c3_radio_jobs_t *pool, uint32_t token,
                            uint8_t cursor, uint8_t descriptor_activity);
/* Confirm actual native cursor advancement, never advance it in this core. */
/* Native free remains delegated; only an exact owning callback can consume
 * the component claim. Foreign callbacks must leave it pending. */
bool c3_radio_jobs_rx_free_owned(const c3_radio_jobs_t *pool, uint32_t token,
    uint32_t callback_token, bool in_callback, uint8_t cursor);
bool c3_radio_jobs_rx_retired(c3_radio_jobs_t *pool, uint32_t token,
                              uint8_t observed_cursor);

/* Offline preparation only; does not call the programmer. Raw byte offsets
 * are recovered from its consumers, not a C controller structure. Backend
 * still must qualify radio ownership, duration and submission timing. */
#define C3_RADIO_PROGRAM_BYTES 32u
bool c3_radio_jobs_program_image(c3_radio_jobs_t *pool, uint32_t token,
                                 uint32_t callback_word, uint32_t duration_hus,
                                 uint8_t priority,
                                 uint8_t image[C3_RADIO_PROGRAM_BYTES]);

/* Task-side preparation for the fixed10ms first/third experiment. spacing_hus
 * is first→third, not adjacent-subevent spacing. Both jobs stay PREPARED.
 * Failure preserves pool and both outputs; caller excludes callbacks and uses
 * separate pool/output storage. No controller state or hardware is touched.
 * Occupancies must not overlap and both must fit within20000HUS. */
bool c3_radio_jobs_prepare_pair(c3_radio_jobs_t *pool,
                                const c3_radio_job_spec_t *first,
                                uint32_t spacing_hus, uint8_t third_channel,
                                uint32_t callback_word, uint32_t duration_hus,
                                uint8_t priority,
                                uint8_t images[C3_RADIO_JOB_COUNT][C3_RADIO_PROGRAM_BYTES]);

/* Offline three-copy preparation. Adjacent spacing, fixed preallocated output;
 * rejects overlapping windows and preserves all outputs on failure. Native
 * adapter remains pair-only until activity3 and adjacent timing are qualified. */
bool c3_radio_jobs_prepare_triple(c3_radio_jobs_t *pool,
    const c3_radio_job_spec_t *first, uint32_t adjacent_spacing_hus,
    const uint8_t channels[3], uint32_t callback_word, uint32_t duration_hus,
    uint8_t priority, uint8_t images[3][C3_RADIO_PROGRAM_BYTES]);

/* Experimental first/middle pair; preserves ordinary first/third validation. */
bool c3_radio_jobs_prepare_adjacent(c3_radio_jobs_t *pool, const c3_radio_job_spec_t specs[2]);

/* Component mapping only, no native reservation. Base2 leaves record1 unused
 * and puts audio-copy3 on record8 so live tests exercise its RX data path. */
/* Map selectors: 1=1..7; 2=2,3,8,4,5,6,7; 3=1,3,4,5,6,7,8.
 * Invalid selector/job returns zero; this does not allocate native activities. */
uint8_t c3_radio_jobs_dual_activity(unsigned base,unsigned job);
bool c3_radio_jobs_head_owned(const c3_radio_jobs_t *pool,
    const c3_radio_head_observation_t *head, uint32_t event, uint32_t token);
