#include "ble_console.h"

#if C3_SAMPLE_BLE_CONSOLE

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "services/gatt/ble_svc_gatt.h"

/* Standard Nordic UART Service (NUS) 128-bit UUIDs (little-endian byte order):
 * Service: 6E400001-B5A3-F393-E0A9-E50E24DCCA9E
 * RX:      6E400002-B5A3-F393-E0A9-E50E24DCCA9E (central -> C3 write)
 * TX:      6E400003-B5A3-F393-E0A9-E50E24DCCA9E (C3 -> central notify)
 */
static const ble_uuid128_t s_nus_svc_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t s_nus_rx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t s_nus_tx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

#define BLE_CONSOLE_RING_SIZE 4096u
#define BLE_CONSOLE_FMT_SIZE  192u
#define BLE_CONSOLE_CMD_SIZE  64u

static uint8_t s_ring[BLE_CONSOLE_RING_SIZE];
static uint32_t s_write_seq;
static uint32_t s_tx_seq;
static portMUX_TYPE s_ring_mux = portMUX_INITIALIZER_UNLOCKED;

static char s_fmt_buf[BLE_CONSOLE_FMT_SIZE];
static StaticSemaphore_t s_fmt_mtx_buf;
static SemaphoreHandle_t s_fmt_mtx;

static char s_cmd_buf[BLE_CONSOLE_CMD_SIZE];
static size_t s_cmd_len;
static atomic_bool s_cmd_ready;
static atomic_bool s_welcome_pending;

static uint16_t s_tx_val_handle;
static atomic_uint s_mtu = 23u;
static atomic_bool s_subscribed;
static bool s_watch;
static unsigned s_watch_ticks;
static unsigned s_tx_cooldown;

static vprintf_like_t s_orig_vprintf;
static ble_console_status_cb_t s_status_cb;

static void ring_append_bytes(const char *data, size_t len)
{
    if (!data || !len) {
        return;
    }
    if (len > BLE_CONSOLE_RING_SIZE) {
        data += (len - BLE_CONSOLE_RING_SIZE);
        len = BLE_CONSOLE_RING_SIZE;
    }
    portENTER_CRITICAL(&s_ring_mux);
    for (size_t i = 0u; i < len; ++i) {
        s_ring[(s_write_seq + (uint32_t)i) % BLE_CONSOLE_RING_SIZE] = (uint8_t)data[i];
    }
    s_write_seq += (uint32_t)len;
    if ((uint32_t)(s_write_seq - s_tx_seq) > BLE_CONSOLE_RING_SIZE) {
        s_tx_seq = s_write_seq - BLE_CONSOLE_RING_SIZE;
    }
    portEXIT_CRITICAL(&s_ring_mux);
}

static void format_to_ring(const char *fmt, va_list ap)
{
    if (!s_fmt_mtx || xPortInIsrContext()) {
        return;
    }
    if (xSemaphoreTake(s_fmt_mtx, 0) != pdTRUE) {
        return;
    }
    int n = vsnprintf(s_fmt_buf, sizeof(s_fmt_buf), fmt, ap);
    if (n > 0) {
        size_t len = (size_t)n;
        if (len >= sizeof(s_fmt_buf)) {
            len = sizeof(s_fmt_buf) - 1u;
        }
        ring_append_bytes(s_fmt_buf, len);
    }
    xSemaphoreGive(s_fmt_mtx);
}

static int ble_console_vprintf(const char *fmt, va_list ap)
{
    va_list copy;
    va_copy(copy, ap);
    format_to_ring(fmt, copy);
    va_end(copy);
    if (s_orig_vprintf) {
        return s_orig_vprintf(fmt, ap);
    }
    return 0;
}

void ble_console_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    format_to_ring(fmt, ap);
    va_end(ap);
}

