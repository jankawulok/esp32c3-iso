#pragma once
#include "c3_sched_route_image.h"
/* Address availability only, NOT callable-ABI, context, binding, route ownership
 * or activation proof. Core entries are the exact34 pinned scheduler slots.
 * Four programmer interception prerequisites remain a separate explicit list;
 * they are NOT silently added to route_image's arbiter/alarm/planner whitelist.
 * TX/RX/PHY/programmer initialization entries remain native. */
#define C3_SCHED_ENTRY_PROGRAMMER_COUNT 4u
typedef struct {uint16_t offset;uint32_t target;} c3_sched_entry_address_t;
typedef struct {
 c3_sched_entry_address_t core[C3_SCHED_ROUTE_IMAGE_REQUIRED];
 c3_sched_entry_address_t programmer[C3_SCHED_ENTRY_PROGRAMMER_COUNT];
 uint8_t core_count,programmer_count;
} c3_sched_entry_catalog_t;
bool c3_sched_entry_catalog_complete(const c3_sched_entry_catalog_t *);
/* Decode a caller-stabilized complete633-word table into expected addresses.
 * Output is disjoint/aligned and untouched on failure. This only extracts raw
 * targets; it authenticates neither capture provenance nor callable contracts. */
bool c3_sched_entry_catalog_decode(const uint32_t *,size_t,c3_sched_entry_catalog_t *);
/* Default-OFF TASK-only collection of actual target addresses from every native
 * group. Each group must be enabled. All output staged until all targets pass.
 * No native table read/write, callback, clock, timer or binding occurs. Returned
 * addresses may not yet be bound; never install on this result alone. Caller
 * supplies distinct ordinary DRAM output, not native table/global storage. */
bool c3_sched_entry_catalog_native_collect(c3_sched_entry_catalog_t *);
/* Task-only discovery for the pinned ROM profile. This reads the hook bytes
 * and preserves its address. A matching catalog does not qualify activation. */
bool c3_sched_entry_catalog_native_collect_rom(c3_sched_entry_catalog_t *,
 const c3_sched_entry_catalog_t *original);
