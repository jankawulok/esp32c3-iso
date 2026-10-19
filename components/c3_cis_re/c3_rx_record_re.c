#include "c3_rx_record_re.h"
#include <string.h>

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

bool c3_rx_record_re_dtm_plan(const uint8_t prior[C3_RX_RECORD_BYTES],
                             uint8_t raw_channel, uint8_t coexist_bit7,
                             uint8_t coexist_bit6,
                             uint8_t out[C3_RX_RECORD_BYTES])
{
    if (!prior || !out || raw_channel > 63 || coexist_bit7 > 1 ||
        coexist_bit6 > 1) return false;
    uint8_t image[C3_RX_RECORD_BYTES];
    memcpy(image, prior, sizeof image);
    /* 4002a244..312: mode29, resolved coexistence bits7 and6. */
    put16(image, (uint16_t)(29u | (coexist_bit7 << 7) |
                           (coexist_bit6 << 6)));
    /* 4002a31c..352, 4002a36c..3b8. Native DTM constants only. */
    put16(image + 26, 0x8026);
    put16(image + 40, 255);
    put16(image + 42, 0);
    put16(image + 12, 0x4129);
    put16(image + 14, 0x7176);
    put16(image + 16, 0x5555);
    put16(image + 18, 0x0055);
    /* 4002a3f6..422: replace low6 only, preserve high channel flags. */
    image[22] = (uint8_t)((image[22] & 0xc0u) | raw_channel);
    /* 4002a79a..800, RX request byte4=2: (2-1)<<2 | 0x1000. */
    put16(image + 4, 0x1004);
    /* 4002a80e..836; earlier RX-path stores clear the same counters. */
    put16(image + 74, 0);
    put16(image + 76, 0);
    put16(image + 78, 0);
    memcpy(out, image, sizeof image);
    return true;
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

bool c3_rx_record_re_start_plan(uint16_t prior_control,
                               const uint8_t env[44],
                               const uint8_t prior_program[32],
                               uint32_t callback_word, uint8_t coexist_bit7,
                               uint8_t coexist_bit6,
                               c3_rx_start_re_plan_t *out)
{
    if (!env || !prior_program || !out || !callback_word ||
        (prior_control & 31u) != 29u || coexist_bit7 > 1 || coexist_bit6 > 1 ||
        get32(env + 4) > 0x0fffffffu || !get32(env + 16) || env[42] != 0)
        return false;
    c3_rx_start_re_plan_t plan;
    plan.record_control = (uint16_t)((prior_control & ~0xc0u) |
                                    (coexist_bit7 << 7) | (coexist_bit6 << 6));
    memcpy(plan.program, prior_program, sizeof plan.program);
    for (unsigned i = 0; i < 4; ++i)
        plan.program[i] = (uint8_t)(callback_word >> (8u * i));
    memcpy(plan.program + 4, env + 4, 4);
    memset(plan.program + 8, 0, 4);
    memcpy(plan.program + 12, env + 16, 4);
    memset(plan.program + 16, 0, 4);
    plan.program[20] = env[22];
    plan.program[21] = 0;
    put16(plan.program + 22, 0x0f00);
    put16(plan.program + 24, 0);
    plan.program[26] = 0;
    plan.program[28] = 0;
    /* Native stack bytes27,29..31 are not stored on this path. Preserve the
     * supplied image rather than inventing initialization semantics. */
    *out = plan;
    return true;
}

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define TARGET_IRAM IRAM_ATTR
#else
#define TARGET_IRAM
#endif
bool TARGET_IRAM c3_rx_record_targets_validate(uintptr_t source,unsigned configured,
    const c3_rx_record_target_t *targets,unsigned count,uint16_t *mask)
{
    if(!targets || !mask || !count || count>7u || configured<2u || configured>10u ||
       source<0x3fc80000u || source>0x3fce0000u-C3_RX_RECORD_BYTES || (source&1u))return false;
    uint16_t selected=0;
    for(unsigned i=0;i<count;i++) {
        const c3_rx_record_target_t *t=&targets[i];
        if(!t->activity || t->activity>=configured || t->state ||
           (t->native_identity&31u)!=t->activity ||
           t->address<0x3fc80000u || t->address>0x3fce0000u-C3_RX_RECORD_BYTES ||
           (t->address&1u) || (selected&(1u<<t->activity)) ||
           (t->address<source+C3_RX_RECORD_BYTES && source<t->address+C3_RX_RECORD_BYTES))return false;
        for(unsigned j=0;j<i;j++)if(t->address<targets[j].address+C3_RX_RECORD_BYTES &&
            targets[j].address<t->address+C3_RX_RECORD_BYTES)return false;
        selected|=(uint16_t)(1u<<t->activity);
    }
    *mask=selected;return true;
}

bool c3_rx_record_re_env_plan(uint32_t coarse,uint8_t priority,uint8_t increment,
    uint32_t start_callback,uint32_t cancel_callback,uint8_t out[44])
{
    if(!out || coarse>0x0fffffffu || !start_callback || !cancel_callback)return false;
    uint8_t image[44]={0};
    /* ROM4002a15c..1b0 and replacement_constructor steps5/6. */
    const uint32_t values[4]={coarse,2500u,start_callback,cancel_callback};
    const unsigned offsets[4]={4u,16u,24u,32u};
    for(unsigned j=0;j<4u;++j)
        for(unsigned k=0;k<4u;++k)image[offsets[j]+k]=(uint8_t)(values[j]>>(8u*k));
    put16(image+20u,(uint16_t)(0x6000u|(increment&15u)));
    image[22]=priority;image[39]=19u; /* Fixed channel input; RX state38/42=0. */
    memcpy(out,image,sizeof image);return true;
}
