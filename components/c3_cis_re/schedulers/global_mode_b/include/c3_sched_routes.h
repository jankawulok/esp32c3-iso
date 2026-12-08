#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "c3_sched_route_image.h"
#include "c3_sched_aux_publication.h"
#include "c3_sched_rt_clock.h"
#define C3_SCHED_ROUTE_COUNT 46u
/* Pinned C3 IP-table relocation positions, not a C native table layout. */
extern const uint16_t c3_sched_route_offsets[C3_SCHED_ROUTE_COUNT];
typedef struct {
 uint32_t targets[C3_SCHED_ROUTE_COUNT];
 uint32_t timer_setter;
 uintptr_t ip_table,modules_table;
} c3_sched_routes_t;
/* Decode caller-stabilized C3 32-bit table snapshots. No calls or writes. */
bool c3_sched_routes_decode(const uint32_t *,size_t,const uint32_t *,size_t,c3_sched_routes_t *);
/* Optional task-only advisory capture; false when disabled. This does not prove
 * callback quiescence, reachability, safe patching or timer ownership. */
bool c3_sched_routes_capture(c3_sched_routes_t *);
typedef struct {
 uintptr_t ip_table;
 c3_sched_route_image_t image;
} c3_sched_route_capture_t;
/* Default-OFF task-only advisory full633-word capture, double-sampled under
 * local exclusion with pointer recheck. Copies opaque trailing words too.
 * Caller supplies disjoint ordinary DRAM. Failure preserves output. No native
 * mutation, call, timer ownership, producer freeze or safe-handoff proof.
 * Uses preallocated scratch only when ROUTE_SNAPSHOT is enabled. */
bool c3_sched_route_table_capture(c3_sched_route_capture_t *);

/* Read-only task diagnostic for the pinned programmer queue index bytes.
 * A zero count is advisory and grants no ownership or retirement permission. */
bool c3_sched_program_indices_capture(uint8_t out[3]);
/* Raw BLE IRQ status. Caller holds startup exclusion with modem sleep off.
 * UINT32_MAX indicates the disabled diagnostic build. */
uint32_t c3_sched_startup_ble_irq_status(void);
/* Task diagnostic under caller-held startup exclusion with modem sleep off.
 * Returns stable raw control words, without assigning ownership semantics. */
bool c3_sched_startup_program_controls(uint16_t out[16]);
/* Startup diagnostic under caller-held exclusion. Stable raw arbiter,
 * alarm and planner roots in 5/2/2 order. Output unchanged on refusal. */
bool c3_sched_startup_roots(uint32_t out[9]);

typedef struct {
 uint8_t arbiter[20];
 c3_sched_aux_image_t auxiliary;
} c3_sched_startup_image_t;
/* Capture the pinned publication regions twice. Caller keeps the controller
 * awake and holds exclusion across the observation. Refusal preserves output.
 * The snapshot alone does not establish producer or pointer lifetime. */
bool c3_sched_startup_image_capture(c3_sched_startup_image_t *);
/* Bootstrap verify_images callback. Assumes the same caller-held exclusion
 * as capture. Context is unused. Compares fields without padding bytes. */
bool c3_sched_startup_image_verify(void *,const uint8_t roots[20],const c3_sched_aux_image_t *);

/* Read-only clock route witness under caller-held startup exclusion. */
bool c3_sched_startup_clock_routes(c3_sched_clock_routes_t *);
