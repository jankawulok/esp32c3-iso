#pragma once
#include "c3_iso_scheduler.h"
#include "c3_queue_retirement.h"
/* Pure bounded shadow of the recovered insertion scan. Component records,
 * NOT a native ABI. No list writes, callbacks, MMIO or allocation. Task use only.
 * Input pending list must be sorted, nonoverlapping and fit one half-wrap horizon;
 * optional active node is
 * separate. This is a supported subset, not a clone for arbitrary native state. */
typedef enum {
    C3_ISO_SHADOW_ALLOW=0,C3_ISO_SHADOW_LATE,
    C3_ISO_SHADOW_DEADLINE,C3_ISO_SHADOW_CONFLICT
} c3_iso_shadow_decision_t;
typedef struct {
    c3_iso_sched_request_t adjusted;
    c3_iso_shadow_decision_t decision;
    uint8_t displaced_mask;
    /* Zero=head, otherwise original kept predecessor index+1. Not a pointer. */
    uint8_t predecessor_plus_one,comparisons;
} c3_iso_shadow_result_t;
/* mode is raw node+20 bits14..15. Modes2/3 compare raw latest coarse (node+12)
 * against adjusted coarse using native floor(duration/625), NOT a derived SDU
 * deadline. Published/native state is neither read nor authorized here.
 * False=invalid/unsupported input, output unchanged. True=decision calculated;
 * even ALLOW is not radio authorization. Rejection never commits displacements;
 * adjusted reports tentative coarse shifts that native code can make on refusal.
 * Output must not overlap inputs. Inputs must remain immutable and serialized by caller. */
bool c3_iso_arbiter_shadow_insert(const c3_iso_sched_request_t *candidate,
    uint8_t mode,uint32_t latest_coarse,const c3_iso_sched_request_t *active,
    const c3_iso_sched_request_t *pending,unsigned count,
    uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,
    c3_iso_shadow_result_t *out);

/* Component-owned OFFLINE lifecycle, not native lists/ABI. Single serialized
 * task owner; one active position, with pending admission allowed while active.
 * Active arbiter geometry is protected from displacement; unknown ownership
 * blocks admission. Programmer retention/physical overlap are separate gates. */
typedef struct {uint32_t id; c3_iso_sched_request_t request;} c3_iso_shadow_node_t;
typedef struct {
    c3_iso_shadow_node_t pending[C3_ISO_SCHED_CAPACITY];
    c3_iso_shadow_node_t canceled[C3_ISO_SCHED_CAPACITY];
    uint32_t generation,revision,last_id;
    uint8_t count,cancel_count;
    /* Model callback lifetime remains owned after removal from FIFO. */
    c3_iso_shadow_node_t callback;
    uint8_t dispatch_remaining;
    bool dispatch_open,callback_pending;
    c3_iso_shadow_node_t active;
    bool event_live,arbiter_owned,start_callback_pending,programmer_owned,uncertain;
} c3_iso_shadow_calendar_t;
typedef struct {
    c3_iso_shadow_node_t candidate;
    uint32_t generation,revision,latest_coarse,now_coarse,now_fine;
    uint8_t mode,prog_delay;
    c3_iso_shadow_result_t result;
} c3_iso_shadow_proposal_t;
/* IDs must increase per generation (no reuse after cancellation acknowledgment).
 * Init only fresh/quiescent storage; never resets native ownership. */
bool c3_iso_shadow_calendar_init(c3_iso_shadow_calendar_t *,uint32_t generation);
bool c3_iso_shadow_calendar_propose(const c3_iso_shadow_calendar_t *,
    const c3_iso_shadow_node_t *,uint8_t mode,uint32_t latest_coarse,
    uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,
    c3_iso_shadow_proposal_t *);
/* Revalidates proposal against generation/revision and recomputes decision.
 * Uses proposal's captured now only: caller must re-propose if time advances.
 * Atomic model transaction; false leaves calendar unchanged. Not RF permission. */
bool c3_iso_shadow_calendar_commit(c3_iso_shadow_calendar_t *,const c3_iso_shadow_proposal_t *);
/* Deferred victims retain identity/storage until FIFO receipt. No callbacks
 * invoked here. Ack means modeled cancellation completion, not native EOF/pop. */
bool c3_iso_shadow_calendar_cancel_peek(const c3_iso_shadow_calendar_t *,c3_iso_shadow_node_t *);
bool c3_iso_shadow_calendar_cancel_ack(c3_iso_shadow_calendar_t *,uint32_t generation,uint32_t id);
/* Cancel only a pending/unprogrammed model event. Transfer to deferred FIFO;
 * no storage/identity release until exact acknowledgment. */
