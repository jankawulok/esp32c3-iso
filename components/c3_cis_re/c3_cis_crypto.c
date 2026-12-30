#include "c3_cis_crypto.h"
#include <string.h>

#if defined(ESP_PLATFORM) && !defined(C3_CIS_CRYPTO_SW_AES)
#include "soc/soc_caps.h"
#endif

static void cis_wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) {
        *v++ = 0u;
    }
}

#if defined(ESP_PLATFORM) && !defined(C3_CIS_CRYPTO_SW_AES) && SOC_AES_SUPPORTED
#include "esp_crypto_lock.h"
#include "esp_crypto_periph_clk.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "hal/aes_hal.h"
#include "hal/aes_types.h"

typedef struct {
    bool active;
} cis_aes_session_t;

static bool cis_aes_begin(cis_aes_session_t *s, const uint8_t key[16])
{
    if (!s || !key || xPortInIsrContext()) {
        return false;
    }
    s->active = false;
    esp_crypto_sha_aes_lock_acquire();
    esp_crypto_aes_enable_periph_clk(true);
    if (aes_hal_setkey(key, 16u, ESP_AES_ENCRYPT) != 16u) {
        esp_crypto_aes_enable_periph_clk(false);
        esp_crypto_sha_aes_lock_release();
        return false;
    }
    s->active = true;
    return true;
}

static void cis_aes_block(cis_aes_session_t *s, const uint8_t in[16], uint8_t out[16])
{
    (void)s;
    aes_hal_transform_block(in, out);
}

static void cis_aes_end(cis_aes_session_t *s)
{
    if (!s || !s->active) {
        return;
    }
    static const uint8_t zero[16] = {0};
    (void)aes_hal_setkey(zero, 16u, ESP_AES_ENCRYPT);
    esp_crypto_aes_enable_periph_clk(false);
    esp_crypto_sha_aes_lock_release();
    s->active = false;
}
#else
#include <tinycrypt/aes.h>
#include <tinycrypt/constants.h>

typedef struct {
    struct tc_aes_key_sched_struct sched;
} cis_aes_session_t;

static bool cis_aes_begin(cis_aes_session_t *s, const uint8_t key[16])
{
    return s && key && tc_aes128_set_encrypt_key(&s->sched, key) == TC_CRYPTO_SUCCESS;
}

static void cis_aes_block(cis_aes_session_t *s, const uint8_t in[16], uint8_t out[16])
{
    (void)tc_aes_encrypt(out, in, &s->sched);
}

static void cis_aes_end(cis_aes_session_t *s)
{
    if (s) {
        cis_wipe(&s->sched, sizeof(s->sched));
    }
}
#endif

static void build_nonce(const c3_cis_crypto_t *ctx,
                        uint64_t counter,
                        bool dir_c_to_p,
                        uint8_t nonce[13])
{
    for (unsigned i = 0u; i < 5u; ++i) {
        nonce[i] = (uint8_t)(counter >> (8u * i));
    }
    nonce[4] = (uint8_t)((nonce[4] & 0x7fu) | (dir_c_to_p ? 0x80u : 0x00u));
    memcpy(nonce + 5u, ctx->iv, 8u);
}

bool c3_cis_crypto_init(c3_cis_crypto_t *ctx,
                        const uint8_t sk_msb[16],
                        const uint8_t iv_acl_le[8],
                        uint32_t cis_aa)
{
    if (!ctx || !sk_msb || !iv_acl_le || cis_aa == 0u) {
        return false;
    }
    c3_cis_crypto_t next = {0};
    memcpy(next.key, sk_msb, 16u);
    memcpy(next.iv, iv_acl_le, 8u);
    for (unsigned i = 0u; i < 4u; ++i) {
        next.iv[i] ^= (uint8_t)(cis_aa >> (8u * i));
    }
    next.ready = true;
    *ctx = next;
    cis_wipe(&next, sizeof(next));
    return true;
}

void c3_cis_crypto_clear(c3_cis_crypto_t *ctx)
{
    if (ctx) {
        cis_wipe(ctx, sizeof(*ctx));
    }
}

