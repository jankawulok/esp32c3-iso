#pragma once
#include "c3_sched_bridge.h"
/* Profile/evidence selected by the future native owner from pinned artifacts and
 * actual routes. Fields are assertions by that trusted owner, not authentication.
 * No native target is dereferenced/called or classified from its name here. */
typedef enum {C3_ARB_PROFILE_UNKNOWN=0,C3_ARB_PROFILE_ROM_REV3,
 C3_ARB_PROFILE_ARCHIVE_DEFAULT_HOOK} c3_sched_arb_profile_t;
typedef struct {
 c3_sched_arb_profile_t profile;
 bool verified;
 uint32_t observed_hook,verified_default_hook;
} c3_sched_arb_hook_t;
typedef enum {C3_ARB_TRANSLATE_INVALID=0,C3_ARB_TRANSLATE_OK,
 C3_ARB_TRANSLATE_HOOK_UNSUPPORTED} c3_sched_arb_translate_t;
#define C3_ARB_NATIVE_NEEDS_LIST_PUBLICATION 1u
#define C3_ARB_NATIVE_NEEDS_RETRY_ADAPTER 2u
#define C3_ARB_NATIVE_NEEDS_COARSE_WRITEBACK 4u
/* Component staging result, NOT native ABI or completed native insertion.
 * raw_status is default-policy0 allow /1 refusal, not ownership proof. Even
 * refusal may change staged coarse+4. Every other submitted byte is preserved.
 * Blockers describe work that must finish before a live native return can be
 * claimed; success still needs native list/active/timer publication and possibly
 * displaced-victim retry. Callback/data lifetimes remain externally verified. */
typedef struct {
 uint8_t staged_prefix[C3_SCHED_NATIVE_PREFIX_BYTES];
 uint32_t raw_status,blockers;
 c3_iso_shadow_result_t policy;
 bool coarse_changed,default_hook_elided;
} c3_sched_arb_native_insert_t;
/* Stable candidate bytes and component request snapshots. No native identity
 * alias detection can be inferred from snapshots: caller independently proves
 * candidate is not already queued/active, context lifetime and serialized state.
 * Profile UNKNOWN/overridden hook => explicit HOOK_UNSUPPORTED, never guessed
 * status or ignored hook. All non-OK outcomes preserve output. No native writes,
 * timers, callback/hook execution, heap or live scheduler state access. */
c3_sched_arb_translate_t c3_sched_arb_native_insert(const void *stable_prefix,size_t,
 const c3_iso_sched_request_t *active,const c3_iso_sched_request_t *pending,unsigned count,
 uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,
 const c3_sched_arb_hook_t *,c3_sched_arb_native_insert_t *);
/* Removal on caller-owned STAGING bridge only. Emits raw32-bit0/2 return and
 * independent side-effect result, never maps an internal refusal to a guessed
 * native status. False leaves staging/output unchanged; workspace may change.
 * No native pointer/list write or callback invocation. raw0 is not backing reuse
 * permission, including null-cookie and nonzero-mode no-op success paths. */
bool c3_sched_arb_native_remove(c3_sched_bridge_t *staging,uint32_t generation,
 uintptr_t cookie,uint32_t mode,uint32_t *raw_return,c3_sched_remove_result_t *,
 c3_sched_bridge_t *workspace);

/* Captured-prefix conflict entry codec: native raw classes0..5. No pointer
 * dereference beyond supplied snapshots, native callback or state mutation.
 * Equal/overlapping input snapshots are allowed; output must be disjoint. */
bool c3_sched_arb_native_conflict(const void *a,size_t a_bytes,const void *b,size_t b_bytes,uint32_t *raw_class);
