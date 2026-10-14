#include "c3_kernel_dispatch_probe.h"

#include <stdatomic.h>
#include <stdint.h>

#include "sdkconfig.h"

#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE

/* Evidence-backed C3 v0.4 map/data flow:
 * - ROM linker map places the r_modules_funcs_p pointer at 0x3fcdff88.
 * - btdm_controller_init stores the allocated 976-byte module table there.
 * - modules_funcs.o relocations identify byte offset 0x3cc as the stock
 *   r_ke_task_handler_get_overwrite entry.
 * - ke_task.o calls the getter with the message pointer in a0 and consumes
 *   its returned handler address from a0.
 * Raw helper ABI: one 32-bit message pointer in a0, one 32-bit handler
 * address/result in a0. This is intentionally not exported as a C API.
 */
#define C3_MODULES_FUNCS_P_ADDRESS UINT32_C(0x3fcdff88)
#define C3_GET_OVERWRITE_BYTE_OFFSET UINT32_C(0x3cc)
#define C3_GET_OVERWRITE_WORD_INDEX \
    (C3_GET_OVERWRITE_BYTE_OFFSET / (uint32_t)sizeof(uint32_t))
#define C3_LLCP_RX_MESSAGE_ID UINT16_C(0x020b)
#define C3_LLCP_RX_STOCK_HANDLER UINT32_C(0x400110fe)

extern void __real_ble_con_funcs_reset(void);
extern uint32_t *r_modules_funcs_p;

typedef uint32_t (*raw_get_overwrite_fn)(uint32_t message_address);

static raw_get_overwrite_fn s_stock_get_overwrite;
static _Atomic uint32_t s_installed;
static _Atomic uint32_t s_calls;
static _Atomic uint32_t s_rx020b_seen;
static _Atomic uint32_t s_rx020b_stock_override;
static _Atomic uint32_t s_rx020b_handler_match;
static _Atomic uint32_t s_rx020b_handler_mismatch;
static _Atomic uint32_t s_selected;
static _Atomic uint32_t s_delegated;
static _Atomic uint32_t s_last_dest_source;

#if CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
/*
 * The kernel dispatch callsite passes the message ID, parameter pointer,
 * destination, and source in a0-a3. The live 0x020b table record resolves to
 * ROM 0x400110fe. Preserve the stock handler's return register value.
 */
typedef uint32_t (*raw_kernel_handler_fn)(uint32_t message_id,
                                          uintptr_t parameters,
                                          uint32_t destination,
                                          uint32_t source);

static uint16_t
read_message_id(uint32_t message_address)
{
    const volatile uint8_t *message =
        (const volatile uint8_t *)(uintptr_t)message_address;

    /* The kernel getter itself reads this halfword at message + 4. */
    return (uint16_t)message[4] | ((uint16_t)message[5] << 8);
}

static uint32_t
kernel_llcp_rx_stock_delegate(uint32_t message_id, uintptr_t parameters,
                              uint32_t destination, uint32_t source)
{
    raw_kernel_handler_fn stock =
        (raw_kernel_handler_fn)(uintptr_t)C3_LLCP_RX_STOCK_HANDLER;

    atomic_store_explicit(&s_last_dest_source,
                          (destination & UINT32_C(0xffff)) |
                          ((source & UINT32_C(0xffff)) << 16),
                          memory_order_relaxed);
    (void)atomic_fetch_add_explicit(&s_delegated, 1u, memory_order_relaxed);
    return stock(message_id, parameters, destination, source);
}
#endif

static uint32_t
kernel_get_overwrite_probe(uint32_t message_address)
{
    raw_get_overwrite_fn stock = s_stock_get_overwrite;
    uint32_t selected_handler;
#if CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
    uint16_t message_id;
#endif

    if (stock == NULL) {
        return 0;
    }

    (void)atomic_fetch_add_explicit(&s_calls, 1u, memory_order_relaxed);
#if CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
    message_id = read_message_id(message_address);
#endif
    selected_handler = stock(message_address);

#if CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
    if (message_id == C3_LLCP_RX_MESSAGE_ID) {
        (void)atomic_fetch_add_explicit(&s_rx020b_seen, 1u,
                                        memory_order_relaxed);
        if (selected_handler != 0u) {
            (void)atomic_fetch_add_explicit(&s_rx020b_stock_override, 1u,
                                            memory_order_relaxed);
        }
        if (selected_handler == C3_LLCP_RX_STOCK_HANDLER) {
            (void)atomic_fetch_add_explicit(&s_rx020b_handler_match, 1u,
                                            memory_order_relaxed);
            (void)atomic_fetch_add_explicit(&s_selected, 1u,
                                            memory_order_relaxed);
            return (uint32_t)(uintptr_t)kernel_llcp_rx_stock_delegate;
        }
        (void)atomic_fetch_add_explicit(&s_rx020b_handler_mismatch, 1u,
                                        memory_order_relaxed);
    }
#endif

    return selected_handler;
}

