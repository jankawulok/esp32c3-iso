#include "c3_program_re.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(x>>(8*i));}
int main(void)
{
    /* Native capture:20261001_backing1_live_c3.log trace0, lines326..328. */
    uint8_t in[32]={0x1c,0x13,0,0x40,0xfc,0x1b,0,0,0x63,2,0,0,0x50,0x46,0,0,
        0,0,0,0,5,0,0,15,1,0,1,0x3f,0,0x9d,0x38,0x40};
    const uint8_t native[16]={0x0a,0x29,0xfc,0x1b,0,0,0x0d,0,0x2d,2,0x28,0x23,0,0,0,15};
    uint8_t hw[16]={0x18},sw[16];memset(sw,0xa5,sizeof(sw));
    c3_program_re_push_t out;
    assert(c3_program_re_push_plan(in,hw,sw,0,0,0,0,0x1bfa,0,&out));
    /* Post-submit hardware state bits3..5 may already change asynchronously. */
    for(unsigned i=0;i<16;++i)
        assert((out.ble.hardware[i]&(i?255:0xc7))==(native[i]&(i?255:0xc7)));
    assert(out.software[0]==0xfc && out.software[1]==0x1b && out.software[4]==0x1c);
    assert(out.software[12]==1 && out.software[13]==0xa5);
    assert(out.producer_after==1 && out.outstanding_after==1 && out.prevent_sleep_reason==512);
    for(unsigned i=1;i<4;++i){put(in+4,0x1bfcu+32u*i);
        assert(c3_program_re_push_plan(in,hw,sw,i,i,0,0,0x1bfa,0,&out));
        uint8_t expected[16];memcpy(expected,native,sizeof(expected));
        uint32_t coarse=0x1bfcu+32u*i;expected[2]=(uint8_t)coarse;expected[3]=(uint8_t)(coarse>>8);
        for(unsigned j=0;j<16;++j)
            assert((out.ble.hardware[j]&(j?255:0xc7))==(expected[j]&(j?255:0xc7)));}
    put(in+4,0x0abc1234);put(in+8,624);put(in+12,32768);in[21]=255;in[22]=32;
    assert(c3_program_re_push_plan(in,hw,sw,15,15,0,0,0x0abc1230,0,&out));
    assert(out.ble.hardware[2]==0x34 && out.ble.hardware[3]==0x12);
    assert(out.ble.hardware[4]==0xbc && out.ble.hardware[5]==0x0a);
    assert(out.ble.hardware[6]==0 && out.ble.hardware[7]==0);
    assert(out.ble.hardware[10]==53 && out.ble.hardware[11]==0x80);
    assert(out.ble.hardware[12]==31 && out.ble.hardware[13]==31);
    assert(out.producer_after==0);
    c3_program_re_push_t old=out;
    assert(!c3_program_re_push_plan(in,hw,sw,14,0,14,0,0,0,&out));
    assert(memcmp(&old,&out,sizeof(out))==0);
    hw[0]=8;
    assert(!c3_program_re_push_plan(in,hw,sw,0,0,0,0,0,0,&out));
    hw[0]=0x18;
    assert(!c3_program_re_push_plan(in,hw,sw,0,0,0,0x0abc1234,0,0,&out));
    put(in+12,0xffffffff);
    assert(!c3_program_re_push_plan(in,hw,sw,0,0,0,0,0,0,&out));
    puts("reconstructed push/native trace comparison tests PASS");
}
