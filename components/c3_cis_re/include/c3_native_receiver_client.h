#pragma once
#include "c3_native_receiver.h"
/* One fixed client, matching the one-BIS backend. Address-stable storage and
 * application callback targets must live through clean detach. Initialize while
 * IDLE/unattached on the owner task. Callbacks run on that task; payloads borrowed.
 * Legacy default opens transparent OUTPUT path before notifying the app.
 * Disable automatic path before attachment for official-example callback setup.
 * No tasks/allocations; last_path_error reports path admission failure. */
typedef struct {
    c3_native_receiver_application_t application;
    esp_ble_iso_chan_ops_t callbacks;
    bt_le_gap_app_cb gap_callback;
    esp_err_t last_path_error;
    bool automatic_data_path;
} c3_native_receiver_client_t;
esp_err_t c3_native_receiver_client_init(c3_native_receiver_client_t *client,
    bt_le_gap_app_cb gap,const esp_ble_iso_chan_ops_t *callbacks,uint16_t max_pdu);

/* Owner-task lifecycle. Reject copied/inactive clients. Retirement requires the
 * caller's confirmed radio-clean receipt; false never mutates the attachment.
 * A path admission error retains attachment for failure analysis. */
esp_err_t c3_native_receiver_client_attach(c3_native_receiver_client_t *client);
esp_err_t c3_native_receiver_client_retire(c3_native_receiver_client_t *client,
    bool radio_clean,uint8_t reason);

/* Optional legacy adapter policy; set before attachment while IDLE. False lets
 * application connected callback call standard setup_data_path, like IDF example. */
esp_err_t c3_native_receiver_client_set_auto_path(c3_native_receiver_client_t *,bool);
