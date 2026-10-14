#include "c3_bis_timing.h"
bool c3_bis_timing_build(const c3_biginfo_t *info, uint32_t presentation_delay_us,
                         c3_bis_timing_t *out)
{
    if (!info || !out || !info->num_bis || info->num_bis>2u || info->phy!=1u || info->framed ||
        info->bn!=1u || info->pto || info->nse<1u || info->nse>3u ||
        info->irc!=info->nse || info->iso_interval!=8u || info->sdu_interval_us!=10000u ||
        !info->max_pdu || info->max_pdu>251u || !info->max_sdu ||
        info->max_sdu>info->max_pdu || presentation_delay_us>0xffffffu) return false;
    /* Core 6.1 Vol 6 Part B 2.1 / 2.6: unencrypted LE 2M packet,
     * 2-byte preamble + 4 AA + 2 header + Max_PDU + 3 CRC; 4 us/octet. */
    uint32_t mpt_us=4u*(11u+info->max_pdu);
    if (info->nse>1u && info->sub_interval_us<mpt_us+150u) return false;
    if (info->num_bis==2u) {
        bool sequential=(uint64_t)info->bis_spacing_us >= (uint64_t)info->nse*info->sub_interval_us;
        bool interleaved=(uint64_t)info->sub_interval_us >= 2u*(uint64_t)info->bis_spacing_us;
        if (!info->bis_spacing_us || info->bis_spacing_us<mpt_us+150u ||
            (!sequential && !interleaved)) return false;
    }
    /* Part B4.4.6.4: common BIG synchronization point, including unselected BIS. */
    uint64_t delay=(uint64_t)(info->num_bis-1u)*info->bis_spacing_us+
        (uint64_t)(info->nse-1u)*info->sub_interval_us+mpt_us;
    if (delay>10000u || (info->num_bis==2u && delay+150u>10000u)) return false;
    *out=(c3_bis_timing_t){(uint32_t)delay,presentation_delay_us};
    return true;
}
bool c3_bis_timing_references(const c3_bis_timing_t *timing, uint64_t anchor_hus,
                             uint64_t *sync_hus, uint64_t *presentation_hus)
{
    if (!timing || !sync_hus || !presentation_hus ||
        anchor_hus>=C3_BIS_SDU_CLOCK_WRAP || !timing->big_sync_delay_us ||
        timing->big_sync_delay_us>10000u || timing->presentation_delay_us>0xffffffu)
        return false;
    uint64_t sync=(anchor_hus+2u*(uint64_t)timing->big_sync_delay_us)%C3_BIS_SDU_CLOCK_WRAP;
    *sync_hus=sync;
    *presentation_hus=(sync+2u*(uint64_t)timing->presentation_delay_us)%C3_BIS_SDU_CLOCK_WRAP;
    return true;
}

bool c3_bis_timestamp_next(c3_bis_timestamp_clock_t *clock,
    const c3_bis_timing_t *timing, uint64_t anchor, uint32_t *timestamp)
{
    if (!clock || !timing || !timestamp || anchor>=C3_BIS_SDU_CLOCK_WRAP ||
        !timing->big_sync_delay_us || timing->big_sync_delay_us>10000u) return false;
    c3_bis_timestamp_clock_t next=*clock;
    if (!next.active) {
        next.active=true;next.extended_anchor_hus=anchor;
    } else {
        uint64_t delta=(anchor+C3_BIS_SDU_CLOCK_WRAP-next.last_anchor_hus)%C3_BIS_SDU_CLOCK_WRAP;
        /* Backward/out-of-order anchors cannot advance a free-running clock.
         * Ambiguous gaps of half the controller wrap require a new session. */
        if (delta>=C3_BIS_SDU_CLOCK_WRAP/2u ||
            next.extended_anchor_hus>UINT64_MAX-delta-20000u) return false;
        next.extended_anchor_hus+=delta;
    }
    next.last_anchor_hus=anchor;
    *timestamp=(uint32_t)(next.extended_anchor_hus/2u+timing->big_sync_delay_us);
    *clock=next;
    return true;
}
