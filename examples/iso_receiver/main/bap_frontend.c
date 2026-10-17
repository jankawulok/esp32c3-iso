#include "bap_frontend.h"
#include "c3_bap_receiver.h"
bool example_bap_prepare(void)
{return c3_bap_receiver_prepare(C3_ISO_RECEIVER_CHANNELS,C3_ISO_RECEIVER_CHANNELS==2?6u:2u,1000);}
void example_bap_gap(esp_ble_iso_gap_app_event_t *event){c3_bap_receiver_gap(event);}
esp_ble_iso_chan_t *example_bap_channel(unsigned index){return c3_bap_receiver_channel(index);}
esp_err_t example_bap_error(void){return c3_bap_receiver_error();}
bool example_bap_complete(bool clean){return c3_bap_receiver_complete(clean);}
esp_err_t example_bap_acquire(const c3_native_acquire_t *a,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,c3_native_acquire_result_t *out,void *context)
{return c3_bap_receiver_acquire(a,info,plan,candidate,out,context);}
