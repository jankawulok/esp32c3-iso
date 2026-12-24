#include "esp_ieee802154.h"
#include "c3_i154_radio.h"
#include <string.h>

esp_err_t esp_ieee802154_enable(void)
{
    return c3_i154_radio_enable();
}

esp_err_t esp_ieee802154_disable(void)
{
    return c3_i154_radio_disable();
}

uint8_t esp_ieee802154_get_channel(void)
{
    return c3_i154_radio_mac()->channel;
}

esp_err_t esp_ieee802154_set_channel(uint8_t channel)
{
    if (channel < 11u || channel > 26u) {
        return ESP_ERR_INVALID_ARG;
    }
    if (c3_i154_channel_to_ble_chnl(channel) < 0) {
        /* Odd channels (+1 MHz RFPLL shift) not yet qualified on C3. */
        return ESP_ERR_NOT_SUPPORTED;
    }
    c3_i154_radio_mac()->channel = channel;
    return ESP_OK;
}

int8_t esp_ieee802154_get_txpower(void)
{
    c3_i154_mac_t *mac = c3_i154_radio_mac();
    uint8_t idx = (mac->channel >= 11u && mac->channel <= 26u)
                    ? (uint8_t)(mac->channel - 11u)
                    : 0u;
    return mac->txpower_table[idx];
}

esp_err_t esp_ieee802154_set_txpower(int8_t power)
{
    c3_i154_mac_t *mac = c3_i154_radio_mac();
    for (unsigned i = 0u; i < 16u; ++i) {
        mac->txpower_table[i] = power;
    }
    return ESP_OK;
}

esp_err_t esp_ieee802154_set_power_table(esp_ieee802154_txpower_table_t power_table)
{
    c3_i154_mac_t *mac = c3_i154_radio_mac();
    memcpy(mac->txpower_table, power_table.channel, sizeof(mac->txpower_table));
    return ESP_OK;
}

esp_err_t esp_ieee802154_get_power_table(esp_ieee802154_txpower_table_t *out_power_table)
{
    if (!out_power_table) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out_power_table->channel, c3_i154_radio_mac()->txpower_table,
           sizeof(out_power_table->channel));
    return ESP_OK;
}

esp_err_t esp_ieee802154_set_power_with_channel(uint8_t channel, int8_t power)
{
    if (channel < 11u || channel > 26u) {
        return ESP_ERR_INVALID_ARG;
    }
    c3_i154_radio_mac()->txpower_table[channel - 11u] = power;
    return ESP_OK;
}

esp_err_t esp_ieee802154_get_power_with_channel(uint8_t channel, int8_t *out_power)
{
    if (!out_power || channel < 11u || channel > 26u) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_power = c3_i154_radio_mac()->txpower_table[channel - 11u];
    return ESP_OK;
}

bool esp_ieee802154_get_promiscuous(void)
{
    return c3_i154_radio_mac()->promiscuous;
}

esp_err_t esp_ieee802154_set_promiscuous(bool enable)
{
    c3_i154_radio_mac()->promiscuous = enable;
    return ESP_OK;
}

esp_ieee802154_state_t esp_ieee802154_get_state(void)
{
    return c3_i154_radio_get_state();
}

esp_err_t esp_ieee802154_sleep(void)
{
    return c3_i154_radio_sleep();
}

esp_err_t esp_ieee802154_receive(void)
{
    return c3_i154_radio_receive();
}

esp_err_t esp_ieee802154_transmit(const uint8_t *frame, bool cca)
{
    return c3_i154_radio_transmit(frame, cca);
}

esp_err_t esp_ieee802154_set_ack_timeout(uint32_t timeout)
{
    c3_i154_radio_mac()->ack_timeout_us = timeout;
    return ESP_OK;
}

uint32_t esp_ieee802154_get_ack_timeout(void)
{
    return c3_i154_radio_mac()->ack_timeout_us;
}

uint16_t esp_ieee802154_get_panid(void)
{
    return c3_i154_radio_mac()->panid;
}

esp_err_t esp_ieee802154_set_panid(uint16_t panid)
{
    c3_i154_radio_mac()->panid = panid;
    return ESP_OK;
}

uint16_t esp_ieee802154_get_short_address(void)
{
    return c3_i154_radio_mac()->short_addr;
}

esp_err_t esp_ieee802154_set_short_address(uint16_t short_address)
{
    c3_i154_radio_mac()->short_addr = short_address;
    return ESP_OK;
}

esp_err_t esp_ieee802154_get_extended_address(uint8_t *ext_addr)
{
    if (!ext_addr) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(ext_addr, c3_i154_radio_mac()->ext_addr, 8u);
    return ESP_OK;
}

esp_err_t esp_ieee802154_set_extended_address(const uint8_t *ext_addr)
{
    if (!ext_addr) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(c3_i154_radio_mac()->ext_addr, ext_addr, 8u);
    return ESP_OK;
}

bool esp_ieee802154_get_coordinator(void)
{
    return c3_i154_radio_mac()->coordinator;
}

esp_err_t esp_ieee802154_set_coordinator(bool enable)
{
    c3_i154_radio_mac()->coordinator = enable;
    return ESP_OK;
}

