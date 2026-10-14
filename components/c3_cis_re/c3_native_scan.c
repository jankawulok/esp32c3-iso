#include "c3_native_scan.h"
#include "c3_native_gap_nimble.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

int c3_native_scan_validate(const struct bt_le_scan_param *param)
{
    if (!param || param->type>1 || param->interval<4 ||
        param->interval>0x4000 || param->window<4 ||
        param->window>param->interval) return BLE_HS_EINVAL;
    if (param->options || param->timeout || param->interval_coded ||
        param->window_coded) return BLE_HS_ENOTSUP;
    return 0;
}
int c3_native_scan_start(const struct bt_le_scan_param *param,
                        uint8_t own_addr_type, bool duplicates,
                        ble_gap_event_fn *callback)
{
    int rc=c3_native_scan_validate(param);
    if (rc) return rc;
    if (!callback || own_addr_type>BLE_OWN_ADDR_RPA_RANDOM_DEFAULT)
        return BLE_HS_EINVAL;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !ble_hs_synced())
        return BLE_HS_ENOTSYNCED;
    const struct ble_gap_ext_disc_params uncoded={
        .itvl=param->interval,.window=param->window,.passive=!param->type};
    return ble_gap_ext_disc(own_addr_type,0,0,duplicates,
        BLE_HCI_SCAN_FILT_NO_WL,0,&uncoded,NULL,callback,NULL);
}
int c3_native_scan_stop(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || !ble_hs_synced())
        return BLE_HS_ENOTSYNCED;
    /* Cancellation completion is synchronous in NimBLE; use actual host state
     * rather than a second flag that can become stale after scan termination. */
    return ble_gap_disc_cancel();
}

int c3_native_gap_scan_start(uint8_t own_addr_type, bool duplicates,
                             ble_gap_event_fn *callback)
{
    const struct bt_le_scan_param param={.type=0,.interval=0x20,.window=0x10};
    return c3_native_scan_start(&param,own_addr_type,duplicates,callback);
}
int c3_native_gap_scan_stop(void) { return c3_native_scan_stop(); }
