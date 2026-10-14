/* Task-only bounded lifecycle check; synthetic SDUs, no radio or codec calls. */
#include "c3_bis_sdu_task.h"
#include "c3_bt_probe.h"
#include "esp_log.h"
#include <string.h>
#include <inttypes.h>
bool c3_bis_sdu_lifecycle_probe(void)
{
    static const uint8_t payload[]={0x12,0x34,0x56,0x78};
    c3_bis_timing_t timing={.big_sync_delay_us=2380,.presentation_delay_us=40000};
    for(unsigned round=0;round<3;++round) {
        uint16_t counter=round==0 ? 65535u : round==1 ? 0u : 7u;
        uint32_t coarse,fine;
        c3_bt_probe_time_read(&coarse,&fine);
        uint64_t anchor=((uint64_t)coarse*625+fine+4000u)%C3_BIS_SDU_CLOCK_WRAP;
        c3_bis_sdu_task_stats_t stats={0};
        c3_bis_sdu_delivery_t delivery;
        bool ok=c3_bis_sdu_task_start(&timing)==ESP_OK;
        ok=ok && c3_bis_sdu_task_start(&timing)==ESP_ERR_INVALID_STATE;
        ok=ok && c3_bis_sdu_task_submit(counter,anchor,0,payload,sizeof(payload));
        ok=ok && c3_bis_sdu_task_submit(counter,anchor,2,payload,sizeof(payload));
        esp_err_t rc=c3_bis_sdu_task_stop(&stats);
        ok=ok && rc==ESP_OK && stats.valid==1 && stats.lost==0 &&
            stats.duplicate==1 && stats.pending==0 && stats.input_drops==0 && stats.output_drops==0;
        ok=ok && !c3_bis_sdu_task_submit(counter,anchor,0,payload,sizeof(payload));
        ok=ok && c3_bis_sdu_task_start(&timing)==ESP_ERR_INVALID_STATE;
        ok=ok && c3_bis_sdu_task_take(&delivery) && delivery.sdu.valid &&
            delivery.sdu.counter==counter && delivery.anchor_hus==anchor &&
            delivery.sdu.length==sizeof(payload) &&
            !memcmp(delivery.sdu.payload,payload,sizeof(payload));
        ok=ok && !c3_bis_sdu_task_take(&delivery);
        ESP_LOGI("c3_sdu_lifecycle","round=%u pass=%u stop=%d valid=%" PRIu32
            " duplicate=%" PRIu32 " pending=%" PRIu32,round,ok,rc,stats.valid,stats.duplicate,stats.pending);
        if(!ok) return false;
    }
    return true;
}
