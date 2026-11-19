#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define C3_SCHED_PLAN_CAPACITY 8u
/* Byte-decoded common prefix, NOT native layout. Labels reflect proven field
 * operations; opaque fields are not assigned speculative protocol meanings. */
typedef struct {
 uint32_t next_raw,period,offset,opaque12,opaque16,callback_raw;
 uint16_t tag_raw;uint8_t priority_raw,opaque23;
} c3_sched_plan_prefix_t;
typedef struct {uint32_t id;uintptr_t cookie;c3_sched_plan_prefix_t value;} c3_sched_plan_node_t;
typedef struct {
 c3_sched_plan_node_t nodes[C3_SCHED_PLAN_CAPACITY];
 uint32_t generation,revision,last_id;uint8_t count;bool time_msb;
} c3_sched_plan_t;
bool c3_sched_plan_valid(const c3_sched_plan_t *);
bool c3_sched_plan_decode(const void *,size_t,c3_sched_plan_prefix_t *);
/* Fresh/quiescent initialization only. Serialized task/offline use. */
bool c3_sched_plan_init(c3_sched_plan_t *,uint32_t generation);
/* Mirrors patched append-only registration, NOT conflict checking/admission.
 * Zero periods/duplicate live cookies refuse in this bounded component subset.
 * All raw fields survive; no native writes/calls or callback invocation. */
bool c3_sched_plan_append(c3_sched_plan_t *,uintptr_t,const c3_sched_plan_prefix_t *,uint32_t *id);
/* removed mirrors underlying extraction boolean, NOT arbiter raw0/2 status.
 * Removal is not programmer retirement/backing reuse permission. */
bool c3_sched_plan_remove(c3_sched_plan_t *,uint32_t generation,uintptr_t,bool *removed);
/* Matches RV32 unsigned add/sub overflow BEFORE remu, with modulus period>0.
 * One controller coarse-clock wrap, not an arbitrary elapsed-time adjustment. */
bool c3_sched_plan_wrap(c3_sched_plan_t *);
/* Selection only AFTER independently observed offset-request result. Does not
 * detect conflicts or read g_conflict_elt. Callback receives zero-extended raw
 * tag+20, NOT a node pointer. No target cast/call or C native ABI declaration. */
typedef enum {C3_PLAN_NOTIFY_NONE=0,C3_PLAN_NOTIFY_CANDIDATE,C3_PLAN_NOTIFY_OTHER} c3_sched_plan_notify_source_t;
typedef struct {c3_sched_plan_notify_source_t source;uint32_t target_raw,argument_raw;} c3_sched_plan_notify_t;
bool c3_sched_plan_conflict_select(const c3_sched_plan_prefix_t *candidate,
 const c3_sched_plan_prefix_t *observed_other,uint32_t offset_request_status,c3_sched_plan_notify_t *);

/* Component request/result records, NOT native request layouts or call ABIs. */
typedef struct {
 uint32_t minimum,maximum;uint16_t exclude_tag;uint8_t quantum;
} c3_sched_plan_interval_t;
/* Raw native interval selection, including max-parity descending divisor scan.
 * Budget bounds that scan; false means unsupported/exhausted and preserves out.
 * Positive minimum only; no registry/native mutation or conflict notification. */
bool c3_sched_plan_interval_select(const c3_sched_plan_t *,const c3_sched_plan_interval_t *,
 uint32_t step_budget,uint32_t *selected);
typedef struct {
 uint32_t period,width,offset;uint16_t exclude_tag;
 uint8_t parity_raw;
 bool check_only,use_alternate_width;
} c3_sched_plan_offset_t;
typedef struct {
 uint32_t status,offset,offset_max,conflict_id;
 uintptr_t conflict_cookie;
 uint32_t steps;
} c3_sched_plan_offset_result_t;
/* Mode0 search/mode1 check recovered from original ROM. check uses offset;
 * search starts at parity_raw then rounds later candidates to its parity.
 * alternate selects existing raw+16 rather than+12 only in search mode.
 * Current coarse MSB drives native wrap phase update; workspace is preallocated
 * disjoint scratch. False preserves state/out, workspace may change. Raw status
 * 0=completed,1=zero period/width,3=no compatible offset. This is not RF admission.
 * Budget bounds repeated scan/restart; no native pointers/global conflicts used. */
bool c3_sched_plan_offset_request(c3_sched_plan_t *,const c3_sched_plan_offset_t *,
 uint32_t now_coarse,uint32_t step_budget,c3_sched_plan_offset_result_t *,c3_sched_plan_t *workspace);
/* Recovered inclusive maximum offset scan (ROM400301ce), excluding exact tag.
 * Refuses native assertion geometry/overflow instead of synthesizing a value. */
bool c3_sched_plan_offset_max(const c3_sched_plan_t *,uint32_t period,uint32_t width,
 uint32_t offset,uint16_t exclude_tag,uint32_t *maximum);

typedef struct {
 uint32_t period,width,scan_mode;uint16_t exclude_tag,low,high;
} c3_sched_plan_range_t;
typedef struct {uint32_t status,steps;uint16_t low,high;bool wrote;} c3_sched_plan_range_result_t;
/* Original ROM position-range calculation in its nonzero16-bit period/width
 * subset. scan_mode255 scans records, other values bypass the scan. Peer tag
 * comparison uses raw tag&127. Result.wrote distinguishes paths that wrote the
 * native endpoints even with raw status3. Fixed step budget bounds restarts;
 * false leaves output unchanged. No planner/native state is modified. */
bool c3_sched_plan_position_range(const c3_sched_plan_t *,const c3_sched_plan_range_t *,
 uint32_t step_budget,c3_sched_plan_range_result_t *);

typedef struct {
 c3_sched_plan_interval_t interval;
 uint32_t minimum_width,maximum_width;uint8_t parity_raw;
} c3_sched_plan_request_t;
typedef struct {
 uint32_t interval;bool used_shorter_width;c3_sched_plan_offset_result_t offset;
} c3_sched_plan_request_result_t;
/* Native req composition: choose interval, search alternate/max width first,
 * retry ordinary/min width after nonzero status when min<max. Each scan is
 * budgeted; any unsupported operation preserves state/out. Both disjoint
 * workspaces are caller-preallocated to avoid a calendar-sized local frame. */
bool c3_sched_plan_request(c3_sched_plan_t *,const c3_sched_plan_request_t *,
 uint32_t now_coarse,uint32_t step_budget,c3_sched_plan_request_result_t *,
 c3_sched_plan_t *stage,c3_sched_plan_t *workspace);
