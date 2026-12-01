#ifndef C3_LLCP_TX_ROUTE_H
#define C3_LLCP_TX_ROUTE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Decode only the instruction pattern recovered from controller 51d9dfd.
 * Output is an address value, never dereferenced by this helper. */
bool c3_llcp_tx_route_table(const void *code, size_t size, uint32_t *address);
#endif
