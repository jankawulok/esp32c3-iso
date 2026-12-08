#pragma once
#include "c3_sched_entry_catalog.h"

/* Complete, task-prepared candidate for a future single-pointer handoff.
 * Core whitelist stays unchanged; programmer prerequisites are explicit here.
 * Caller owns persistent storage. No pointer publication or native calls. */
typedef struct {
 c3_sched_route_image_t image;
 c3_sched_route_manifest_t core;
 uint8_t programmer_mask;
 uint16_t changed_words,preserved_words;
} c3_sched_route_bundle_t;

/* expected: independently captured original entry addresses, not guessed symbol
 * values. replacement: address catalog, NOT binding/lifetime/activation proof.
 * All38 entries must change. END aliases6c0/904 must share a replacement.
 * Exactly633 stable source words; aligned, disjoint caller-owned buffers.
 * Failure preserves output. No heap, native reads/writes, calls or IRQ changes.
 * Intended for normal task preparation, not an ISR (full table copy/scan). */
bool c3_sched_route_bundle_build(const uint32_t *,size_t,
 const c3_sched_entry_catalog_t *expected,const c3_sched_entry_catalog_t *replacement,
 c3_sched_route_bundle_t *);

/* Revalidates all633 words against the exact baseline and two catalogs.
 * Detects any changed preserved word, substituted target or forged manifest.
 * Does not authenticate mutable inputs, native context or executable residency. */
bool c3_sched_route_bundle_verify(const uint32_t *,size_t,
 const c3_sched_entry_catalog_t *expected,const c3_sched_entry_catalog_t *replacement,
 const c3_sched_route_bundle_t *);

/* Offline candidate for the pinned ROM insert route. The replacement catalog
 * must preserve IP+0x860 exactly. These helpers certify table shape only.
 * Hook reachability and native handoff permission require separate evidence. */
bool c3_sched_route_bundle_build_rom(const uint32_t *,size_t,
 const c3_sched_entry_catalog_t *,const c3_sched_entry_catalog_t *,c3_sched_route_bundle_t *);
bool c3_sched_route_bundle_verify_rom(const uint32_t *,size_t,
 const c3_sched_entry_catalog_t *,const c3_sched_entry_catalog_t *,const c3_sched_route_bundle_t *);
