#include "c3_base.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    uint8_t announcement[]={6,0x16,0x52,0x18,0x56,0x34,0x12};
    uint32_t id=0;
    assert(c3_broadcast_find_ad(announcement,sizeof announcement,&id)==C3_BASE_OK);
    assert(id==0x123456);
    for(size_t n=1;n<sizeof announcement;n++) {
        id=0xabcdef;
        assert(c3_broadcast_find_ad(announcement,n,&id)==C3_BASE_MALFORMED);
        assert(id==0xabcdef);
    }
    uint8_t extra[]={7,0x16,0x52,0x18,0,0,0,0xff};
    assert(c3_broadcast_find_ad(extra,sizeof extra,&id)==C3_BASE_OK && id==0);
    uint8_t duplicate_ad[14];
    memcpy(duplicate_ad,announcement,7);memcpy(duplicate_ad+7,announcement,7);
    assert(c3_broadcast_find_ad(duplicate_ad,sizeof duplicate_ad,&id)==C3_BASE_MALFORMED);
    announcement[2]=0x51;
    assert(c3_broadcast_find_ad(announcement,sizeof announcement,&id)==C3_BASE_NOT_FOUND);
    uint8_t base[]={0x40,0x9c,0,1, 1,6,0,0,0,0,
        10,2,1,3,2,2,1,3,4,40,0, 0, 1,0};
    c3_base_selection_t s;
    assert(c3_base_select(base,sizeof base,1,1,&s)==C3_BASE_OK);
    assert(s.sample_rate_hz==16000 && s.frame_bytes==40 && s.presentation_delay_us==40000);
    for(size_t n=0;n<sizeof base;n++)
        assert(c3_base_select(base,n,1,1,&s)!=C3_BASE_OK);
    assert(c3_base_select(base,sizeof base,2,1,&s)==C3_BASE_NOT_FOUND);
    assert(c3_base_select(base,sizeof base,1,2,&s)==C3_BASE_MALFORMED);
    uint8_t override[sizeof base+7]; memcpy(override,base,sizeof base);
    override[sizeof base-1]=7;
    const uint8_t cfg[]={2,1,5,3,4,60,0};
    memcpy(override+sizeof base,cfg,sizeof cfg);
    assert(c3_base_select(override,sizeof override,1,1,&s)==C3_BASE_OK);
    assert(s.sample_rate_hz==24000 && s.frame_bytes==60);
    override[sizeof base+2]=6;
    override[sizeof base+5]=80;
    assert(c3_base_select(override,sizeof override,1,1,&s)==C3_BASE_OK);
    assert(s.sample_rate_hz==32000 && s.frame_bytes==80);
    override[sizeof base+2]=8;
    override[sizeof base+5]=100;
    assert(c3_base_select(override,sizeof override,1,1,&s)==C3_BASE_OK);
    assert(s.sample_rate_hz==48000 && s.frame_bytes==100);
    override[sizeof base+5]=60;
    memset(&s,0x55,sizeof s); c3_base_selection_t unchanged=s;
    assert(c3_base_select(override,sizeof override,1,1,&s)==C3_BASE_UNSUPPORTED);
    assert(memcmp(&s,&unchanged,sizeof s)==0);
    uint8_t duplicate[sizeof base+2]; memcpy(duplicate,base,sizeof base);
    duplicate[4]=2; duplicate[sizeof base]=1; duplicate[sizeof base+1]=0;
    assert(c3_base_select(duplicate,sizeof duplicate,1,2,&s)==C3_BASE_MALFORMED);
    uint8_t ad[sizeof base+4]={sizeof base+3,0x16,0x51,0x18};
    memcpy(ad+4,base,sizeof base);
    const uint8_t *view=NULL; size_t view_len=0;
    assert(c3_base_find_ad(ad,sizeof ad,&view,&view_len)==C3_BASE_OK);
    assert(view==ad+4 && view_len==sizeof base);
    assert(c3_base_select(view,view_len,1,1,&s)==C3_BASE_OK);
    assert(c3_base_find_ad(ad,sizeof ad-1,&view,&view_len)==C3_BASE_MALFORMED);
    ad[2]=0x52;
    assert(c3_base_find_ad(ad,sizeof ad,&view,&view_len)==C3_BASE_NOT_FOUND);
    const uint8_t stereo_single[]={0x40,0x9c,0,1, 1,6,0,0,0,0,
        16,2,1,8,2,2,1,3,4,100,0,5,3,3,0,0,0, 0, 1,0};
    c3_base_stereo_t stereo;
    assert(c3_base_select_receiver(stereo_single,sizeof stereo_single,1,&s)==C3_BASE_OK);
    assert(s.channel_allocation==3 && s.frame_bytes==100);
    for(size_t n=0;n<sizeof stereo_single;n++)
        assert(c3_base_select_receiver(stereo_single,n,1,&s)!=C3_BASE_OK);
    assert(c3_base_select(stereo_single,sizeof stereo_single,1,1,&s)==C3_BASE_UNSUPPORTED);
    assert(c3_base_select_stereo(stereo_single,sizeof stereo_single,0,1,&stereo)==C3_BASE_OK);
    assert(stereo.channel[0].bis_index==1 && stereo.channel[1].bis_index==1);
    assert(stereo.sdu_bytes[0]==200 && stereo.frame_offset[1]==100);
    uint8_t stereo_sdu[200]={0}; stereo_sdu[100]=42;
    const uint8_t *left=NULL,*right=NULL;
    assert(c3_base_stereo_split(&stereo,1,stereo_sdu,200,&left,&right)==C3_BASE_OK);
    assert(left==stereo_sdu && right==stereo_sdu+100 && *right==42);
    assert(c3_base_stereo_split(&stereo,1,stereo_sdu,199,&left,&right)==C3_BASE_MALFORMED);
    assert(c3_base_stereo_split(&stereo,2,stereo_sdu,200,&left,&right)==C3_BASE_UNSUPPORTED);
    const uint8_t stereo_dual[]={0x40,0x9c,0,1, 2,6,0,0,0,0,
        10,2,1,8,2,2,1,3,4,100,0, 0,
        1,6,5,3,2,0,0,0, 2,6,5,3,1,0,0,0};
    assert(c3_base_select_stereo(stereo_dual,sizeof stereo_dual,0,2,&stereo)==C3_BASE_OK);
    assert(stereo.channel[0].bis_index==2 && stereo.channel[1].bis_index==1);
    assert(stereo.sdu_bytes[0]==100 && stereo.frame_offset[1]==0);
    assert(c3_base_select_receiver(stereo_dual,sizeof stereo_dual,2,&s)==C3_BASE_OK);
    assert(s.bis_index==1 && s.total_bis==2 && s.frame_bytes==100 && s.channel_allocation==2);
    for(size_t n=0;n<sizeof stereo_dual;n++)
        assert(c3_base_select_stereo(stereo_dual,n,0,2,&stereo)!=C3_BASE_OK);
    uint8_t ambiguous[sizeof stereo_dual];memcpy(ambiguous,stereo_dual,sizeof ambiguous);
    ambiguous[sizeof ambiguous-4]=2;
    c3_base_stereo_t saved=stereo;
    assert(c3_base_select_stereo(ambiguous,sizeof ambiguous,0,2,&stereo)==C3_BASE_UNSUPPORTED);
    assert(memcmp(&saved,&stereo,sizeof saved)==0);
    puts("BASE bounds, inheritance, profiles, duplicates and failure atomicity passed");
}
