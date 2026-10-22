#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Diagnostic only: fixed one-shot RX, existing qualified programmer/stop ABI.
 * Prepare/cleanup are owner-task only. No descriptor/node reuse after failure. */
bool c3_acl_controller_rx_prepare(void);
bool c3_acl_controller_rx_start(uintptr_t node);
unsigned c3_acl_controller_rx_end_before(void);
void c3_acl_controller_rx_end_after(unsigned ticket);
bool c3_acl_controller_rx_cleanup(void);
void c3_acl_controller_rx_drain(void);
void c3_acl_controller_noop_rx_retired(uintptr_t node,bool clean);
