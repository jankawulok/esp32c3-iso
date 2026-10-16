#pragma once
#include "c3_native_iso_contract.h"
#include "c3_bis_receiver.h"
/* Owner-task-only borrowed channel, with local native lifecycle callbacks.
 * No stock host pool registration. Unbind after dispatch stops. TS is set only
 * for an admitted controller synchronization reference.
 * NULL channel starts unbound; owner big_sync supplies it after PA publication.
 * Foreign-task channel selection in unbound mode remains unsupported. */
esp_err_t c3_native_iso_relay_bind(esp_ble_iso_chan_t *channel);
/* Owner-only borrowed channel, NULL before application BIG request. */
esp_ble_iso_chan_t *c3_native_iso_relay_channel(void);
/* Owner-only cold admission: accepted BIG pending, no connected/configured path. */
bool c3_native_iso_relay_prepare_ready(void);
/* Owner-only start admission: pending BIG with configured transport, not connected. */
bool c3_native_iso_relay_start_ready(void);
uint8_t c3_native_iso_relay_bis_index(void);
void c3_native_iso_relay_unbind(void);
void c3_native_iso_relay_frame(const c3_bis_receiver_frame_t *frame);
#include "c3_biginfo.h"
/* Owner-only read-only transport/capacity admission; no backing writes or
 * connection publication. Call before preparing radio state. */
esp_err_t c3_native_iso_relay_check_transport(const c3_biginfo_t *info);
esp_err_t c3_native_iso_relay_configure(const c3_biginfo_t *info);
esp_err_t c3_native_iso_relay_connected(void);
void c3_native_iso_relay_disconnected(uint8_t reason);
/* Owner publishes a verified active PA snapshot before handoff. Native BIG sync
 * accepts only this handle/channel; it does not launch an independent scan.
 * Foreign normal-task BIG sync waits up to100ms for owner poll acceptance;
 * caller must retain channel/QoS/callback objects until disconnect/unbind. */
void c3_native_iso_relay_publish_sync(uint16_t handle);

/* Poll with ESP timer microseconds on owner task; no callback before cleanup. */
esp_err_t c3_native_iso_relay_poll(int64_t now_us);

/* Owner-only diagnostic query; not a native API or controller ABI. */
bool c3_native_iso_relay_path_enabled(void);

/* Owner-only accepted BIG_Sync_Timeout in milliseconds. Before acceptance,
 * returns build fallback; foreign callers get0. Backend silence policy must
 * use this value instead of imposing its shorter build-time timeout. */
uint32_t c3_native_iso_relay_timeout_ms(void);

/* Qualified BASE bounds actual SDU, which may be smaller than advertised
 * transport maximum. Caller must use the admitted profile's sdu_bytes. */
esp_err_t c3_native_iso_relay_check_transport_size(const c3_biginfo_t *,uint16_t);
esp_err_t c3_native_iso_relay_configure_size(const c3_biginfo_t *,uint16_t);

unsigned c3_native_iso_relay_channel_count(void);
void c3_native_iso_relay_frame_bis(uint8_t,const c3_bis_receiver_frame_t *);

/* Component task-ownership query; independent of timeout policy/channel binding. */
bool c3_native_iso_relay_owner_ready(void);
