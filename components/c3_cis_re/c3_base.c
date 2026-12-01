#include "c3_base.h"
#include <stdbool.h>
#include <string.h>
typedef struct { const uint8_t *p; size_t n; } cursor_t;
typedef struct { uint32_t location; uint16_t bytes; uint8_t freq, duration, blocks, seen; bool unknown; } cfg_t;
static bool take(cursor_t *c, size_t n, const uint8_t **p)
{
    if (n > c->n) return false;
    *p = c->p; c->p += n; c->n -= n; return true;
}
static uint32_t le(const uint8_t *p, unsigned n)
{
    uint32_t v=0; for (unsigned i=0;i<n;i++) v |= (uint32_t)p[i] << (8*i); return v;
}
static bool ltv(const uint8_t *p, size_t n, cfg_t *cfg)
{
    uint8_t local=0;
    while (n) {
        unsigned len=*p++; n--;
        if (!len || len>n) return false;
        unsigned type=p[0], width=len-1;
        if (cfg && type>=1 && type<=5) {
            uint8_t bit=(uint8_t)(1u << (type-1));
            if (local & bit) return false;
            local |= bit; cfg->seen |= bit;
            unsigned required=type==3?4:type==4?2:1;
            if (width!=required) return false;
            uint32_t value=le(p+1,width);
            switch (type) {
            case 1: cfg->freq=(uint8_t)value; break;
            case 2: cfg->duration=(uint8_t)value; break;
            case 3: cfg->location=value; break;
            case 4: cfg->bytes=(uint16_t)value; break;
            case 5: cfg->blocks=(uint8_t)value; break;
            }
        } else if (cfg) cfg->unknown=true;
        p+=len; n-=len;
    }
    return true;
}
static bool blob(cursor_t *c, const uint8_t **p, size_t *n)
{
    const uint8_t *size;
    if (!take(c,1,&size)) return false;
    *n=*size; return take(c,*n,p);
}
static c3_base_result_t select_codec(const uint8_t *data, size_t length,
    uint8_t wanted, uint8_t expected, bool stereo, c3_base_selection_t *out)
{
    if (!data || !out || wanted<1 || wanted>31 || expected<1 || expected>31)
        return C3_BASE_BAD_ARGUMENT;
    cursor_t c={data,length}; const uint8_t *p;
    if (!take(&c,4,&p) || !p[3]) return C3_BASE_MALFORMED;
    c3_base_selection_t result={0}; result.presentation_delay_us=le(p,3);
    unsigned groups=p[3], total=0; uint32_t indices=0;
    bool found=false, supported=false;
    for (unsigned group=0;group<groups;group++) {
        if (!take(&c,6,&p) || !p[0] || p[0]>31) return C3_BASE_MALFORMED;
        unsigned count=p[0]; bool lc3=p[1]==6 && le(p+2,4)==0;
        cfg_t parent={.blocks=1}; size_t n;
        if (!blob(&c,&p,&n) || !ltv(p,n,lc3?&parent:NULL)) return C3_BASE_MALFORMED;
        if (!blob(&c,&p,&n) || !ltv(p,n,NULL)) return C3_BASE_MALFORMED;
        for (unsigned i=0;i<count;i++) {
            if (!take(&c,1,&p) || *p<1 || *p>31) return C3_BASE_MALFORMED;
            unsigned index=*p; uint32_t bit=UINT32_C(1) << index;
            if (indices & bit) return C3_BASE_MALFORMED;
            indices |= bit; total++;
            cfg_t cfg=parent;
            if (!blob(&c,&p,&n) || !ltv(p,n,lc3?&cfg:NULL)) return C3_BASE_MALFORMED;
            if (index!=wanted) continue;
            found=true;
            supported=lc3 && !cfg.unknown && (cfg.seen & 0x0b)==0x0b &&
                cfg.duration==1 && cfg.blocks==1 &&
                (!(cfg.seen & 4u) ||
                 (cfg.location && !(cfg.location & (cfg.location-1))) ||
                 (stereo && cfg.location==3)) &&
                ((cfg.freq==3 && cfg.bytes==40) || (cfg.freq==5 && cfg.bytes==60) ||
                 (cfg.freq==6 && cfg.bytes==80) ||
                 (cfg.freq==8 && (cfg.bytes==100 || cfg.bytes==120 || cfg.bytes==155)));
            result.sample_rate_hz=cfg.freq==3?16000:cfg.freq==5?24000:cfg.freq==6?32000:cfg.freq==8?48000:0;
            result.frame_bytes=cfg.bytes; result.channel_allocation=cfg.location;
            result.bis_index=(uint8_t)index; result.subgroup_index=(uint8_t)group;
        }
    }
    if (c.n || total!=expected) return C3_BASE_MALFORMED;
    if (!found) return C3_BASE_NOT_FOUND;
    if (!supported) return C3_BASE_UNSUPPORTED;
    result.total_bis=(uint8_t)total; *out=result; return C3_BASE_OK;
}


c3_base_result_t c3_base_select(const uint8_t *data, size_t length,
    uint8_t wanted, uint8_t expected, c3_base_selection_t *out)
{
    return select_codec(data, length, wanted, expected, false, out);
}

