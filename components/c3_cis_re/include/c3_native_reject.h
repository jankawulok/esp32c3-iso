#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component evidence, NOT a native layout. Only the backend reads hardware.
 * Qualified solely for the pinned C3 fixed-time ROM late path. */
#define C3_NATIVE_ROM_INSERT_ENTRY UINT32_C(0x40001500)
#define C3_NATIVE_ROM_CLOCK_ENTRY UINT32_C(0x400014b4)
#define C3_NATIVE_ROM_INSERT_SIG UINT64_C(0xa32a43332d035b42)
typedef struct {
    uint64_t signature;
    uint32_t coarse,fine,table,modules,time_get,entry,env[5],queue,node[33];
} c3_native_insert_observation_t;
typedef struct {
    c3_native_insert_observation_t before,after;
    uint32_t status,calls,accepted,expected_entry,delay;
} c3_native_reject_evidence_t;
/* Does not remove anything. Requires independent capture under controller
 * serialization, and the statically recovered ordinary early-return path. */
bool c3_native_late_reject_proven(const c3_native_reject_evidence_t *);