esp_ieee802154_pending_mode_t esp_ieee802154_get_pending_mode(void)
{
    return (esp_ieee802154_pending_mode_t)c3_i154_radio_mac()->pending_mode;
}

esp_err_t esp_ieee802154_set_pending_mode(esp_ieee802154_pending_mode_t pending_mode)
{
    c3_i154_radio_mac()->pending_mode = (uint8_t)pending_mode;
    return ESP_OK;
}

esp_err_t esp_ieee802154_add_pending_addr(const uint8_t *addr, bool is_short)
{
    int rc = c3_i154_mac_add_pending(c3_i154_radio_mac(), addr, is_short);
    if (rc == 0) return ESP_OK;
    if (rc == -1) return ESP_ERR_INVALID_ARG;
    return ESP_ERR_NO_MEM;
}

esp_err_t esp_ieee802154_clear_pending_addr(const uint8_t *addr, bool is_short)
{
    int rc = c3_i154_mac_clear_pending(c3_i154_radio_mac(), addr, is_short);
    if (rc == 0) return ESP_OK;
    if (rc == -1) return ESP_ERR_INVALID_ARG;
    return ESP_ERR_NOT_FOUND;
}

esp_err_t esp_ieee802154_reset_pending_table(bool is_short)
{
    c3_i154_mac_reset_pending(c3_i154_radio_mac(), is_short);
    return ESP_OK;
}

int8_t esp_ieee802154_get_cca_threshold(void)
{
    return c3_i154_radio_mac()->cca_threshold_dbm;
}

esp_err_t esp_ieee802154_set_cca_threshold(int8_t cca_threshold)
{
    c3_i154_radio_mac()->cca_threshold_dbm = cca_threshold;
    return ESP_OK;
}

esp_ieee802154_cca_mode_t esp_ieee802154_get_cca_mode(void)
{
    return (esp_ieee802154_cca_mode_t)c3_i154_radio_mac()->cca_mode;
}

esp_err_t esp_ieee802154_set_cca_mode(esp_ieee802154_cca_mode_t cca_mode)
{
    c3_i154_radio_mac()->cca_mode = (uint8_t)cca_mode;
    return ESP_OK;
}

esp_err_t esp_ieee802154_set_rx_when_idle(bool enable)
{
    c3_i154_radio_mac()->rx_when_idle = enable;
    return ESP_OK;
}

bool esp_ieee802154_get_rx_when_idle(void)
{
    return c3_i154_radio_mac()->rx_when_idle;
}

esp_err_t esp_ieee802154_energy_detect(uint32_t duration)
{
    return c3_i154_radio_energy_detect(duration);
}

esp_err_t esp_ieee802154_receive_handle_done(const uint8_t *frame)
{
    return c3_i154_radio_receive_handle_done(frame);
}

int8_t esp_ieee802154_get_recent_rssi(void)
{
    return c3_i154_radio_mac()->recent_rssi;
}

uint8_t esp_ieee802154_get_recent_lqi(void)
{
    return c3_i154_radio_mac()->recent_lqi;
}

esp_err_t esp_ieee802154_event_callback_list_register(esp_ieee802154_event_cb_list_t cb_list)
{
    return c3_i154_radio_set_cb_list(&cb_list, true);
}

esp_err_t esp_ieee802154_event_callback_list_unregister(void)
{
    return c3_i154_radio_set_cb_list(NULL, false);
}

/* Weak default event callbacks matching ESP-IDF contract. */

__attribute__((weak)) void esp_ieee802154_receive_done(uint8_t *frame, esp_ieee802154_frame_info_t *frame_info)
{
    (void)frame_info;
    if (frame) {
        (void)esp_ieee802154_receive_handle_done(frame);
    }
}

__attribute__((weak)) void esp_ieee802154_receive_sfd_done(void)
{
}

__attribute__((weak)) void esp_ieee802154_transmit_done(const uint8_t *frame,
                                                        const uint8_t *ack,
                                                        esp_ieee802154_frame_info_t *ack_frame_info)
{
    (void)frame;
    (void)ack_frame_info;
    if (ack) {
        (void)esp_ieee802154_receive_handle_done(ack);
    }
}

__attribute__((weak)) void esp_ieee802154_transmit_failed(const uint8_t *frame,
                                                          esp_ieee802154_tx_error_t error)
{
    (void)frame;
    (void)error;
}

__attribute__((weak)) void esp_ieee802154_transmit_sfd_done(uint8_t *frame)
{
    (void)frame;
}

__attribute__((weak)) void esp_ieee802154_energy_detect_done(int8_t power)
{
    (void)power;
}

__attribute__((weak)) void esp_ieee802154_receive_at_done(void)
{
}

__attribute__((weak)) esp_err_t esp_ieee802154_enh_ack_generator(uint8_t *frame,
                                                                 esp_ieee802154_frame_info_t *frame_info,
                                                                 uint8_t *enhack_frame)
{
    (void)frame;
    (void)frame_info;
    (void)enhack_frame;
    return ESP_FAIL;
}
