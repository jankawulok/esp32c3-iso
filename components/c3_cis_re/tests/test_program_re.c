#include "c3_program_re.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t x) { for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(x>>(8*i)); }
static unsigned half(const uint8_t *p) { return p[0]|((unsigned)p[1]<<8); }
int main(void)
{
    uint8_t in[32]={0}, prior[16]; memset(prior,0xa5,sizeof(prior));
    in[20]=5; in[23]=15; in[24]=2; in[26]=1;
    put(in+4,101); put(in+8,0);
    c3_program_re_result_t out;
    assert(c3_program_re_encode(in,prior,0,15,100,274,&out));
    assert(out.submit && out.submit_word==0x8000000fu);
    assert(half(out.hardware)==0x2902 && half(out.hardware+8)==0x25a && half(out.hardware+14)==0xf00);
    for(unsigned i=2;i<14;++i) if(i!=8 && i!=9)assert(out.hardware[i]==0xa5);
    /*350HUS carry makes now101,0: equality accepts, oneHUS late rejects.*/
    assert(c3_program_re_encode(in,prior,0,0,100,275,&out) && out.submit);
    assert(c3_program_re_encode(in,prior,0,0,100,276,&out) && !out.submit);
    assert(half(out.hardware)==0x2932 && out.submit_word==0);
    put(in+4,0); put(in+8,0);
    assert(c3_program_re_encode(in,prior,0,0,0x0fffffff,275,&out) && out.submit);
    in[28]=1;in[29]=3;in[27]=1;in[30]=1;in[20]=255;
    assert(c3_program_re_encode(in,prior,1,0,0x0fffffff,275,&out));
    assert(half(out.hardware)==0xffc2 && half(out.hardware+14)==0xf03);
    c3_program_re_result_t old=out;
    in[26]=2;
    assert(!c3_program_re_encode(in,prior,0,0,0,0,&out));
    assert(memcmp(&out,&old,sizeof(out))==0);
    in[26]=1;in[25]=1;
    assert(!c3_program_re_encode(in,prior,0,0,0,0,&out));
    in[25]=0;in[24]=12;
    assert(!c3_program_re_encode(in,prior,0,0,0,0,&out));
    in[24]=2;in[28]=0;
    put(in+4,0x07ffffff);put(in+8,350);
    assert(c3_program_re_encode(in,prior,0,0,0,0,&out) && !out.submit);
    put(in+4,0x07fffffe);
    assert(c3_program_re_encode(in,prior,0,0,0,0,&out) && out.submit);
    puts("C3 reconstructed BLE packing/time gate tests PASS");
}
