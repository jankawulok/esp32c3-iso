#pragma once
#include "c3_native_receiver.h"
#include "c3_bis_packet_router.h"
/* Native owner task, after transport/profile preparation. Selects the compiled
 * logical control slot and current official channel identities. Optional map
 * filter/context stay alive for the session. No decoder or packet queue. */
esp_err_t c3_native_receiver_router_init(c3_bis_packet_router_t *,uint16_t frame_bytes,
    bool (*admit_map)(const c3_big_control_packet_t *,void *),void *context);
/* Called only while draining a CRC-qualified DTM record on the owner task;
 * BIS/copy provenance comes from the current compact record's metadata. */
esp_err_t c3_native_receiver_route(c3_bis_packet_router_t *,uint8_t slot,
    uint16_t counter,uint8_t header,const uint8_t *payload,uint16_t length,
    c3_bis_packet_result_t *);
