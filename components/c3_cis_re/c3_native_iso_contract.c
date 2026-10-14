/* Native public types from this IDF tree; no copied/guessed layouts.
 * Compile contract probe only until the native build adapter is wired. */
#include "c3_native_iso_contract.h"
esp_err_t c3_native_iso_validate_big_sync(const esp_ble_iso_big_sync_param_t *p)
{
    if (!p || !p->bis_channels || p->num_bis==0 || !p->bis_channels[0])
        return ESP_ERR_INVALID_ARG;
    bool dual=p->num_bis==2 && p->bis_bitfield==3u;
#if !C3_CIS_RE_DUAL_BIS_BACKEND
    if(dual)return ESP_ERR_NOT_SUPPORTED;
#endif
    if ((!dual && (p->num_bis!=1 || (p->bis_bitfield!=ESP_BLE_ISO_BIS_INDEX_BIT(1) && p->bis_bitfield!=ESP_BLE_ISO_BIS_INDEX_BIT(2)))) || p->encryption)
        return ESP_ERR_NOT_SUPPORTED;
    if(dual && (!p->bis_channels[1] || p->bis_channels[0]==p->bis_channels[1]))return ESP_ERR_INVALID_ARG;
    if (p->mse!=0 && p->mse!=3) return ESP_ERR_NOT_SUPPORTED;
    if (p->sync_timeout<BT_ISO_SYNC_TIMEOUT_MIN || p->sync_timeout>BT_ISO_SYNC_TIMEOUT_MAX)
        return ESP_ERR_INVALID_ARG;
    for(unsigned i=0;i<p->num_bis;i++) {
    const esp_ble_iso_chan_t *channel=p->bis_channels[i];
    if (!channel->qos || !channel->qos->rx || !channel->ops || !channel->ops->recv)
        return ESP_ERR_INVALID_ARG;
    if (channel->qos->tx) return ESP_ERR_NOT_SUPPORTED;
    /* Zero optional RX fields retain native unspecified/default semantics. */
    const esp_ble_iso_chan_io_qos_t *rx=channel->qos->rx;
    if ((rx->phy && rx->phy!=BT_GAP_LE_PHY_2M) ||
        (rx->sdu && rx->sdu>200u) ||
        /* Requested capacities are bounds, not fixed codec presets. Actual
         * selected SDU must fit both at transport admission before radio setup. */
        (rx->max_pdu>251u) ||
        (rx->burst_number && rx->burst_number!=1u) ||
        (channel->qos->num_subevents && channel->qos->num_subevents!=3u))
        return ESP_ERR_NOT_SUPPORTED;
    }
    return ESP_OK;
}
