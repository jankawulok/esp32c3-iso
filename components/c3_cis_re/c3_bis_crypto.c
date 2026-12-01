#include "c3_bis_crypto.h"
#include <string.h>

#if defined(ESP_PLATFORM) && !defined(C3_BIS_CRYPTO_SW_AES)
#include "soc/soc_caps.h"
#endif

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) {
        *v++ = 0;
    }
}

#if defined(ESP_PLATFORM) && !defined(C3_BIS_CRYPTO_SW_AES) && SOC_AES_SUPPORTED
#include "esp_crypto_lock.h"
#include "esp_crypto_periph_clk.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "hal/aes_hal.h"
#include "hal/aes_types.h"

typedef struct {
    bool active;
} aes128_session_t;

static bool aes128_begin(aes128_session_t *s, const uint8_t key[16])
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

static void aes128_block(aes128_session_t *s, const uint8_t in[16], uint8_t out[16])
{
    (void)s;
    aes_hal_transform_block(in, out);
}

static void aes128_end(aes128_session_t *s)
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
} aes128_session_t;

static bool aes128_begin(aes128_session_t *s, const uint8_t key[16])
{
    return s && key && tc_aes128_set_encrypt_key(&s->sched, key) == TC_CRYPTO_SUCCESS;
}

static void aes128_block(aes128_session_t *s, const uint8_t in[16], uint8_t out[16])
{
    (void)tc_aes_encrypt(out, in, &s->sched);
}

static void aes128_end(aes128_session_t *s)
{
    if (s) {
        wipe(&s->sched, sizeof s->sched);
    }
}
#endif

static void gf128_dbl(const uint8_t in[16], uint8_t out[16])
{
    uint8_t carry = 0u;
    for (int i = 15; i >= 0; --i) {
        uint8_t b = in[i];
        out[i] = (uint8_t)((b << 1) | carry);
        carry = (uint8_t)(b >> 7);
    }
    if (in[0] & 0x80u) {
        out[15] ^= 0x87u;
    }
}

/* RFC 4493 AES-CMAC-128 using a single acquired AES-128 session. */
static bool cmac(const uint8_t key[16], const uint8_t *data, unsigned n, uint8_t out[16])
{
    aes128_session_t sess;
    if (!aes128_begin(&sess, key)) {
        return false;
    }
    uint8_t zero[16] = {0}, l[16], k1[16], k2[16], x[16] = {0}, y[16], m_last[16];
    aes128_block(&sess, zero, l);
    gf128_dbl(l, k1);
    gf128_dbl(k1, k2);

    unsigned num_blocks = n ? (n + 15u) / 16u : 1u;
    bool complete = n != 0u && (n % 16u) == 0u;
    for (unsigned blk = 0u; blk + 1u < num_blocks; ++blk) {
        for (unsigned i = 0u; i < 16u; ++i) {
            y[i] = (uint8_t)(x[i] ^ data[blk * 16u + i]);
        }
        aes128_block(&sess, y, x);
    }
    unsigned off = (num_blocks - 1u) * 16u;
    if (complete) {
        for (unsigned i = 0u; i < 16u; ++i) {
            m_last[i] = (uint8_t)(data[off + i] ^ k1[i]);
        }
    } else {
        unsigned rem = n - off;
        memset(m_last, 0, sizeof m_last);
        if (rem) {
            memcpy(m_last, data + off, rem);
        }
        m_last[rem] = 0x80u;
        for (unsigned i = 0u; i < 16u; ++i) {
            m_last[i] ^= k2[i];
        }
    }
    for (unsigned i = 0u; i < 16u; ++i) {
        y[i] = (uint8_t)(x[i] ^ m_last[i]);
    }
    aes128_block(&sess, y, out);

    aes128_end(&sess);
    wipe(l, sizeof l);
    wipe(k1, sizeof k1);
    wipe(k2, sizeof k2);
    wipe(x, sizeof x);
    wipe(y, sizeof y);
    wipe(m_last, sizeof m_last);
    return true;
}

c3_biginfo_result_t c3_biginfo_security_decode(const uint8_t *data, size_t n,
    c3_biginfo_t *out, c3_biginfo_security_t *security)
{
    if (!data || !out || !security) {
        return C3_BIGINFO_BAD_ARGUMENT;
    }
    if (n != 33 && n != 57) {
        return C3_BIGINFO_BAD_LENGTH;
    }
    c3_biginfo_t info;
    c3_biginfo_security_t next = {.encrypted = n == 57};
    c3_biginfo_result_t rc = c3_biginfo_decode(data, 33, &info);
    if (rc != C3_BIGINFO_OK) {
        return rc;
    }
    if (next.encrypted) {
        memcpy(next.giv, data + 33, 8);
        memcpy(next.gskd, data + 41, 16);
    }
    *out = info;
    *security = next;
    return C3_BIGINFO_OK;
}

bool c3_bis_crypto_gsk(const uint8_t code[16], const uint8_t gskd[16], uint8_t out[16])
{
    if (!code || !gskd || !out) {
        return false;
    }
    static const uint8_t salt[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x42, 0x49, 0x47, 0x31};
    static const uint8_t big2[4] = {0x42, 0x49, 0x47, 0x32}, big3[4] = {0x42, 0x49, 0x47, 0x33};
    uint8_t reversed[16], s[16], igltk[16], gltk[16], ik[16], key[16];
    for (unsigned i = 0u; i < 16u; ++i) {
        reversed[i] = code[15u - i];
        s[i] = gskd[15u - i];
    }
    bool ok = cmac(salt, reversed, 16u, igltk) && cmac(igltk, big2, 4u, gltk) &&
              cmac(s, gltk, 16u, ik) && cmac(ik, big3, 4u, key);
    if (ok) {
        memcpy(out, key, 16u);
    }
    wipe(reversed, sizeof reversed);
    wipe(s, sizeof s);
    wipe(igltk, sizeof igltk);
    wipe(gltk, sizeof gltk);
    wipe(ik, sizeof ik);
    wipe(key, sizeof key);
    return ok;
}