bool c3_cis_crypto_encrypt(c3_cis_crypto_t *ctx,
                           uint64_t payload_counter,
                           bool dir_c_to_p,
                           uint8_t header_byte0,
                           const uint8_t *plain,
                           size_t plain_len,
                           uint8_t *out,
                           size_t out_capacity,
                           size_t *out_len)
{
    if (!ctx || !ctx->ready || !out || !out_len ||
        payload_counter >= (UINT64_C(1) << 39) ||
        plain_len > C3_CIS_CRYPTO_MAX_PLAIN ||
        (plain_len > 0u && !plain)) {
        return false;
    }
    if (plain_len == 0u) {
        *out_len = 0u;
        return true;
    }
    if (out_capacity < plain_len + C3_CIS_CRYPTO_MIC_LEN) {
        return false;
    }

    uint8_t nonce[13];
    build_nonce(ctx, payload_counter, dir_c_to_p, nonce);
    uint8_t aad = (uint8_t)(header_byte0 & C3_CIS_CRYPTO_AAD_MASK);

    cis_aes_session_t sess;
    if (!cis_aes_begin(&sess, ctx->key)) {
        cis_wipe(nonce, sizeof(nonce));
        return false;
    }

    /* CBC-MAC over B0 || AAD || plain. */
    uint8_t b[16], x[16], a[16], s0[16], s[16];
    b[0] = 0x49u; /* Adata=1 (0x40), M'=1 (0x08 -> 4B MIC), L'=1 (0x01 -> 2B len) */
    memcpy(b + 1u, nonce, 13u);
    b[14] = (uint8_t)(plain_len >> 8);
    b[15] = (uint8_t)plain_len;
    cis_aes_block(&sess, b, x);

    memset(b, 0, sizeof(b));
    b[0] = 0x00u;
    b[1] = 0x01u;
    b[2] = aad;
    for (unsigned i = 0u; i < 16u; ++i) {
        b[i] ^= x[i];
    }
    cis_aes_block(&sess, b, x);

    for (size_t off = 0u; off < plain_len; off += 16u) {
        size_t chunk = plain_len - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        memcpy(b, x, sizeof(b));
        for (size_t i = 0u; i < chunk; ++i) {
            b[i] ^= plain[off + i];
        }
        cis_aes_block(&sess, b, x);
    }

    /* CTR encrypt plain + MIC. */
    a[0] = 0x01u;
    memcpy(a + 1u, nonce, 13u);
    a[14] = 0u;
    a[15] = 0u;
    cis_aes_block(&sess, a, s0);

    for (size_t off = 0u; off < plain_len; off += 16u) {
        uint16_t ctr = (uint16_t)(off / 16u + 1u);
        a[14] = (uint8_t)(ctr >> 8);
        a[15] = (uint8_t)ctr;
        cis_aes_block(&sess, a, s);
        size_t chunk = plain_len - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        for (size_t i = 0u; i < chunk; ++i) {
            out[off + i] = (uint8_t)(plain[off + i] ^ s[i]);
        }
    }
    for (unsigned i = 0u; i < C3_CIS_CRYPTO_MIC_LEN; ++i) {
        out[plain_len + i] = (uint8_t)(x[i] ^ s0[i]);
    }
    *out_len = plain_len + C3_CIS_CRYPTO_MIC_LEN;

    cis_aes_end(&sess);
    cis_wipe(nonce, sizeof(nonce));
    cis_wipe(b, sizeof(b));
    cis_wipe(x, sizeof(x));
    cis_wipe(a, sizeof(a));
    cis_wipe(s0, sizeof(s0));
    cis_wipe(s, sizeof(s));
    return true;
}