c3_base_result_t c3_base_select_stereo(const uint8_t *data, size_t length,
    uint8_t subgroup, uint8_t expected, c3_base_stereo_t *out)
{
    if (!data || !out || expected<1 || expected>31) return C3_BASE_BAD_ARGUMENT;
    c3_base_stereo_t result={0};
    unsigned seen=0;
    for (uint8_t index=1; index<=31; index++) {
        c3_base_selection_t selection;
        c3_base_result_t rc=select_codec(data,length,index,expected,true,&selection);
        if (rc==C3_BASE_MALFORMED || rc==C3_BASE_BAD_ARGUMENT) return rc;
        if (rc!=C3_BASE_OK || selection.subgroup_index!=subgroup) continue;
        uint32_t location=selection.channel_allocation;
        if (location!=1 && location!=2 && location!=3) continue;
        for (unsigned channel=0;channel<2;channel++) {
            if (!(location & (1u<<channel))) continue;
            if (seen & (1u<<channel)) return C3_BASE_UNSUPPORTED; /* ambiguous */
            seen |= 1u<<channel;
            result.channel[channel]=selection;
            result.sdu_bytes[channel]=(uint16_t)(selection.frame_bytes*(location==3?2:1));
            result.frame_offset[channel]=(uint16_t)(location==3?channel*selection.frame_bytes:0);
        }
    }
    if (seen!=3) return C3_BASE_NOT_FOUND;
    if (result.channel[0].sample_rate_hz!=result.channel[1].sample_rate_hz ||
        result.channel[0].frame_bytes!=result.channel[1].frame_bytes)
        return C3_BASE_UNSUPPORTED; /* current equal-profile decoder pipeline */
    *out=result;
    return C3_BASE_OK;
}


c3_base_result_t c3_broadcast_find_ad(const uint8_t *data, size_t length,
    uint32_t *broadcast_id)
{
    if (!data || !broadcast_id) return C3_BASE_BAD_ARGUMENT;
    bool found=false; uint32_t id=0;
    while (length) {
        unsigned n=*data++; length--;
        if (!n) {
            while (length) { if (*data++) return C3_BASE_MALFORMED; length--; }
            break;
        }
        if (n>length) return C3_BASE_MALFORMED;
        if (data[0]==0x16 && n>=3 && data[1]==0x52 && data[2]==0x18) {
            if (found || n<6) return C3_BASE_MALFORMED;
            id=(uint32_t)data[3] | (uint32_t)data[4]<<8 | (uint32_t)data[5]<<16;
            found=true;
        }
        data+=n; length-=n;
    }
    if (!found) return C3_BASE_NOT_FOUND;
    *broadcast_id=id; return C3_BASE_OK;
}

c3_base_result_t c3_base_find_ad(const uint8_t *data, size_t length,
    const uint8_t **base, size_t *base_length)
{
    if (!data || !base || !base_length) return C3_BASE_BAD_ARGUMENT;
    const uint8_t *found=NULL; size_t found_length=0;
    while (length) {
        unsigned n=*data++; length--;
        if (!n) {
            /* Zero terminates AdvData; only zero padding accepted thereafter. */
            while (length) { if (*data++) return C3_BASE_MALFORMED; length--; }
            break;
        }
        if (n>length) return C3_BASE_MALFORMED;
        if (data[0]==0x16 && n>=3 && data[1]==0x51 && data[2]==0x18) {
            if (found) return C3_BASE_MALFORMED;
            found=data+3; found_length=n-3;
        }
        data+=n; length-=n;
    }
    if (!found) return C3_BASE_NOT_FOUND;
    *base=found; *base_length=found_length; return C3_BASE_OK;
}


c3_base_result_t c3_base_stereo_split(const c3_base_stereo_t *s,
    uint8_t bis_index, const uint8_t *sdu, size_t length,
    const uint8_t **left, const uint8_t **right)
{
    if (!s || !sdu || !left || !right || left==right) return C3_BASE_BAD_ARGUMENT;
    if (s->channel[0].bis_index!=bis_index || s->channel[1].bis_index!=bis_index ||
        s->channel[0].channel_allocation!=3 || s->channel[1].channel_allocation!=3 ||
        s->channel[0].frame_bytes!=s->channel[1].frame_bytes ||
        !s->channel[0].frame_bytes || s->frame_offset[0]!=0 ||
        s->frame_offset[1]!=s->channel[0].frame_bytes)
        return C3_BASE_UNSUPPORTED;
    size_t bytes=s->channel[0].frame_bytes;
    if (length!=bytes*2 || s->sdu_bytes[0]!=length || s->sdu_bytes[1]!=length)
        return C3_BASE_MALFORMED;
    *left=sdu; *right=sdu+bytes;
    return C3_BASE_OK;
}

c3_base_result_t c3_base_select_receiver(const uint8_t *data,size_t length,
    uint8_t expected,c3_base_selection_t *out)
{
    if (!out) return C3_BASE_BAD_ARGUMENT;
    c3_base_selection_t mono;
    c3_base_result_t rc=c3_base_select(data,length,1,expected,&mono);
    if (rc==C3_BASE_OK) { *out=mono;return rc; }
    if (rc!=C3_BASE_UNSUPPORTED || expected!=1) return rc;
    c3_base_stereo_t stereo;
    rc=c3_base_select_stereo(data,length,0,expected,&stereo);
    if (rc!=C3_BASE_OK) return rc;
    if (stereo.channel[0].bis_index!=1 || stereo.channel[1].bis_index!=1 ||
        stereo.channel[0].channel_allocation!=3 || stereo.channel[1].channel_allocation!=3)
        return C3_BASE_UNSUPPORTED;
    *out=stereo.channel[0];return C3_BASE_OK;
}
