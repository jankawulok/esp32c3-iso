#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
struct ble_gap_event;
/* One serialized NimBLE host producer, registering owner consumer. Native
 * ISO headers and event translation stay inside the component. Extended reports
 * must be complete and periodic-capable; fragmented ones return NOT_SUPPORTED. */
esp_err_t c3_native_gap_nimble_queue_pa(const struct ble_gap_event *event);
bool c3_native_gap_nimble_drain_pa(void);

/* Existing acquisition policy through the restricted native scan adapter.
 * Native declarations remain inside this component. Returns NimBLE status. */
typedef int c3_native_scan_callback(struct ble_gap_event *event, void *arg);
int c3_native_gap_scan_start(uint8_t own_addr_type, bool duplicates,
                             c3_native_scan_callback *callback);
int c3_native_gap_scan_stop(void);
