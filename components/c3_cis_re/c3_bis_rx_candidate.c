#include "c3_bis_rx_candidate.h"
#include <stdatomic.h>
#include "c3_bis_sdu_queue.h"

static atomic_bool s_candidate_ready;
static c3_bis_rx_candidate_t s_candidate;

c3_bis_rx_candidate_result_t c3_bis_rx_candidate_offer(
    const uint8_t *adv_data,size_t adv_length,const c3_biginfo_t *biginfo,
    c3_bis_rx_candidate_t *accepted)
{
    if (!adv_data || !adv_length || !biginfo || !accepted)
        return C3_BIS_RX_CANDIDATE_MALFORMED;
    if (atomic_load_explicit(&s_candidate_ready,memory_order_acquire))
        return C3_BIS_RX_CANDIDATE_ALREADY_READY;
    const uint8_t *base_data=NULL;
    size_t base_length=0;
    c3_base_result_t rc=c3_base_find_ad(adv_data,adv_length,&base_data,&base_length);
    if (rc==C3_BASE_NOT_FOUND) return C3_BIS_RX_CANDIDATE_NO_BASE;
    if (rc!=C3_BASE_OK) return C3_BIS_RX_CANDIDATE_MALFORMED;
    c3_base_selection_t selection;
    if (c3_base_select_receiver(base_data,base_length,biginfo->num_bis,&selection)!=C3_BASE_OK ||
        !selection.frame_bytes || selection.frame_bytes*(selection.channel_allocation==3u?2u:1u)>biginfo->max_sdu ||
        selection.frame_bytes*(selection.channel_allocation==3u?2u:1u)>C3_BIS_SDU_BYTES ||
        biginfo->sdu_interval_us!=10000u)
        return C3_BIS_RX_CANDIDATE_UNSUPPORTED;
    /* One task owns offer/reset; the receiver owner is the acquiring reader. */
    if (atomic_load_explicit(&s_candidate_ready,memory_order_relaxed))
        return C3_BIS_RX_CANDIDATE_ALREADY_READY;
    s_candidate=(c3_bis_rx_candidate_t){.biginfo=*biginfo,.base=selection,.bis1_base=selection};
    if(biginfo->num_bis==2u)
        s_candidate.bis2_supported=c3_base_select(base_data,base_length,2u,2u,
            &s_candidate.bis2_base)==C3_BASE_OK;
    atomic_store_explicit(&s_candidate_ready,true,memory_order_release);
    *accepted=s_candidate;
    return C3_BIS_RX_CANDIDATE_ACCEPTED;
}

void c3_bis_rx_candidate_reset(void)
{
    atomic_store_explicit(&s_candidate_ready,false,memory_order_release);
}

bool c3_bis_rx_candidate_ready(void)
{
    return atomic_load_explicit(&s_candidate_ready,memory_order_acquire);
}

bool c3_bis_rx_candidate_get(c3_bis_rx_candidate_t *candidate)
{
    if (!candidate || !c3_bis_rx_candidate_ready()) return false;
    *candidate=s_candidate;
    return true;
}

bool c3_bis_rx_candidate_refresh(const c3_bis_rx_candidate_t *candidate,
                                 const c3_biginfo_t *latest,
                                 c3_bis_rx_candidate_t *refreshed)
{
    if (!candidate || !latest || !refreshed ||
        !c3_biginfo_not_older(&candidate->biginfo,latest)) return false;
    c3_bis_rx_candidate_t next=*candidate;
    next.biginfo=*latest;
    *refreshed=next;
    return true;
}

bool c3_bis_rx_candidate_select(c3_bis_rx_candidate_t *candidate,uint8_t index)
{
    if(!candidate || !index || index>candidate->biginfo.num_bis)return false;
    if(candidate->base.bis_index==index)return true;
    if(index==1u && candidate->bis1_base.bis_index==1u) {
        candidate->base=candidate->bis1_base;return true;
    }
    if(index!=2u || !candidate->bis2_supported)return false;
    candidate->base=candidate->bis2_base;return true;
}
