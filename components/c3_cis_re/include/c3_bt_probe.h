#pragma once

#include <stdint.h>

/*
 * Read-only C3 controller probe lifecycle.
 * The GAP callback only publishes the one-ACL handle; a static task performs
 * the ROM reads and a separate static task logs records from a fixed ring.
 */
void c3_bt_probe_start(void);
void c3_bt_probe_link_up(uint16_t hci_handle);
void c3_bt_probe_link_down(void);


/* Component-owned task API around the recovered a0/a1 ROM clock ABI. */
void c3_bt_probe_time_read(uint32_t *coarse, uint32_t *fine);
