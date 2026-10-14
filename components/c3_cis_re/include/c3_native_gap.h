#pragma once
#include "c3_native_iso_contract.h"
/* Internal native-type bridge, not esp_ble_iso_common_init. Register/emit/clear
 * on one normal task. Callback receives a mutable private copy, borrowed only
 * for its duration. PA/complete extended report payload is privately copied; other pointer-bearing
 * events and recursive dispatch are unsupported. Callback must not free data. */
esp_err_t c3_native_gap_register(bt_le_gap_app_cb callback);
esp_err_t c3_native_gap_emit(const esp_ble_iso_gap_app_event_t *event);
esp_err_t c3_native_gap_clear(void);
#include "c3_biginfo.h"
/* Matches this tree's native BIGInfo report adapter: PHY retains BIGInfo's
 * raw encoding (0/1/2), not the channel QoS PHY bitfield. */
esp_err_t c3_native_gap_biginfo(uint16_t sync_handle, const c3_biginfo_t *info);
/* One serialized NimBLE host producer; one registering-task consumer.
 * PA established/lost/report and complete extended events, copied in order into eight static slots.
 * Each slot has255 payload bytes; queue copies no producer pointers. */
esp_err_t c3_native_gap_queue_pa(const esp_ble_iso_gap_app_event_t *event);
esp_err_t c3_native_gap_drain(void);
uint32_t c3_native_gap_dropped(void);

/* Optional report overflow counter. Next admitted report is marked truncated;
 * two lifecycle slots reserved. c3_native_gap_dropped remains lifecycle loss. */
uint32_t c3_native_gap_report_dropped(void);

/* Complete periodic-capable extended-advertisement queue loss. */
uint32_t c3_native_gap_scan_dropped(void);

/* Optional diagnostic for the standard void post API. Includes filtered reports
 * and queue failures; lifecycle loss remains c3_native_gap_dropped(). */
uint32_t c3_native_gap_post_failures(void);

/* Same owner/callback registration, without replacing or dispatching it. */
bool c3_native_gap_matches(bt_le_gap_app_cb callback);