bool c3_iso_shadow_calendar_cancel(c3_iso_shadow_calendar_t *,uint32_t generation,uint32_t id);
/* Advance an initialized calendar only when both lists are empty. Generation
 * must increase without wrap; init is not a runtime reset substitute. */
bool c3_iso_shadow_calendar_next_generation(c3_iso_shadow_calendar_t *,uint32_t generation);

/* Task-side replay of an externally decoded, complete native observation.
 * Fields are component data, NOT a wire format/native structure. Capture code
 * must independently establish identity/order and observed post-insert result. */
typedef struct {
    c3_iso_sched_request_t candidate,active,pending[C3_ISO_SCHED_CAPACITY];
    uint64_t observed_start_hus;
    uint32_t latest_coarse,now_coarse,now_fine;
    uint8_t count,mode,prog_delay,observed_displaced_mask;
    /* Victim mask must be observed at splice/pre-retry, not inferred from
     * final membership: elt_cancel can reinsert victims before return. */
    bool complete,victim_transfer_observed,has_active,observed_allowed;
} c3_iso_shadow_observation_t;
typedef enum {
    C3_ISO_COMPARE_INCOMPLETE=0,C3_ISO_COMPARE_UNSUPPORTED,
    C3_ISO_COMPARE_MATCH,C3_ISO_COMPARE_MISMATCH
} c3_iso_shadow_comparison_t;
#define C3_ISO_COMPARE_DECISION 1u
#define C3_ISO_COMPARE_TIME 2u
#define C3_ISO_COMPARE_VICTIMS 4u
typedef struct {
    c3_iso_shadow_comparison_t classification;
    uint8_t differences;
    c3_iso_shadow_result_t predicted;
} c3_iso_shadow_comparison_result_t;
/* No inference from native return code: observed_allowed must be decoded from
 * verified publication/result evidence. False only for null/aliased arguments.
 * MATCH applies to decision/adjusted time/victims only, not callback ordering. */
bool c3_iso_shadow_compare(const c3_iso_shadow_observation_t *,c3_iso_shadow_comparison_result_t *);

/* Instruction-derived ROM retry-field step only (0x4002fa74..faa4).
 * raw node+20 halfword, node+22 priority byte; no claimed public flag meanings.
 * False means not eligible (or bad output), leaves output unchanged. Does not
 * model list reinsertion, latest-bound checks, callbacks or native execution. */
typedef struct {uint16_t options;uint8_t priority;} c3_iso_shadow_retry_fields_t;
bool c3_iso_shadow_retry_fields(uint16_t options,uint8_t priority,c3_iso_shadow_retry_fields_t *);

typedef enum {C3_ISO_RETRY_INELIGIBLE=0,C3_ISO_RETRY_REINSERT,C3_ISO_RETRY_DEFERRED} c3_iso_shadow_retry_decision_t;
typedef struct {
    c3_iso_sched_request_t adjusted;
    c3_iso_shadow_retry_fields_t fields;
    c3_iso_shadow_retry_decision_t decision;
    uint8_t predecessor_plus_one,comparisons;
} c3_iso_shadow_retry_result_t;
/* ROM-derived retry scan of ONE deferred node. Blockers are the canonical
 * pending suffix starting at the inserted node passed to elt_cancel, NOT an
 * arbitrary whole calendar or active event. No earliest-time test/displacement.
 * Does not mutate calendar or invoke cancellation callbacks. */
bool c3_iso_shadow_retry_scan(const c3_iso_sched_request_t *,uint16_t options,
    uint32_t latest_coarse,const c3_iso_sched_request_t *blockers,unsigned count,
    c3_iso_shadow_retry_result_t *);

/* Component-owned snapshots for one native-style retry pass, NOT native ABI.
 * pending[0] is the inserted node passed to elt_cancel. At most8 total nodes.
 * No active/programmed events or concurrent mutation are supported. */
typedef struct {
    c3_iso_shadow_node_t node;
    uint16_t options;
    uint32_t latest_coarse;
} c3_iso_shadow_retry_node_t;
typedef struct {
    c3_iso_shadow_retry_node_t pending[C3_ISO_SCHED_CAPACITY];
    c3_iso_shadow_retry_node_t deferred[C3_ISO_SCHED_CAPACITY];
    uint8_t pending_count,deferred_count,processed,reinserted;
    bool software_interrupt_needed;
} c3_iso_shadow_retry_pass_t;
/* Traverse ORIGINAL deferred order once, retain native event IDs on reinsertion.
 * Unsupported post-retry geometry fails without publishing partial output.
 * Does not invoke callbacks, request an interrupt or mutate any calendar. */
