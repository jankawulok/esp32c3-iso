#include "c3_bis_sdu_view.h"

bool c3_bis_sdu_view(const c3_bis_sdu_delivery_t *delivery,
                     c3_bis_receiver_frame_t *out)
{
    if (!delivery || !out ||
        (delivery->sdu.valid ? (!delivery->sdu.length ||
            delivery->sdu.length > C3_BIS_SDU_BYTES) : delivery->sdu.length != 0u))
        return false;
    *out=(c3_bis_receiver_frame_t){
        .payload=delivery->sdu.valid ? delivery->sdu.payload : NULL,
        .length=delivery->sdu.valid ? delivery->sdu.length : 0u,
        .event_counter=delivery->sdu.counter,
        .valid=delivery->sdu.valid,
        .selected_subevent=delivery->sdu.subevent,
        .anchor_hus=delivery->anchor_hus,
        .sync_hus=delivery->sync_hus,
        .presentation_hus=delivery->presentation_hus,
    };
    return true;
}
