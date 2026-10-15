#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "c3_native_iso_contract.h"
#include "c3_native_receiver_stats.h"
/* Reusable attachment to the existing C3 receiver owner task. Uses real native
 * init/channel types but does not initialize NimBLE or stock ISO host pools.
 * Attach before discovery; init info is copied (only callback retained).
 * If official common_init registered GAP first, attach requires identical
 * callback/owner and detach preserves common registration across sessions.
 * Otherwise attach/detach retain legacy session-scoped GAP registration.
 * Channel/QoS/ops must remain valid until successful detach. Same normal-task
 * owner performs all dispatch and detach. Existing receiver handles radio
 * start/retirement; detach is permitted only after clean retirement (IDLE or a
 * queued next START_PENDING), not while acquiring/receiving/stopping/failed.
 * Callback payloads are private borrowed copies; never retain or free them. */
esp_err_t c3_native_receiver_attach(const esp_ble_iso_init_info_t *info,
                                    esp_ble_iso_chan_t *channel);
/* Begin discovery ownership without a channel; requires common_init. The
 * application selects its channel later through official big_sync. */
esp_err_t c3_native_receiver_prepare(const esp_ble_iso_init_info_t *info);
esp_err_t c3_native_receiver_detach(void);

/* Component capability query, not an Espressif API extension. Reports this
 * build's admitted subset; successful admission is not interoperability proof.
 * May be called before attach. No allocation or controller access. */
typedef struct {
    uint16_t max_sdu_bytes;
    uint16_t long_pdu_min_subinterval_us;
    uint8_t max_bis, max_channels, phy, num_subevents;
    bool encrypted, framed, timing_diagnostic;
} c3_native_receiver_capabilities_t;
esp_err_t c3_native_receiver_get_capabilities(c3_native_receiver_capabilities_t *out);

/* Application-owned, fixed RX-only profile: one BIS, 2M,200-byte SDU capacity, NSE3.
 * Address-stable storage: do not copy/move after init (members point within it).
 * Constructor copies ops/init callback values; no source pointer retained.
 * Initialize only while IDLE/unattached. max_pdu0 is unspecified; capacities1..251 are admitted
 * subject to selected SDU fit before radio setup. Radio discovery/transport configuration remains backend
 * work, and successful construction does not establish sync or start scanning. */
typedef struct {
    esp_ble_iso_chan_io_qos_t rx;
    esp_ble_iso_chan_qos_t qos;
    esp_ble_iso_chan_ops_t ops;
    esp_ble_iso_chan_t channel;
    esp_ble_iso_init_info_t info;
} c3_native_receiver_application_t;
esp_err_t c3_native_receiver_application_init(c3_native_receiver_application_t *application,
    bt_le_gap_app_cb gap_callback,const esp_ble_iso_chan_ops_t *ops,uint16_t max_pdu);

#include "c3_bis_receiver.h"
#include "c3_biginfo.h"
/* Backend session operations, same normal-task owner as attach. Announcement
 * reports verified BIGInfo; request_sync publishes its verified PA handle.
 * These do not independently acquire PA or program the radio. Output BIG is
 * committed only on success. Call poll regularly to service foreign requests. */
esp_err_t c3_native_receiver_announcement(uint16_t handle,const c3_biginfo_t *info);
esp_err_t c3_native_receiver_request_sync(uint16_t handle,esp_ble_iso_big_t **big);
esp_err_t c3_native_receiver_configure(const c3_biginfo_t *info);
esp_err_t c3_native_receiver_frame(const c3_bis_receiver_frame_t *frame);
esp_err_t c3_native_receiver_poll(int64_t now_us);
/* Backend owner-only session supervision value. Uses accepted native BIG
 * timeout; before acceptance uses build fallback. Foreign callers receive0. */
uint32_t c3_native_receiver_timeout_ms(void);
/* Owner service classifies expected sync/silence expiry separately from an API
 * failure. Expiry already requests radio retirement; disconnected callback waits
 * for confirmed cleanup. poll_rc retains raw status; no automatic teardown. */
typedef struct { esp_err_t poll_rc; bool retirement_pending; }
    c3_native_receiver_service_t;
esp_err_t c3_native_receiver_service(int64_t now_us,c3_native_receiver_service_t *);
esp_err_t c3_native_receiver_disconnected(uint8_t reason);
/* Backend owner retirement after confirmed radio/worker cleanup. False retains
 * attachment without delivering disconnected. Successful completion then
 * detaches; failure retains any remaining ownership for analysis. */
esp_err_t c3_native_receiver_retire(bool radio_clean,uint8_t reason);

#include "c3_bis_dual.h"
/* Owner task: construct paired borrowed views, deliver both official channels
 * (a usable channel first to establish sync), and optionally return views for
 * task-side playback. Pair storage must outlive callbacks and view use.
 * ESP_OK admits the pair; callbacks still depend on enabled receive paths. */
esp_err_t c3_native_receiver_pair(const c3_bis_dual_pair_t *,const c3_bis_timing_t *,
    c3_bis_receiver_frame_t views[2]);

/* Read-only normal-task ownership admission; no controller access. */
bool c3_native_receiver_owned(void);
