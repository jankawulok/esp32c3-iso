#include "c3_program_re.h"

static uint32_t word(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static void half(uint8_t *p, uint16_t value)
{
    p[0]=(uint8_t)value; p[1]=(uint8_t)(value>>8);
}
bool c3_program_re_encode(const uint8_t input[32], const uint8_t prior[16],
                          uint8_t raw_a1, uint8_t slot,
                          uint32_t now_coarse, uint32_t now_fine,
                          c3_program_re_result_t *out)
{
    if (!input || !prior || !out || input[25] || input[23]>31u ||
        input[24]>=12u || input[26]>1u || raw_a1>1u || slot>=16u ||
        now_coarse>0x0fffffffu || now_fine>=625u) return false;
    uint32_t start_coarse=word(input+4), start_fine=word(input+8);
    if (start_coarse>0x0fffffffu || start_fine>=625u ||
        (input[28] && (input[29]>3u || input[27]>1u || input[30]>1u))) return false;
    c3_program_re_result_t result={0};
    for (unsigned i=0;i<16u;++i) result.hardware[i]=prior[i];
    uint16_t options=(uint16_t)((uint16_t)input[23]<<8);
    if (input[28]) options |= input[29];
    half(result.hardware+14,options);
    half(result.hardware+8,(uint16_t)((0x400u+90u*input[24])>>1));
    uint16_t priority=input[20]>31u ? 31u : input[20];
    uint16_t control=(uint16_t)((priority<<11)|((uint16_t)raw_a1<<10)|
                               ((uint16_t)input[26]<<8)|2u);
    if (input[28]) control |= (uint16_t)(((uint16_t)input[30]<<9)|
                                        ((uint16_t)input[27]<<7)|0x40u);
    half(result.hardware,control);
    /* Archive (not ROM) guard adds350HUS before deciding to submit. */
    now_fine+=350u;
    if (now_fine>=625u) { now_fine-=625u; now_coarse=(now_coarse+1u)&0x0fffffffu; }
    uint32_t delta=(start_coarse-now_coarse)&0x0fffffffu;
    result.submit=delta<=0x07fffffeu &&
                  (start_coarse!=now_coarse || start_fine>=now_fine);
    if (result.submit) result.submit_word=0x80000000u|slot;
    else half(result.hardware,(uint16_t)((control&0xffc7u)|0x30u));
    *out=result;
    return true;
}

bool c3_program_re_push_plan(const uint8_t input[32], const uint8_t prior_hw[16],
                             const uint8_t prior_sw[16], uint8_t producer,
                             uint8_t consumer, uint8_t outstanding,
                             uint32_t previous_coarse, uint32_t now_coarse,
                             uint32_t now_fine, c3_program_re_push_t *out)
{
    if (!input || !prior_hw || !prior_sw || !out || producer>=16u || consumer>=16u ||
        outstanding>=14u || ((producer-consumer)&15u)>=14u ||
        word(input+4)==previous_coarse) return false;
    unsigned state=(prior_hw[0]>>3)&7u;
    if (state==1u || state==2u) return false;
    uint32_t duration=word(input+12), fine=word(input+8);
    if (!duration || fine>=625u) return false;
    uint32_t encoded;
    if (duration<0x8000u) encoded=(duration+1u)>>1;
    else {
        uint64_t quotient=((uint64_t)duration+625u)/625u;
        if (quotient>=0x8000u) return false;
        encoded=(uint32_t)quotient|0x8000u;
    }
    uint8_t hardware[16];
    c3_program_re_push_t result={0};
    for (unsigned i=0;i<16u;++i) { hardware[i]=prior_hw[i]; result.software[i]=prior_sw[i]; }
    uint32_t coarse=word(input+4);
    half(hardware+2,(uint16_t)coarse);
    half(hardware+4,(uint16_t)((coarse>>16)&0xfffu));
    half(hardware+6,(uint16_t)(624u-fine));
    half(hardware+10,(uint16_t)encoded);
    uint16_t low=input[21]>31u ? 31u : input[21];
    uint16_t high=input[22]>31u ? 31u : input[22];
    half(hardware+12,(uint16_t)((high<<8)|low));
    if (!c3_program_re_encode(input,hardware,0,producer,now_coarse,now_fine,&result.ble)) return false;
    for (unsigned i=0;i<4u;++i) {
        result.software[i]=input[4u+i];
        result.software[4u+i]=input[i];
        result.software[8u+i]=input[16u+i];
    }
    result.software[12]=1u;
    result.producer_after=(producer+1u)&15u;
    result.outstanding_after=outstanding+1u;
    result.prevent_sleep_reason=512u;
    *out=result;
    return true;
}
