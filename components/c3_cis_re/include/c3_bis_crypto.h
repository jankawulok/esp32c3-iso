#pragma once
#include "c3_biginfo.h"
#include <tinycrypt/aes.h>
#define C3_BIS_CRYPTO_MAX_PLAIN 200u
/* Standard encrypted BIGInfo extension. Wire/HCI octet order retained. Separate
 * from live unencrypted transport admission until ciphertext capture is proved. */
typedef struct { bool encrypted;uint8_t giv[8],gskd[16]; } c3_biginfo_security_t;
c3_biginfo_result_t c3_biginfo_security_decode(const uint8_t *,size_t,
    c3_biginfo_t *,c3_biginfo_security_t *);
/* Broadcast_Code and GSKD are HCI/on-air least-significant-octet first. GSK
 * output is AES key byte order. No code/key logging or allocation. */
bool c3_bis_crypto_gsk(const uint8_t code[16],const uint8_t gskd[16],uint8_t gsk[16]);
typedef struct {
    struct tc_aes_key_sched_struct aes;
    uint8_t iv[8],scratch[C3_BIS_CRYPTO_MAX_PLAIN];
    bool ready;
} c3_bis_crypto_t;
/* One normal task owns context. Initialize once per BIG/BIS AA (control uses
 * its own AA). Never call crypto from controller ISR. No retained input pointers. */
bool c3_bis_crypto_init(c3_bis_crypto_t *,const uint8_t code[16],
    const c3_biginfo_security_t *,uint32_t access_address);
void c3_bis_crypto_clear(c3_bis_crypto_t *);
/* Caller supplies exact39bit BIS payload counter; repetitions reuse counter.
 * Input ciphertext includes4byte MIC. Empty unencrypted PDUs handled elsewhere.
 * Output/length unchanged on rejection or failed MIC; plaintext staged privately
 * until authenticated, then copied. Output must not alias context scratch. */
bool c3_bis_crypto_decrypt(c3_bis_crypto_t *,uint64_t counter,uint8_t header,
    const uint8_t *cipher,size_t wire_length,uint8_t *plain,size_t capacity,size_t *length);

/* Preview full counter from trusted scheduler low16 metadata and an exact
 * authenticated/reference39bit counter. Only forward distances below half a
 * low16 wrap are unambiguous. Duplicates reuse the reference. No state mutation. */
bool c3_bis_crypto_counter_expand(uint64_t reference,uint16_t low,uint64_t *out);
