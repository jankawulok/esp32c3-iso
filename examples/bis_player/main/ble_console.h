#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef void (*ble_console_status_cb_t)(void);

#if C3_SAMPLE_BLE_CONSOLE
#include "host/ble_hs.h"
extern const struct ble_gatt_svc_def ble_console_gatt_svcs[];
void ble_console_init(ble_console_status_cb_t status_cb);
void ble_console_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void ble_console_on_connect(uint16_t conn_handle);
void ble_console_on_disconnect(void);
void ble_console_on_mtu(uint16_t mtu);
void ble_console_on_subscribe(uint16_t attr_handle, bool cur_notify);
void ble_console_poll(uint16_t conn_handle);
#else
static inline void ble_console_init(ble_console_status_cb_t status_cb) { (void)status_cb; }
static inline void ble_console_printf(const char *fmt, ...) { (void)fmt; }
static inline void ble_console_on_connect(uint16_t conn_handle) { (void)conn_handle; }
static inline void ble_console_on_disconnect(void) {}
static inline void ble_console_on_mtu(uint16_t mtu) { (void)mtu; }
static inline void ble_console_on_subscribe(uint16_t attr_handle, bool cur_notify) {
    (void)attr_handle;
    (void)cur_notify;
}
static inline void ble_console_poll(uint16_t conn_handle) { (void)conn_handle; }
#endif
