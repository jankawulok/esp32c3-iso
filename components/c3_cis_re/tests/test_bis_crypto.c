#include "c3_bis_crypto.h"
#include <tinycrypt/aes.h>
#include <tinycrypt/ccm_mode.h>
#include <tinycrypt/constants.h>
#include <assert.h>
#include <string.h>
static const uint8_t code[16]={0x42,0xc3,0xb8,0x72,0x6e,0x65,0x20,0x48,0x6f,0x75,0x73,0x65,0x00,0x00,0x00,0x00};
static const uint8_t gskd[16]={0x2a,0xe7,0xd4,0xee,0xfb,0xfc,0x0a,0x90,0x9a,0xbb,0xf6,0x32,0x3d,0x8b,0x18,0x55};
static const uint8_t expected_key[16]={0xbe,0x2a,0x16,0xfc,0x7a,0xc4,0x64,0xe7,0x52,0x30,0x1b,0xcc,0xc8,0x18,0x81,0x2c};
static const uint8_t cipher[204]={0x81,0x7b,0xe0,0x65,0xc6,0x6c,0x02,0xb0,0x00,0x99,0x8c,0xcf,0xee,0x20,0xdc,0x2a,0x30,0x41,0xd1,0x65,0x7b,0xfa,0x30,0xa8,0x2d,0xa9,0x46,0x2f,0x77,0xc3,0x24,0x81,0x2d,0xbd,0xe6,0xf9,0x50,0xca,0x62,0xcb,0xdc,0x1d,0x7c,0x1a,0x80,0x13,0x51,0xdf,0x6d,0x32,0x85,0x31,0x12,0xb6,0x9b,0x99,0xe8,0x9c,0xad,0x7d,0x5f,0x26,0x64,0xac,0x48,0x7c,0x64,0x44,0x8f,0xba,0x2d,0xec,0x0b,0x37,0xa9,0x04,0x0a,0x94,0xa4,0x3d,0xe8,0x31,0xfb,0x20,0x3a,0xb0,0x2c,0x0d,0x76,0xea,0x44,0x74,0x92,0xe1,0xe6,0x79,0xfe,0xb1,0x95,0x62,0x91,0xe6,0x89,0x0c,0xf8,0x86,0x9e,0x48,0x4d,0xf1,0xfc,0x76,0x48,0x7f,0xf3,0x6b,0xe2,0xab,0xdb,0x73,0xad,0xbd,0xa7,0x4d,0x14,0x5c,0x83,0xb8,0x28,0x62,0x23,0xf6,0x80,0x8c,0x44,0x0f,0xad,0x4a,0xd4,0xfa,0xf9,0x8d,0x20,0xaa,0x0b,0x2a,0x18,0x38,0xe7,0x91,0x8b,0x3f,0x5f,0x81,0xf0,0xc4,0x3e,0x11,0x11,0x02,0xe5,0x95,0x1d,0x9d,0xf4,0x56,0x60,0x2b,0x00,0x74,0xa7,0x9f,0xbc,0xae,0xec,0x0f,0xdd,0x97,0xdb,0xb3,0x37,0xbc,0xe6,0xbd,0xd9,0x4f,0xb0,0x09,0x21,0x0e,0xce,0xc7,0xc0,0x38,0x02,0x23,0x00,0xb8,0x7e,0x98,0x53,0xfb,0x73,0x04};
int main(void)
{
 uint64_t expanded=123;
 assert(c3_bis_crypto_counter_expand(UINT64_C(0x123456ffff),0,&expanded) && expanded==UINT64_C(0x1234570000));
 assert(c3_bis_crypto_counter_expand(expanded,0,&expanded) && expanded==UINT64_C(0x1234570000));
 assert(!c3_bis_crypto_counter_expand(expanded,0xffff,&expanded) && expanded==UINT64_C(0x1234570000));
 assert(!c3_bis_crypto_counter_expand(expanded,0x8000,&expanded));
 assert(c3_bis_crypto_counter_expand((UINT64_C(1)<<39)-1u,0,&expanded) && expanded==0);
 uint8_t key[16];assert(c3_bis_crypto_gsk(code,gskd,key));assert(!memcmp(key,expected_key,16));
 assert(!c3_bis_crypto_gsk(NULL,gskd,key));
 uint8_t wire[58]={0};for(unsigned i=0;i<8;++i) wire[33+i]=(uint8_t)(i+1);
 memcpy(wire+41,gskd,16);
 c3_biginfo_t info;c3_biginfo_security_t security;
 assert(c3_biginfo_decode(wire,57,&info)==C3_BIGINFO_ENCRYPTED_UNSUPPORTED);
 assert(c3_biginfo_security_decode(wire,57,&info,&security)==C3_BIGINFO_OK);
 assert(security.encrypted && !memcmp(security.giv,wire+33,8) && !memcmp(security.gskd,gskd,16));
 assert(c3_biginfo_security_decode(wire,58,&info,&security)==C3_BIGINFO_BAD_LENGTH && security.encrypted);
 c3_bis_crypto_t ctx={0};assert(c3_bis_crypto_init(&ctx,code,&security,0x61f370e9));
 uint8_t out[200];size_t length=999;
 assert(c3_bis_crypto_decrypt(&ctx,UINT64_C(0x123456789a),0x3c,cipher,sizeof cipher,out,sizeof out,&length));
 assert(length==200);for(unsigned i=0;i<200;++i) assert(out[i]==i);
 /* Retransmission header bits are excluded from AAD; same counter works. */
 assert(c3_bis_crypto_decrypt(&ctx,UINT64_C(0x123456789a),0,cipher,sizeof cipher,out,sizeof out,&length));
 uint8_t bad[204];memcpy(bad,cipher,sizeof bad);bad[203]^=1;
 memset(out,0xa5,sizeof out);length=999;
 assert(!c3_bis_crypto_decrypt(&ctx,UINT64_C(0x123456789a),0,bad,sizeof bad,out,sizeof out,&length));
 assert(length==999);for(unsigned i=0;i<200;++i) assert(out[i]==0xa5 && ctx.scratch[i]==0);
 assert(!c3_bis_crypto_decrypt(&ctx,UINT64_C(0x123456789b),0,cipher,sizeof cipher,out,sizeof out,&length));
 assert(!c3_bis_crypto_decrypt(&ctx,UINT64_C(0x123456789a),3,cipher,sizeof cipher,out,sizeof out,&length));
 assert(!c3_bis_crypto_decrypt(&ctx,UINT64_C(1)<<39,0,cipher,sizeof cipher,out,sizeof out,&length));
 assert(!c3_bis_crypto_decrypt(&ctx,0,0,cipher,4,out,sizeof out,&length));
 assert(!c3_bis_crypto_decrypt(&ctx,0,0,cipher,sizeof cipher,out,199,&length));
 uint8_t wrong[16];memcpy(wrong,code,16);wrong[0]^=1;
 assert(c3_bis_crypto_init(&ctx,wrong,&security,0x61f370e9));
 assert(!c3_bis_crypto_decrypt(&ctx,UINT64_C(0x123456789a),0,cipher,sizeof cipher,out,sizeof out,&length));

 /* Differential test against TinyCrypt CCM across block boundaries and LC3 frame sizes. */
 assert(c3_bis_crypto_init(&ctx,code,&security,0x61f370e9));
 static const unsigned sizes[]={1u,15u,16u,17u,31u,32u,33u,100u,120u,200u};
 struct tc_aes_key_sched_struct ref_aes;
 assert(tc_aes128_set_encrypt_key(&ref_aes,expected_key)==TC_CRYPTO_SUCCESS);
 for(unsigned si=0;si<sizeof(sizes)/sizeof(sizes[0]);++si) {
  unsigned plen=sizes[si];
  uint64_t ctr=UINT64_C(0x1020304000)+si;
  uint8_t header=0x3du; /* AAD bits = 0x01; upper CSSN/CSTF bits excluded */
  uint8_t aad=header&0xc3u;
  uint8_t nonce[13];
  for(unsigned i=0;i<5;++i) nonce[i]=(uint8_t)(ctr>>(8*i));
  nonce[4]|=0x80u;
  memcpy(nonce+5,ctx.iv,8);
  uint8_t plain_in[200],ref_cipher[204];
  for(unsigned i=0;i<plen;++i) plain_in[i]=(uint8_t)((i*37u+si)^0x5au);
  struct tc_ccm_mode_struct ref_ccm;
  assert(tc_ccm_config(&ref_ccm,&ref_aes,nonce,13,4)==TC_CRYPTO_SUCCESS);
  assert(tc_ccm_generation_encryption(ref_cipher,plen+4u,&aad,1u,plain_in,plen,&ref_ccm)==TC_CRYPTO_SUCCESS);

  memset(out,0,sizeof out);length=0;
  assert(c3_bis_crypto_decrypt(&ctx,ctr,header,ref_cipher,plen+4u,out,sizeof out,&length));
  assert(length==plen && !memcmp(out,plain_in,plen));
  for(unsigned i=0;i<sizeof ctx.scratch;++i) assert(ctx.scratch[i]==0);

  /* Flip 1 bit in payload -> fail closed. */
  ref_cipher[0]^=1u;
  memset(out,0x5a,sizeof out);length=777;
  assert(!c3_bis_crypto_decrypt(&ctx,ctr,header,ref_cipher,plen+4u,out,sizeof out,&length));
  assert(length==777 && out[0]==0x5a);
  for(unsigned i=0;i<sizeof ctx.scratch;++i) assert(ctx.scratch[i]==0);
  ref_cipher[0]^=1u;

  /* Flip 1 bit in MIC -> fail closed. */
  ref_cipher[plen+3u]^=1u;
  assert(!c3_bis_crypto_decrypt(&ctx,ctr,header,ref_cipher,plen+4u,out,sizeof out,&length));
  assert(length==777 && out[0]==0x5a);
  for(unsigned i=0;i<sizeof ctx.scratch;++i) assert(ctx.scratch[i]==0);
  ref_cipher[plen+3u]^=1u;

  /* Changed AAD -> fail closed. */
  assert(!c3_bis_crypto_decrypt(&ctx,ctr,(uint8_t)(header^1u),ref_cipher,plen+4u,out,sizeof out,&length));
  assert(length==777 && out[0]==0x5a);
  for(unsigned i=0;i<sizeof ctx.scratch;++i) assert(ctx.scratch[i]==0);
 }

 c3_bis_crypto_clear(&ctx);assert(!ctx.ready);
 assert(!c3_bis_crypto_decrypt(&ctx,0,0,cipher,sizeof cipher,out,sizeof out,&length));
 assert(c3_biginfo_security_decode(wire,33,&info,&security)==C3_BIGINFO_OK && !security.encrypted);
 assert(!c3_bis_crypto_init(&ctx,code,&security,0x61f370e9));
 return 0;
}