bool c3_cis_crypto_decrypt(c3_cis_crypto_t *ctx,
                           uint64_t payload_counter,
                           bool dir_c_to_p,
                           uint8_t header_byte0,
                           const uint8_t *wire,
                           size_t wire_len,
                           uint8_t *out,
                           size_t out_capacity,
                           size_t *out_len)
{
    if (!ctx || !ctx->ready || !out || !out_len ||
        payload_counter >= (UINT64_C(1) << 39) ||
        (wire_len > 0u && !wire)) {
        return false;
    }
    if (wire_len == 0u) {
        *out_len = 0u;
        return true;
    }
    if (wire_len <= C3_CIS_CRYPTO_MIC_LEN ||
        wire_len > C3_CIS_CRYPTO_MAX_PLAIN + C3_CIS_CRYPTO_MIC_LEN) {
        return false;
    }
    size_t plen = wire_len - C3_CIS_CRYPTO_MIC_LEN;
    if (out_capacity < plen) {
        return false;
    }

    uint8_t nonce[13];
    build_nonce(ctx, payload_counter, dir_c_to_p, nonce);
    uint8_t aad = (uint8_t)(header_byte0 & C3_CIS_CRYPTO_AAD_MASK);

    cis_aes_session_t sess;
    if (!cis_aes_begin(&sess, ctx->key)) {
        cis_wipe(nonce, sizeof(nonce));
        return false;
    }

    uint8_t a[16], s0[16], s[16], tag[4], b[16], x[16];
    a[0] = 0x01u;
    memcpy(a + 1u, nonce, 13u);
    a[14] = 0u;
    a[15] = 0u;
    cis_aes_block(&sess, a, s0);
    for (unsigned i = 0u; i < C3_CIS_CRYPTO_MIC_LEN; ++i) {
        tag[i] = (uint8_t)(wire[plen + i] ^ s0[i]);
    }

    for (size_t off = 0u; off < plen; off += 16u) {
        uint16_t ctr = (uint16_t)(off / 16u + 1u);
        a[14] = (uint8_t)(ctr >> 8);
        a[15] = (uint8_t)ctr;
        cis_aes_block(&sess, a, s);
        size_t chunk = plen - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        for (size_t i = 0u; i < chunk; ++i) {
            ctx->scratch[off + i] = (uint8_t)(wire[off + i] ^ s[i]);
        }
    }

    b[0] = 0x49u;
    memcpy(b + 1u, nonce, 13u);
    b[14] = (uint8_t)(plen >> 8);
    b[15] = (uint8_t)plen;
    cis_aes_block(&sess, b, x);

    memset(b, 0, sizeof(b));
    b[0] = 0x00u;
    b[1] = 0x01u;
    b[2] = aad;
    for (unsigned i = 0u; i < 16u; ++i) {
        b[i] ^= x[i];
    }
    cis_aes_block(&sess, b, x);

    for (size_t off = 0u; off < plen; off += 16u) {
        size_t chunk = plen - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        memcpy(b, x, sizeof(b));
        for (size_t i = 0u; i < chunk; ++i) {
            b[i] ^= ctx->scratch[off + i];
        }
        cis_aes_block(&sess, b, x);
    }

    uint8_t diff = 0u;
    for (unsigned i = 0u; i < C3_CIS_CRYPTO_MIC_LEN; ++i) {
        diff |= (uint8_t)(x[i] ^ tag[i]);
    }
    bool ok = (diff == 0u);
    cis_aes_end(&sess);

    if (ok) {
        memcpy(out, ctx->scratch, plen);
        *out_len = plen;
    }
    cis_wipe(ctx->scratch, sizeof(ctx->scratch));
    cis_wipe(nonce, sizeof(nonce));
    cis_wipe(a, sizeof(a));
    cis_wipe(s0, sizeof(s0));
    cis_wipe(s, sizeof(s));
    cis_wipe(tag, sizeof(tag));
    cis_wipe(b, sizeof(b));
    cis_wipe(x, sizeof(x));
    return ok;
}

#if defined(ESP_PLATFORM) && defined(__riscv)
#include "esp_memory_utils.h"
extern uintptr_t *r_plf_funcs_p;

bool c3_cis_crypto_read_acl_cs(uint8_t link_id,
                               uint8_t sk_msb[16],
                               uint8_t iv_acl_le[8],
                               bool *out_encrypted)
{
    if (link_id >= 10u || !sk_msb || !iv_acl_le || !out_encrypted || !r_plf_funcs_p) {
        return false;
    }
    typedef void *(*emi_map_fn_t)(uint16_t);
    emi_map_fn_t em_map = (emi_map_fn_t)r_plf_funcs_p[188u / 4u];
    if (!em_map) {
        return false;
    }
    uint16_t cs_off = (uint16_t)(0x0400u + (uint16_t)link_id * 90u);
    const volatile uint8_t *cs = (const volatile uint8_t *)em_map(cs_off);
    if (!cs || !esp_ptr_in_dram((const void *)cs)) {
        return false;
    }
    uint16_t cs_word1 = (uint16_t)cs[2] | ((uint16_t)cs[3] << 8);
    bool enc = ((cs_word1 & 0x0300u) == 0x0300u); /* TXCRYPT_EN[9] & RXCRYPT_EN[8] */
    *out_encrypted = enc;
    if (enc) {
        for (unsigned i = 0u; i < 16u; ++i) {
            sk_msb[i] = cs[44u + i];
        }
        for (unsigned i = 0u; i < 8u; ++i) {
            iv_acl_le[i] = cs[60u + i];
        }
    } else {
        memset(sk_msb, 0, 16u);
        memset(iv_acl_le, 0, 8u);
    }
    return true;
}
#else
bool c3_cis_crypto_read_acl_cs(uint8_t link_id,
                               uint8_t sk_msb[16],
                               uint8_t iv_acl_le[8],
                               bool *out_encrypted)
{
    (void)link_id;
    (void)sk_msb;
    (void)iv_acl_le;
    if (out_encrypted) {
        *out_encrypted = false;
    }
    return false;
}
#endif
