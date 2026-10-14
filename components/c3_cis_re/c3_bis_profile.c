#include "c3_bis_profile.h"
bool c3_bis_profile_select(const c3_biginfo_t *info,
                           const c3_base_selection_t *base,
                           unsigned capacity,c3_bis_profile_t *out)
{
    if (!info || !base || !out || (!base->bis_index || base->bis_index>info->num_bis) ||
        !info->num_bis || info->num_bis>2u || base->total_bis!=info->num_bis ||
        !base->frame_bytes) return false;
    uint32_t location=base->channel_allocation;
    if (location && location!=3u && (location & (location-1u))) return false;
    unsigned channels=base->channel_allocation==3u?2u:1u;
    unsigned sdu_bytes=base->frame_bytes*channels;
    if (sdu_bytes>capacity || sdu_bytes>info->max_sdu || sdu_bytes>info->max_pdu)
        return false;
    /* Same qualified per-channel profiles as c3_base_select, one block per SDU. */
    bool codec=(base->sample_rate_hz==16000u && base->frame_bytes==40u) ||
        (base->sample_rate_hz==24000u && base->frame_bytes==60u) ||
        (base->sample_rate_hz==48000u && (base->frame_bytes==100u ||
            base->frame_bytes==120u || base->frame_bytes==155u));
    c3_bis_timing_t timing;
    if (!codec || !c3_bis_timing_build(info,base->presentation_delay_us,&timing)) return false;
    *out=(c3_bis_profile_t){.sample_rate_hz=base->sample_rate_hz,
        .frame_bytes=base->frame_bytes,.pcm_samples=base->sample_rate_hz/100u,
        .bis_index=base->bis_index,.channels=channels,.sdu_bytes=sdu_bytes,.timing=timing};
    return true;
}

bool c3_bis_profile_airtime_fits(const c3_bis_profile_t *profile,
    unsigned deadline_us,unsigned capture_margin_us)
{
    if (!profile || !profile->sdu_bytes || profile->sdu_bytes>251u ||
        capture_margin_us>deadline_us) return false;
    /* Same2M unencrypted packet accounting as c3_bis_timing_build. */
    return 4u*(11u+profile->sdu_bytes)<=deadline_us-capture_margin_us;
}
