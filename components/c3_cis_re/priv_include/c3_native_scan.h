#pragma once
#include "c3_native_iso_contract.h"
#include "host/ble_gap.h"
/* Restricted native parameter adapter, not the public host scan implementation.
 * One existing acquisition owner serializes start/stop. 1M only, unlimited scan,
 * no native options; duplicate filtering is an explicit NimBLE policy argument.
 * Returns NimBLE status; validation performs no controller access. */
int c3_native_scan_validate(const struct bt_le_scan_param *param);
int c3_native_scan_start(const struct bt_le_scan_param *param,
                        uint8_t own_addr_type, bool duplicates,
                        ble_gap_event_fn *callback);
int c3_native_scan_stop(void);