static int nus_gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return 0;
    }
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (atomic_load_explicit(&s_cmd_ready, memory_order_acquire)) {
        return 0;
    }
    uint8_t chunk[BLE_CONSOLE_CMD_SIZE];
    uint16_t len = 0u;
    int rc = ble_hs_mbuf_to_flat(ctxt->om, chunk, sizeof(chunk) - 1u, &len);
    if (rc != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    for (uint16_t i = 0u; i < len; ++i) {
        char ch = (char)chunk[i];
        if (ch == '\r' || ch == '\n') {
            if (s_cmd_len > 0u) {
                s_cmd_buf[s_cmd_len] = '\0';
                atomic_store_explicit(&s_cmd_ready, true, memory_order_release);
                break;
            }
        } else if (s_cmd_len < sizeof(s_cmd_buf) - 1u) {
            s_cmd_buf[s_cmd_len++] = ch;
        }
    }
    return 0;
}

const struct ble_gatt_svc_def ble_console_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_nus_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_nus_rx_uuid.u,
                .access_cb = nus_gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &s_nus_tx_uuid.u,
                .access_cb = nus_gatt_access,
                .val_handle = &s_tx_val_handle,
                .flags = BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

void ble_console_init(ble_console_status_cb_t status_cb)
{
    s_status_cb = status_cb;
    if (!s_fmt_mtx) {
        s_fmt_mtx = xSemaphoreCreateMutexStatic(&s_fmt_mtx_buf);
    }
    if (!s_orig_vprintf) {
        s_orig_vprintf = esp_log_set_vprintf(ble_console_vprintf);
    }
}

void ble_console_on_connect(uint16_t conn_handle)
{
    (void)conn_handle;
    atomic_store_explicit(&s_mtu, 23u, memory_order_relaxed);
    atomic_store_explicit(&s_subscribed, false, memory_order_release);
    atomic_store_explicit(&s_welcome_pending, false, memory_order_release);
    s_watch = false;
    s_watch_ticks = 0u;
    s_tx_cooldown = 0u;
    s_cmd_len = 0u;
    atomic_store_explicit(&s_cmd_ready, false, memory_order_release);
}

void ble_console_on_disconnect(void)
{
    atomic_store_explicit(&s_subscribed, false, memory_order_release);
    atomic_store_explicit(&s_welcome_pending, false, memory_order_release);
    atomic_store_explicit(&s_mtu, 23u, memory_order_relaxed);
    s_watch = false;
    s_watch_ticks = 0u;
    s_tx_cooldown = 0u;
}

void ble_console_on_mtu(uint16_t mtu)
{
    if (mtu >= 23u) {
        atomic_store_explicit(&s_mtu, (unsigned)mtu, memory_order_relaxed);
    }
}

void ble_console_on_subscribe(uint16_t attr_handle, bool cur_notify)
{
    if (attr_handle != s_tx_val_handle) {
        return;
    }
    bool was = atomic_exchange_explicit(&s_subscribed, cur_notify, memory_order_acq_rel);
    if (cur_notify && !was) {
        portENTER_CRITICAL(&s_ring_mux);
        s_tx_seq = (s_write_seq > 384u)
            ? (s_write_seq - 384u) : 0u;
        portEXIT_CRITICAL(&s_ring_mux);
        s_tx_cooldown = 10u;
        atomic_store_explicit(&s_welcome_pending, true, memory_order_release);
    } else if (!cur_notify) {
        s_watch = false;
        atomic_store_explicit(&s_welcome_pending, false, memory_order_release);
    }
}