void
__wrap_ble_con_funcs_reset(void)
{
    uint32_t *module_table;
    uint32_t current_entry;
    uint32_t wrapper_address = (uint32_t)(uintptr_t)
        kernel_get_overwrite_probe;

    /* Keep the controller's original reset-time IP-table updates intact. */
    __real_ble_con_funcs_reset();

    module_table = r_modules_funcs_p;
    if (module_table == NULL) {
        atomic_store_explicit(&s_installed, 0u, memory_order_release);
        return;
    }

    current_entry = module_table[C3_GET_OVERWRITE_WORD_INDEX];
    if (current_entry != wrapper_address) {
        s_stock_get_overwrite = (raw_get_overwrite_fn)(uintptr_t)current_entry;
    }

    if (s_stock_get_overwrite != NULL) {
        module_table[C3_GET_OVERWRITE_WORD_INDEX] = wrapper_address;
        atomic_store_explicit(&s_installed, 1u, memory_order_release);
    } else {
        atomic_store_explicit(&s_installed, 0u, memory_order_release);
    }
}

void
c3_kernel_dispatch_probe_snapshot(uint32_t *installed, uint32_t *calls,
                                  uint32_t *rx020b_seen,
                                  uint32_t *stock_override,
                                  uint32_t *handler_match,
                                  uint32_t *handler_mismatch,
                                  uint32_t *selected, uint32_t *delegated,
                                  uint32_t *last_dest_source)
{
    if (installed != NULL) {
        *installed = atomic_load_explicit(&s_installed, memory_order_acquire);
    }
    if (calls != NULL) {
        *calls = atomic_load_explicit(&s_calls, memory_order_relaxed);
    }
    if (rx020b_seen != NULL) {
        *rx020b_seen = atomic_load_explicit(&s_rx020b_seen,
                                             memory_order_relaxed);
    }
    if (stock_override != NULL) {
        *stock_override = atomic_load_explicit(&s_rx020b_stock_override,
                                                memory_order_relaxed);
    }
    if (handler_match != NULL) {
        *handler_match = atomic_load_explicit(&s_rx020b_handler_match,
                                               memory_order_relaxed);
    }
    if (handler_mismatch != NULL) {
        *handler_mismatch = atomic_load_explicit(&s_rx020b_handler_mismatch,
                                                  memory_order_relaxed);
    }
    if (selected != NULL) {
        *selected = atomic_load_explicit(&s_selected, memory_order_relaxed);
    }
    if (delegated != NULL) {
        *delegated = atomic_load_explicit(&s_delegated, memory_order_relaxed);
    }
    if (last_dest_source != NULL) {
        *last_dest_source = atomic_load_explicit(&s_last_dest_source,
                                                 memory_order_relaxed);
    }
}

#else

void
c3_kernel_dispatch_probe_snapshot(uint32_t *installed, uint32_t *calls,
                                  uint32_t *rx020b_seen,
                                  uint32_t *stock_override,
                                  uint32_t *handler_match,
                                  uint32_t *handler_mismatch,
                                  uint32_t *selected, uint32_t *delegated,
                                  uint32_t *last_dest_source)
{
    if (installed != NULL) {
        *installed = 0;
    }
    if (calls != NULL) {
        *calls = 0;
    }
    if (rx020b_seen != NULL) {
        *rx020b_seen = 0;
    }
    if (stock_override != NULL) {
        *stock_override = 0;
    }
    if (handler_match != NULL) {
        *handler_match = 0;
    }
    if (handler_mismatch != NULL) {
        *handler_mismatch = 0;
    }
    if (selected != NULL) {
        *selected = 0;
    }
    if (delegated != NULL) {
        *delegated = 0;
    }
    if (last_dest_source != NULL) {
        *last_dest_source = 0;
    }
}

#endif