bool c3_iso_shadow_retry_pass(const c3_iso_shadow_retry_node_t *pending,unsigned pending_count,
    const c3_iso_shadow_retry_node_t *deferred,unsigned deferred_count,c3_iso_shadow_retry_pass_t *);

/* Offline dispatch receipts: begin snapshots count; take POPS before handing
 * borrowed-by-value node to caller; complete retires callback lifetime.
 * Reentrant take/begin and direct cancel_ack during dispatch reject. New canceled
 * nodes may append but are not added to this pass budget. No function pointers
 * or native callbacks are invoked. Errors retain ownership for inspection. */
bool c3_iso_shadow_dispatch_begin(c3_iso_shadow_calendar_t *);
bool c3_iso_shadow_dispatch_take(c3_iso_shadow_calendar_t *,c3_iso_shadow_node_t *);
bool c3_iso_shadow_dispatch_complete(c3_iso_shadow_calendar_t *,uint32_t generation,uint32_t id);
bool c3_iso_shadow_dispatch_end(c3_iso_shadow_calendar_t *);

typedef enum {C3_ISO_PREPARE_WAIT=0,C3_ISO_PREPARE_DUE,C3_ISO_PREPARE_LATE} c3_iso_shadow_prepare_t;
/* Raw ROM head timing branches only: preparation target is anchor coarse minus
 * prog_delay, retaining fine. DUE does not authorize RF/publication or retire
 * an existing active/programmer context. No timer or list is changed. */
/* Same preparation decision for a verified native coarse/fine pair.
 * Avoids a 64-bit time conversion when called from controller context. */
bool c3_iso_shadow_prepare_raw(uint32_t anchor_coarse,uint32_t anchor_fine,
    uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,c3_iso_shadow_prepare_t *);
bool c3_iso_shadow_prepare_classify(const c3_iso_sched_request_t *,uint32_t now_coarse,
    uint32_t now_fine,uint8_t prog_delay,c3_iso_shadow_prepare_t *);

typedef struct {
    uint32_t generation,revision,head_id;
    c3_iso_timer_target_t target;
    c3_iso_shadow_prepare_t head_timing;
    bool has_head;
} c3_iso_shadow_timer_plan_t;
/* Read-only calendar timer intent; empty target is native disable sentinel.
 * head_timing is meaningful only when has_head. Generation/revision are a
 * snapshot, not a timer ownership lease. Never writes/programs hardware. */
bool c3_iso_shadow_timer_plan(const c3_iso_shadow_calendar_t *,uint32_t now_coarse,
    uint32_t now_fine,uint8_t prog_delay,c3_iso_shadow_timer_plan_t *);

/* Revalidate a captured timer intent against CURRENT time/calendar immediately
 * before a future adapter would act. Only WAIT or quiescent disable is accepted.
 * An active record with a returned callback may coexist with the next timer.
 * Pending deferred cancellation does not block the independent HUS timer.
 * Callback-in-progress/open cancel pass/uncertain state blocks authorization.
 * Pure model check:
 * does not acquire a hardware timer lease or permit native timer writes. */
bool c3_iso_shadow_timer_validate(const c3_iso_shadow_calendar_t *,
    const c3_iso_shadow_timer_plan_t *,uint32_t now_coarse,uint32_t now_fine,
    uint8_t prog_delay);

/* Conservative offline prepare lease. Does not call native start/remove/stop.
 * Pending admission may occur while live; another prepare remains serialized.
 * DUE head is popped and arbiter ownership established before callback handoff.
 * LATE/WAIT, stale receipts and uncertain ownership refuse without mutation. */
typedef enum {C3_ISO_PUBLICATION_NONE=0,C3_ISO_PUBLICATION_CONFIRMED,
    C3_ISO_PUBLICATION_UNKNOWN} c3_iso_shadow_publication_t;
bool c3_iso_shadow_prepare_take(c3_iso_shadow_calendar_t *,uint32_t now_coarse,
    uint32_t now_fine,uint8_t prog_delay,c3_iso_shadow_node_t *);
