#include "esp_ieee802154.h"

/*
 * Tier 2 fail-closed IEEE 802.15.4 API stubs for ESP32-C3 ECO3.
 * Kept isolated here so tools/check_ieee802154_api.py enforces exact
 * functional vs. unsupported classification.
 */

esp_err_t esp_ieee802154_receive_at(uint32_t time, uint32_t duration)
{
    (void)time;
    (void)duration;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_transmit_at(const uint8_t *frame, bool cca, uint32_t time)
{
    (void)frame;
    (void)cca;
    (void)time;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_set_transmit_security(uint8_t *frame, uint8_t *key, uint8_t *addr)
{
    (void)frame;
    (void)key;
    (void)addr;
    return ESP_ERR_NOT_SUPPORTED;
}

uint16_t esp_ieee802154_get_multipan_panid(esp_ieee802154_multipan_index_t index)
{
    (void)index;
    return 0xffffu;
}

esp_err_t esp_ieee802154_set_multipan_panid(esp_ieee802154_multipan_index_t index, uint16_t panid)
{
    (void)index;
    (void)panid;
    return ESP_ERR_NOT_SUPPORTED;
}

uint16_t esp_ieee802154_get_multipan_short_address(esp_ieee802154_multipan_index_t index)
{
    (void)index;
    return 0xffffu;
}

esp_err_t esp_ieee802154_set_multipan_short_address(esp_ieee802154_multipan_index_t index, uint16_t short_address)
{
    (void)index;
    (void)short_address;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_get_multipan_extended_address(esp_ieee802154_multipan_index_t index, uint8_t *ext_addr)
{
    (void)index;
    (void)ext_addr;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_set_multipan_extended_address(esp_ieee802154_multipan_index_t index, const uint8_t *ext_addr)
{
    (void)index;
    (void)ext_addr;
    return ESP_ERR_NOT_SUPPORTED;
}

uint8_t esp_ieee802154_get_multipan_enable(void)
{
    return 0u;
}

esp_err_t esp_ieee802154_set_multipan_enable(uint8_t mask)
{
    (void)mask;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_multipan_add_pending_addr(esp_ieee802154_multipan_index_t inf_index, const uint8_t *addr, bool is_short)
{
    (void)inf_index;
    (void)addr;
    (void)is_short;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_multipan_clear_pending_addr(esp_ieee802154_multipan_index_t inf_index, const uint8_t *addr, bool is_short)
{
    (void)inf_index;
    (void)addr;
    (void)is_short;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_ieee802154_multipan_reset_pending_table(esp_ieee802154_multipan_index_t inf_index, bool is_short)
{
    (void)inf_index;
    (void)is_short;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_ieee802154_pending_mode_t esp_ieee802154_multipan_get_pending_mode(esp_ieee802154_multipan_index_t inf_index)
{
    (void)inf_index;
    return ESP_IEEE802154_AUTO_PENDING_DISABLE;
}

esp_err_t esp_ieee802154_multipan_set_pending_mode(esp_ieee802154_multipan_index_t inf_index, esp_ieee802154_pending_mode_t pending_mode)
{
    (void)inf_index;
    (void)pending_mode;
    return ESP_ERR_NOT_SUPPORTED;
}

#if !CONFIG_IEEE802154_TEST && (CONFIG_ESP_COEX_SW_COEXIST_ENABLE || CONFIG_EXTERNAL_COEX_ENABLE)
void esp_ieee802154_set_coex_config(esp_ieee802154_coex_config_t config)
{
    (void)config;
}

esp_ieee802154_coex_config_t esp_ieee802154_get_coex_config(void)
{
    esp_ieee802154_coex_config_t cfg = {0};
    return cfg;
}
#endif
