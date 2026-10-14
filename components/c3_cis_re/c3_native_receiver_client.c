#include "c3_native_receiver_client.h"
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static c3_native_receiver_client_t *active_client;
static void gap_callback(esp_ble_iso_gap_app_event_t *event)
{
    c3_native_receiver_client_t *c=active_client;
    if(c && c->gap_callback) c->gap_callback(event);
}
static void receive(esp_ble_iso_chan_t *channel,const esp_ble_iso_recv_info_t *info,
                    const uint8_t *payload,uint16_t length)
{
    c3_native_receiver_client_t *c=active_client;
    if(c && channel==&c->application.channel && c->callbacks.recv)
        c->callbacks.recv(channel,info,payload,length);
}
static void connected(esp_ble_iso_chan_t *channel)
{
    c3_native_receiver_client_t *c=active_client;
    if(!c || channel!=&c->application.channel) return;
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    if(c->automatic_data_path)
        c->last_path_error=esp_ble_iso_setup_data_path(channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path);
    if(c->callbacks.connected) c->callbacks.connected(channel);
}
static void disconnected(esp_ble_iso_chan_t *channel,uint8_t reason)
{
    c3_native_receiver_client_t *c=active_client;
    if(c && channel==&c->application.channel && c->callbacks.disconnected)
        c->callbacks.disconnected(channel,reason);
}
esp_err_t c3_native_receiver_client_init(c3_native_receiver_client_t *client,
    bt_le_gap_app_cb gap,const esp_ble_iso_chan_ops_t *callbacks,uint16_t max_pdu)
{
    if(!client || !gap || !callbacks || !callbacks->recv) return ESP_ERR_INVALID_ARG;
    /* Copy before construction, permitting a callback vector in client storage. */
    esp_ble_iso_chan_ops_t saved=*callbacks;
    const esp_ble_iso_chan_ops_t adapter={.recv=receive,.connected=connected,.disconnected=disconnected};
    esp_err_t rc=c3_native_receiver_application_init(&client->application,gap_callback,&adapter,max_pdu);
    if(rc!=ESP_OK) return rc;
    client->callbacks=saved; client->gap_callback=gap; client->last_path_error=ESP_OK;
    client->automatic_data_path=true;
    active_client=client;
    return ESP_OK;
}

static bool valid_client(const c3_native_receiver_client_t *client)
{
    return client && client==active_client &&
        client->application.channel.ops==&client->application.ops &&
        client->application.info.gap_cb==gap_callback;
}
esp_err_t c3_native_receiver_client_attach(c3_native_receiver_client_t *client)
{
    if(!valid_client(client)) return ESP_ERR_INVALID_STATE;
    return c3_native_receiver_attach(&client->application.info,&client->application.channel);
}
esp_err_t c3_native_receiver_client_retire(c3_native_receiver_client_t *client,
    bool radio_clean,uint8_t reason)
{
    if(!valid_client(client) || !radio_clean) return ESP_ERR_INVALID_STATE;
    if(client->last_path_error!=ESP_OK) return client->last_path_error;
    return c3_native_receiver_retire(radio_clean,reason);
}

esp_err_t c3_native_receiver_client_set_auto_path(c3_native_receiver_client_t *client,bool enabled)
{
    if(!valid_client(client) || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_IDLE || client->application.channel.iso)
        return ESP_ERR_INVALID_STATE;
    client->automatic_data_path=enabled;return ESP_OK;
}
