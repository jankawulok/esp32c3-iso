#include "c3_adv_reassembly.h"
#include "c3_base.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    /* Stereo BASE followed by unrelated long manufacturer data (>192 total). */
    const uint8_t base[]={0x40,0x9c,0,1,1,6,0,0,0,0,
        16,2,1,8,2,2,1,3,4,100,0,5,3,3,0,0,0,0,1,0};
    uint8_t ad[240]={sizeof base+3,0x16,0x51,0x18};
    memcpy(ad+4,base,sizeof base);
    ad[34]=205;ad[35]=0xff;memset(ad+36,0x5a,204);
    c3_adv_reassembly_t s={0};const uint8_t *out=NULL;size_t len=123;
    assert(c3_adv_reassembly_feed(&s,7,1,10,1,ad,17,&out,&len)==C3_ADV_WAIT);
    assert(!out && len==123);
    assert(c3_adv_reassembly_feed(&s,7,2,20,1,ad+17,180,&out,&len)==C3_ADV_WAIT);
    assert(c3_adv_reassembly_feed(&s,7,3,30,0,ad+197,43,&out,&len)==C3_ADV_COMPLETE);
    assert(len==240 && !memcmp(out,ad,240));
    const uint8_t *view;size_t viewlen;c3_base_stereo_t stereo;
    assert(c3_base_find_ad(out,len,&view,&viewlen)==C3_BASE_OK);
    assert(c3_base_select_stereo(view,viewlen,0,1,&stereo)==C3_BASE_OK);
    assert(stereo.sdu_bytes[0]==200);
    assert(c3_adv_reassembly_feed(&s,7,4,40,1,ad,10,&out,&len)==C3_ADV_WAIT);
    assert(c3_adv_reassembly_feed(&s,7,6,50,0,ad+10,230,&out,&len)==C3_ADV_DROPPED);
    assert(c3_adv_reassembly_feed(&s,7,7,60,0,ad,240,&out,&len)==C3_ADV_COMPLETE);
    assert(c3_adv_reassembly_feed(&s,7,8,70,1,ad,10,&out,&len)==C3_ADV_WAIT);
    assert(c3_adv_reassembly_feed(&s,7,9,600071,0,ad+10,230,&out,&len)==C3_ADV_DROPPED);
    assert(c3_adv_reassembly_feed(&s,8,10,600072,0,ad,240,&out,&len)==C3_ADV_DROPPED);
    /* Lost first callback: don't parse its final tail as a full report. */
    memset(&s,0,sizeof s);
    assert(c3_adv_reassembly_feed(&s,7,2,10,0,ad+17,223,&out,&len)==C3_ADV_DROPPED);
    assert(c3_adv_reassembly_feed(&s,7,3,20,0,ad,240,&out,&len)==C3_ADV_COMPLETE);
    uint8_t fill[512]={0};
    assert(c3_adv_reassembly_feed(&s,7,4,30,1,fill,512,&out,&len)==C3_ADV_WAIT);
    assert(c3_adv_reassembly_feed(&s,7,5,40,1,ad,1,&out,&len)==C3_ADV_DROPPED);
    assert(c3_adv_reassembly_feed(&s,7,6,50,0,ad,10,&out,&len)==C3_ADV_DROPPED);
    assert(c3_adv_reassembly_feed(&s,7,7,60,0,ad,240,&out,&len)==C3_ADV_COMPLETE);
    assert(c3_adv_reassembly_feed(&s,7,8,70,2,NULL,0,&out,&len)==C3_ADV_DROPPED);
    s.sequence=UINT32_MAX;
    assert(c3_adv_reassembly_feed(&s,7,0,80,0,ad,240,&out,&len)==C3_ADV_COMPLETE);
    assert(c3_adv_reassembly_feed(&s,7,1,90,1,ad,10,&out,&len)==C3_ADV_WAIT);
    assert(c3_adv_reassembly_feed(&s,7,2,100,255,NULL,0,&out,&len)==C3_ADV_DROPPED);
    assert(c3_adv_reassembly_feed(&s,7,3,110,0,ad,240,&out,&len)==C3_ADV_COMPLETE);
    /* A late old-sync report must neither reset nor append to the new sync. */
    c3_adv_sync_assembly_t sync={0};
    assert(c3_adv_sync_assembly_feed(&sync,4,4,7,1,10,1,ad,17,&out,&len)==C3_ADV_WAIT);
    c3_adv_sync_assembly_t saved=sync;
    const uint8_t *saved_out=out;size_t saved_len=len;
    assert(c3_adv_sync_assembly_feed(&sync,4,3,7,2,20,0,ad+17,223,&out,&len)==C3_ADV_DROPPED);
    assert(!memcmp(&sync,&saved,sizeof sync) && out==saved_out && len==saved_len);
    assert(c3_adv_sync_assembly_feed(&sync,4,4,7,2,30,0,ad+17,223,&out,&len)==C3_ADV_COMPLETE);
    assert(len==240 && !memcmp(out,ad,240));
    assert(c3_adv_sync_assembly_feed(&sync,5,5,8,1,40,0,ad,240,&out,&len)==C3_ADV_COMPLETE);
    assert(sync.epoch==5 && sync.assembly.handle==8);
    puts("Fragmented stereo BASE, gaps, timeout, identity, epochs and overflow recovery passed");
}
