#pragma once
#include <stdint.h>
/* Values/signatures from local public NimBLE ble_hs.h/ble_gap.h. */
#define BLE_HS_EALREADY 2
#define BLE_HS_ENOTCONN 7
int ble_gap_disc_active(void);
int ble_gap_disc_cancel(void);
int ble_gap_periodic_adv_sync_create_cancel(void);
int ble_gap_periodic_adv_sync_terminate(uint16_t handle);
