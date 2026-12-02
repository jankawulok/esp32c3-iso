#pragma once
#include <stdbool.h>
/* Task-side drain; disabled configurations compile to an empty function. */
void c3_sync_probe_drain(void);
void c3_sync_probe_set_established(bool established);

#include "c3_bis_crypto.h"
#include "c3_bis_plan.h"
/* Serialized latest accepted snapshot; task API, no controller writes. */
bool c3_sync_probe_get_bis_candidate(c3_biginfo_t *info, c3_bis_plan_t *plan);
bool c3_sync_probe_get_bis_candidate_security(c3_biginfo_t *info,
                                              c3_bis_plan_t *plan,
                                              c3_biginfo_security_t *security);
/* Raw table slot1 release observation, qualified only for this one-sync test. */
bool c3_sync_probe_activity_released(void);

/* Task-only reproduction of r_llm_no_activity's recovered raw record checks. */
bool c3_sync_probe_controller_idle(void);
void c3_sync_probe_log_manager_states(void);
/* Optional guarded diagnostic on confirmed arbiter occupancy offset+16. */
void c3_sync_probe_reserve_chain(uintptr_t candidate);

/* Component-owned trace token around the existing scheduler end wrapper. */
unsigned c3_sync_probe_end_entry(uintptr_t raw);
void c3_sync_probe_end_exit(unsigned token);

/* Snapshot-consumer task only; PA producer must be quiescent and native slot released. */
bool c3_sync_probe_reset_candidate(void);
/* Owner-task observation only. After PA release, true means the sole consumer
 * has published/retired all captured snapshots. Does not consume the ring. */
bool c3_sync_probe_snapshots_drained(void);

/* Raw read-only manager snapshot for bounded task-context diagnostics. Returns
 * count0 on invalid input/range. Not an atomic ownership/reservation receipt. */
unsigned c3_sync_probe_manager_snapshot(uint8_t states[20],uint32_t *address);

/* Read-only retained scan-config quiescence candidate, not an ownership lock. */
bool c3_sync_probe_retained_scan_idle(void);
