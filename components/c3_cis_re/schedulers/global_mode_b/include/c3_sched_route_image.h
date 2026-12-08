#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Pinned original ip_funcs.o r_ip_funcs_ro OBJECT and section extent:0x9e4.
 * A complete route image has633 32-bit words, including opaque trailing words. */
#define C3_SCHED_ROUTE_IMAGE_BYTES 0x9e4u
#define C3_SCHED_ROUTE_IMAGE_WORDS (C3_SCHED_ROUTE_IMAGE_BYTES/4u)
#define C3_SCHED_ROUTE_IMAGE_REQUIRED 34u
#define C3_SCHED_ROUTE_IMAGE_REQUIRED_MASK ((UINT64_C(1)<<C3_SCHED_ROUTE_IMAGE_REQUIRED)-1u)
extern const uint16_t c3_sched_route_image_offsets[C3_SCHED_ROUTE_IMAGE_REQUIRED];
typedef struct {uint32_t words[C3_SCHED_ROUTE_IMAGE_WORDS];} c3_sched_route_image_t;
typedef struct {
 uint16_t offset;
 uint32_t expected_original,replacement;
} c3_sched_route_patch_t;
typedef struct {
 uint64_t replaced_mask,missing_required_mask;
 uint32_t table_bytes;
 uint16_t replaced_count,preserved_words;
 bool all_required_replaced;
} c3_sched_route_manifest_t;
/* Caller-stabilized complete table of EXACTLY633words. Build into disjoint,
 * caller-owned ordinary RAM only; never pass a native table as output.
 * Only whitelisted arbiter/planner/alarm/slice offsets can change. Every other
 * entry is preserved, including programmer, LLD, hooks outside that whitelist,
 * unknown and trailing words. Replacement must be a changed, nonzero even raw
 * C3 target and expected_original must match a nonzero/even source target.
 * No target is called, resolved or declared ABI-compatible by this operation.
 * All validation precedes first output store; false preserves outputs.
 * Partial images are allowed but manifest cannot report full route coverage.
 * Full coverage is NOT native handover/ABI/IRQ/sleep/activation readiness. */
bool c3_sched_route_image_build(const uint32_t *stable_table,size_t words,
 const c3_sched_route_patch_t *,size_t count,c3_sched_route_image_t *,c3_sched_route_manifest_t *);
/* Recompute changed whitelist bits from a complete source/image and check that
 * manifest matches. Detects changed programmer/LLD/opaque entries; no native
 * reads/publication, cryptographic authentication or executable-range proof. */
bool c3_sched_route_image_verify(const uint32_t *stable_table,size_t words,
 const c3_sched_route_image_t *,const c3_sched_route_manifest_t *);