bool c3_iso_shadow_start_complete(c3_iso_shadow_calendar_t *,uint32_t generation,
    uint32_t id,c3_iso_shadow_publication_t);
/* Caller supplies independent proven receipts. Neither implies the other.
 * Arbiter removal may occur inside start callback: callback ownership persists
 * until its completion, and an unknown publication remains retained. */
bool c3_iso_shadow_active_removed(c3_iso_shadow_calendar_t *,uint32_t generation,uint32_t id);
bool c3_iso_shadow_program_retired(c3_iso_shadow_calendar_t *,uint32_t generation,uint32_t id);

/* One serialized OFFLINE dispatch iteration. Does not own a hardware timer or
 * invoke callbacks. A live event/cancel callback blocks another start. At most
 * one late head is moved to deferred cancellation before selecting a DUE head.
 * A second late head reports DOUBLE_LATE without changing the calendar (native
 * ROM asserts after its first transfer; this model deliberately fails atomically).
 * Caller must complete all ownership receipts before another START. */
typedef enum {
    C3_ISO_STEP_IDLE=0,C3_ISO_STEP_WAIT,C3_ISO_STEP_START,
    C3_ISO_STEP_BUSY,C3_ISO_STEP_DOUBLE_LATE
} c3_iso_shadow_step_action_t;
typedef struct {
    c3_iso_shadow_step_action_t action;
    c3_iso_shadow_node_t start;
    uint32_t deferred_id;
    bool cancellation_needed;
    c3_iso_shadow_timer_plan_t timer;
} c3_iso_shadow_step_result_t;
/* False=invalid/unsupported or capacity/revision exhausted; both outputs remain
 * unchanged. timer is read-only intent, never authorization to program hardware.
 * One time sample is used throughout. Output must not alias the calendar. */
bool c3_iso_shadow_step(c3_iso_shadow_calendar_t *,uint32_t now_coarse,
    uint32_t now_fine,uint8_t prog_delay,c3_iso_shadow_step_result_t *);

/* Existing own no-radio probe receipt copied after ready acquire, not native
 * ABI. Single-record lifecycle replay does NOT compare insertion/list policy. */
typedef struct {
    uintptr_t object,active_before,active_after;
    uint32_t queue_before,queue_after,insert_rc,remove_rc,kind;
    uint32_t requested_coarse,requested_fine,callback_coarse,callback_fine,duration_hus;
    uint8_t prog_delay;
    bool retired;
} c3_iso_shadow_noop_receipt_t;
/* Task-only. Caller supplies dedicated scratch calendar to avoid ISR/task stack
 * growth; scratch may change on mismatch. No native reads, calls or mutations. */
c3_iso_shadow_comparison_t c3_iso_shadow_noop_replay(const c3_iso_shadow_noop_receipt_t *,
    c3_iso_shadow_calendar_t *scratch);

/* Raw values copied at the existing serialized RX publication/removal/pop
 * seams. Complete=false until every field is independently captured. This is
 * an observation format, not a controller ABI or a live snapshot operation. */
typedef struct {
    c3_iso_sched_request_t request;
    uintptr_t object,remove_before,remove_after;
    uintptr_t expected_callback,published_callback,pop_callback;
    uint32_t expected_token,published_token,pop_token,remove_rc;
    c3_queue_retirement_t publish_before,publish_after,pop_before,pop_after;
    uint32_t callback_coarse,callback_fine;
    uint8_t publication_slot,pop_slot,prog_delay;
    bool complete,eof_seen,retired;
} c3_iso_shadow_rx_receipt_t;
/* Restricted one-job, otherwise-empty programmer replay. No native reads or
 * calls. Retired/EOF flags alone cannot establish publication or queue pop.
 * Scratch may change on incomplete timing/mismatch. Replay generation is local. */
c3_iso_shadow_comparison_t c3_iso_shadow_rx_replay(const c3_iso_shadow_rx_receipt_t *,
    c3_iso_shadow_calendar_t *scratch);

/* Caller-owned retry staging builder; output/scratch MAY change on failure.
 * All input/output/scratch regions must be disjoint. blockers backs8 requests.
 * The fail-atomic retry_pass wrapper remains for task/offline callers; controller
 * composition must use this builder with preallocated storage, not that wrapper. */
bool c3_iso_shadow_retry_build(const c3_iso_shadow_retry_node_t *,unsigned pending_count,
 const c3_iso_shadow_retry_node_t *,unsigned deferred_count,c3_iso_shadow_retry_pass_t *,
 c3_iso_sched_request_t *blockers);