static void handle_command(const char *cmd)
{
    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        ble_console_printf("cmds: help | status | watch | dump | clear\n");
    } else if (strcmp(cmd, "status") == 0) {
        if (s_status_cb) {
            s_status_cb();
        }
    } else if (strcmp(cmd, "watch") == 0) {
        s_watch = !s_watch;
        s_watch_ticks = 0u;
        ble_console_printf("watch=%s\n", s_watch ? "ON (5s)" : "OFF");
        if (s_watch && s_status_cb) {
            s_status_cb();
        }
    } else if (strcmp(cmd, "dump") == 0) {
        portENTER_CRITICAL(&s_ring_mux);
        s_tx_seq = (s_write_seq > BLE_CONSOLE_RING_SIZE)
            ? (s_write_seq - BLE_CONSOLE_RING_SIZE) : 0u;
        portEXIT_CRITICAL(&s_ring_mux);
    } else if (strcmp(cmd, "clear") == 0) {
        portENTER_CRITICAL(&s_ring_mux);
        s_tx_seq = s_write_seq;
        portEXIT_CRITICAL(&s_ring_mux);
        ble_console_printf("[cleared]\n");
    } else {
        ble_console_printf("unknown '%s' (try: help)\n", cmd);
    }
}

void ble_console_poll(uint16_t conn_handle)
{
    if (atomic_load_explicit(&s_cmd_ready, memory_order_acquire)) {
        char local_cmd[BLE_CONSOLE_CMD_SIZE];
        memcpy(local_cmd, s_cmd_buf, sizeof(local_cmd));
        s_cmd_len = 0u;
        atomic_store_explicit(&s_cmd_ready, false, memory_order_release);
        handle_command(local_cmd);
    }

    if (conn_handle == BLE_HS_CONN_HANDLE_NONE ||
        !atomic_load_explicit(&s_subscribed, memory_order_acquire)) {
        return;
    }

    if (atomic_exchange_explicit(&s_welcome_pending, false, memory_order_acq_rel)) {
        ble_console_printf("\r\n[C3-BIS] BLE console connected (type 'help' or 'status')\r\n");
        if (s_status_cb) {
            s_status_cb();
        }
    }

    if (s_watch && ++s_watch_ticks >= 100u) {
        s_watch_ticks = 0u;
        if (s_status_cb) {
            s_status_cb();
        }
    }

    if (s_tx_cooldown > 0u) {
        --s_tx_cooldown;
        return;
    }

#define BLE_CONSOLE_MAX_CHUNK 40u
    static uint8_t tx_buf[BLE_CONSOLE_MAX_CHUNK];
    unsigned mtu = atomic_load_explicit(&s_mtu, memory_order_relaxed);
    size_t max_chunk = (mtu > 3u) ? (size_t)(mtu - 3u) : 20u;
    if (max_chunk > sizeof(tx_buf)) {
        max_chunk = sizeof(tx_buf);
    }

    size_t chunk_len = 0u;
    uint32_t snap_tx_seq = 0u;
    portENTER_CRITICAL(&s_ring_mux);
    if ((uint32_t)(s_write_seq - s_tx_seq) > BLE_CONSOLE_RING_SIZE) {
        s_tx_seq = s_write_seq - BLE_CONSOLE_RING_SIZE;
    }
    uint32_t avail = s_write_seq - s_tx_seq;
    if (avail > 0u) {
        chunk_len = (avail > max_chunk) ? max_chunk : (size_t)avail;
        snap_tx_seq = s_tx_seq;
        for (size_t i = 0u; i < chunk_len; ++i) {
            tx_buf[i] = s_ring[(snap_tx_seq + (uint32_t)i) % BLE_CONSOLE_RING_SIZE];
        }
    }
    portEXIT_CRITICAL(&s_ring_mux);

    if (chunk_len == 0u) {
        return;
    }

    struct os_mbuf *om = ble_hs_mbuf_from_flat(tx_buf, (uint16_t)chunk_len);
    if (!om) {
        return;
    }
    int rc = ble_gatts_notify_custom(conn_handle, s_tx_val_handle, om);
    if (rc == 0) {
        s_tx_cooldown = 6u;
        portENTER_CRITICAL(&s_ring_mux);
        s_tx_seq = snap_tx_seq + (uint32_t)chunk_len;
        if ((uint32_t)(s_write_seq - s_tx_seq) > BLE_CONSOLE_RING_SIZE) {
            s_tx_seq = s_write_seq - BLE_CONSOLE_RING_SIZE;
        }
        portEXIT_CRITICAL(&s_ring_mux);
    }
}

#endif