bool c3_bis_crypto_init(c3_bis_crypto_t *ctx, const uint8_t code[16],
    const c3_biginfo_security_t *security, uint32_t aa)
{
    if (!ctx || !code || !security || !security->encrypted) {
        return false;
    }
    c3_bis_crypto_t next = {0};
    bool ok = c3_bis_crypto_gsk(code, security->gskd, next.key);
    if (ok) {
        memcpy(next.iv, security->giv, 8);
        for (unsigned i = 0u; i < 4u; ++i) {
            next.iv[i] ^= (uint8_t)(aa >> (8u * i));
        }
        next.ready = true;
        *ctx = next;
    }
    wipe(&next, sizeof next);
    return ok;
}

void c3_bis_crypto_clear(c3_bis_crypto_t *ctx)
{
    if (ctx) {
        wipe(ctx, sizeof *ctx);
    }
}

/* RFC 3610 AES-CCM-128 decrypt + verify (M=4, L=2, nonce=13B, aad=1B). */
bool c3_bis_crypto_decrypt(c3_bis_crypto_t *ctx, uint64_t counter, uint8_t header,
    const uint8_t *cipher, size_t n, uint8_t *out, size_t capacity, size_t *length)
{
    if (!ctx || !ctx->ready || !cipher || !out || !length ||
        counter >= (UINT64_C(1) << 39) || (header & 0xc0u) ||
        n <= 4u || n > 4u + C3_BIS_CRYPTO_MAX_PLAIN || capacity < n - 4u) {
        return false;
    }
    size_t plen = n - 4u;
    uint8_t nonce[13];
    for (unsigned i = 0u; i < 5u; ++i) {
        nonce[i] = (uint8_t)(counter >> (8u * i));
    }
    nonce[4] |= 0x80u;
    memcpy(nonce + 5u, ctx->iv, 8u);
    uint8_t aad = header & 0xc3u; /* CSSN/CSTF excluded by CoreVol6PartE2.2. */

    aes128_session_t sess;
    if (!aes128_begin(&sess, ctx->key)) {
        wipe(nonce, sizeof nonce);
        return false;
    }

    uint8_t a[16], s0[16], s[16], tag[4], b[16], x[16];
    a[0] = 0x01u;
    memcpy(a + 1u, nonce, 13u);
    a[14] = 0u;
    a[15] = 0u;
    aes128_block(&sess, a, s0);
    for (unsigned i = 0u; i < 4u; ++i) {
        tag[i] = (uint8_t)(cipher[plen + i] ^ s0[i]);
    }

    for (size_t off = 0u; off < plen; off += 16u) {
        uint16_t ctr = (uint16_t)(off / 16u + 1u);
        a[14] = (uint8_t)(ctr >> 8);
        a[15] = (uint8_t)ctr;
        aes128_block(&sess, a, s);
        size_t chunk = plen - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        for (size_t i = 0u; i < chunk; ++i) {
            ctx->scratch[off + i] = (uint8_t)(cipher[off + i] ^ s[i]);
        }
    }

    b[0] = 0x49u; /* Adata=1 (0x40), M'=1 (0x08), L'=1 (0x01) */
    memcpy(b + 1u, nonce, 13u);
    b[14] = (uint8_t)(plen >> 8);
    b[15] = (uint8_t)plen;
    aes128_block(&sess, b, x);

    memset(b, 0, sizeof b);
    b[0] = 0x00u;
    b[1] = 0x01u;
    b[2] = aad;
    for (unsigned i = 0u; i < 16u; ++i) {
        b[i] ^= x[i];
    }
    aes128_block(&sess, b, x);

    for (size_t off = 0u; off < plen; off += 16u) {
        size_t chunk = plen - off;
        if (chunk > 16u) {
            chunk = 16u;
        }
        memcpy(b, x, sizeof b);
        for (size_t i = 0u; i < chunk; ++i) {
            b[i] ^= ctx->scratch[off + i];
        }
        aes128_block(&sess, b, x);
    }

    uint8_t diff = 0u;
    for (unsigned i = 0u; i < 4u; ++i) {
        diff |= (uint8_t)(x[i] ^ tag[i]);
    }
    bool ok = (diff == 0u);
    aes128_end(&sess);

    if (ok) {
        memcpy(out, ctx->scratch, plen);
        *length = plen;
    }
    wipe(ctx->scratch, sizeof ctx->scratch);
    wipe(nonce, sizeof nonce);
    wipe(a, sizeof a);
    wipe(s0, sizeof s0);
    wipe(s, sizeof s);
    wipe(tag, sizeof tag);
    wipe(b, sizeof b);
    wipe(x, sizeof x);
    return ok;
}

bool c3_bis_crypto_counter_expand(uint64_t reference, uint16_t low, uint64_t *out)
{
    const uint64_t mask = (UINT64_C(1) << 39) - 1u;
    if (!out || reference > mask) {
        return false;
    }
    uint16_t advance = (uint16_t)(low - (uint16_t)reference);
    if (advance >= 0x8000u) {
        return false;
    }
    *out = (reference + advance) & mask;
    return true;
}
