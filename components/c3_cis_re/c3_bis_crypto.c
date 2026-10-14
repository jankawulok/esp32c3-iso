#include "c3_bis_crypto.h"
#include <tinycrypt/cmac_mode.h>
#include <tinycrypt/ccm_mode.h>
#include <tinycrypt/constants.h>
#include <string.h>
static void wipe(void *p,size_t n)
{ volatile uint8_t *v=p;while(n--) *v++=0; }
static bool cmac(const uint8_t key[16],const uint8_t *data,unsigned n,uint8_t out[16])
{
    struct tc_aes_key_sched_struct aes;
    struct tc_cmac_struct state;
    bool ok=tc_cmac_setup(&state,key,&aes)==TC_CRYPTO_SUCCESS &&
        tc_cmac_update(&state,data,n)==TC_CRYPTO_SUCCESS &&
        tc_cmac_final(out,&state)==TC_CRYPTO_SUCCESS;
    wipe(&state,sizeof state);wipe(&aes,sizeof aes);return ok;
}
c3_biginfo_result_t c3_biginfo_security_decode(const uint8_t *data,size_t n,
    c3_biginfo_t *out,c3_biginfo_security_t *security)
{
    if(!data || !out || !security) return C3_BIGINFO_BAD_ARGUMENT;
    if(n!=33 && n!=57) return C3_BIGINFO_BAD_LENGTH;
    c3_biginfo_t info;c3_biginfo_security_t next={.encrypted=n==57};
    c3_biginfo_result_t rc=c3_biginfo_decode(data,33,&info);
    if(rc!=C3_BIGINFO_OK) return rc;
    if(next.encrypted) { memcpy(next.giv,data+33,8);memcpy(next.gskd,data+41,16); }
    *out=info;*security=next;return C3_BIGINFO_OK;
}
bool c3_bis_crypto_gsk(const uint8_t code[16],const uint8_t gskd[16],uint8_t out[16])
{
    if(!code || !gskd || !out) return false;
    static const uint8_t salt[16]={0,0,0,0,0,0,0,0,0,0,0,0,0x42,0x49,0x47,0x31};
    static const uint8_t big2[4]={0x42,0x49,0x47,0x32},big3[4]={0x42,0x49,0x47,0x33};
    uint8_t reversed[16],s[16],igltk[16],gltk[16],ik[16],key[16];
    for(unsigned i=0;i<16;++i) { reversed[i]=code[15-i];s[i]=gskd[15-i]; }
    bool ok=cmac(salt,reversed,16,igltk) && cmac(igltk,big2,4,gltk) &&
        cmac(s,gltk,16,ik) && cmac(ik,big3,4,key);
    if(ok) memcpy(out,key,16);
    wipe(reversed,16);wipe(s,16);wipe(igltk,16);wipe(gltk,16);wipe(ik,16);wipe(key,16);
    return ok;
}
bool c3_bis_crypto_init(c3_bis_crypto_t *ctx,const uint8_t code[16],
    const c3_biginfo_security_t *security,uint32_t aa)
{
    if(!ctx || !code || !security || !security->encrypted) return false;
    c3_bis_crypto_t next={0};uint8_t key[16];
    bool ok=c3_bis_crypto_gsk(code,security->gskd,key) &&
        tc_aes128_set_encrypt_key(&next.aes,key)==TC_CRYPTO_SUCCESS;
    if(ok) {
        memcpy(next.iv,security->giv,8);
        for(unsigned i=0;i<4;++i) next.iv[i]^=(uint8_t)(aa>>(8*i));
        next.ready=true;*ctx=next;
    }
    wipe(key,16);wipe(&next,sizeof next);return ok;
}
void c3_bis_crypto_clear(c3_bis_crypto_t *ctx)
{ if(ctx) wipe(ctx,sizeof *ctx); }
bool c3_bis_crypto_decrypt(c3_bis_crypto_t *ctx,uint64_t counter,uint8_t header,
    const uint8_t *cipher,size_t n,uint8_t *out,size_t capacity,size_t *length)
{
    if(!ctx || !ctx->ready || !cipher || !out || !length || counter>=(UINT64_C(1)<<39) ||
        (header&0xc0u) || n<=4 || n>4+C3_BIS_CRYPTO_MAX_PLAIN || capacity<n-4) return false;
    uint8_t nonce[13];
    for(unsigned i=0;i<5;++i) nonce[i]=(uint8_t)(counter>>(8*i));
    nonce[4]|=0x80;memcpy(nonce+5,ctx->iv,8);
    uint8_t aad=header&0xc3u; /* CSSN/CSTF excluded by CoreVol6PartE2.2. */
    struct tc_ccm_mode_struct ccm;
    bool ok=tc_ccm_config(&ccm,&ctx->aes,nonce,13,4)==TC_CRYPTO_SUCCESS &&
        tc_ccm_decryption_verification(ctx->scratch,sizeof ctx->scratch,&aad,1,
            cipher,(unsigned)n,&ccm)==TC_CRYPTO_SUCCESS;
    if(ok) { memcpy(out,ctx->scratch,n-4);*length=n-4; }
    wipe(ctx->scratch,sizeof ctx->scratch);wipe(nonce,sizeof nonce);wipe(&ccm,sizeof ccm);
    return ok;
}

bool c3_bis_crypto_counter_expand(uint64_t reference,uint16_t low,uint64_t *out)
{
    const uint64_t mask=(UINT64_C(1)<<39)-1u;
    if(!out || reference>mask) return false;
    uint16_t advance=(uint16_t)(low-(uint16_t)reference);
    if(advance>=0x8000u) return false;
    *out=(reference+advance)&mask;return true;
}
