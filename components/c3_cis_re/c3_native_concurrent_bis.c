#include "c3_native_concurrent_bis.h"
#include <stddef.h>
#include <string.h>

#ifdef portENTER_CRITICAL_SAFE
#define CONC_LOCK(m) portENTER_CRITICAL_SAFE(m)
#define CONC_UNLOCK(m) portEXIT_CRITICAL_SAFE(m)
#else
#define CONC_LOCK(m) portENTER_CRITICAL(m)
#define CONC_UNLOCK(m) portEXIT_CRITICAL(m)
#endif

esp_err_t c3_native_concurrent_bis_init(c3_native_concurrent_bis_t *ctx,
                                        const c3_biginfo_t *info,
                                        uint16_t sdu_bytes,
                                        c3_native_concurrent_anchor_fn_t anchor_fn,
                                        void *anchor_ctx)
{
    if (!ctx || !info || !sdu_bytes || sdu_bytes > C3_BIS_SDU_BYTES || !info->iso_interval) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t rc = c3_native_iso_relay_configure_size(info, sdu_bytes);
    if (rc != ESP_OK) {
        return rc;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->info = *info;
    ctx->sdu_bytes = sdu_bytes;
    ctx->interval_hus = (uint32_t)info->iso_interval * 2500u;
    ctx->anchor_fn = anchor_fn;
    ctx->anchor_ctx = anchor_ctx;
    ctx->lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    ctx->active = true;
    return ESP_OK;
}

void c3_native_concurrent_bis_clear_crypto(c3_native_concurrent_bis_t *ctx)
{
    if (!ctx) {
        return;
    }
    c3_bis_crypto_clear(&ctx->crypto[0]);
    c3_bis_crypto_clear(&ctx->crypto[1]);
    ctx->crypto_enabled = false;
}

esp_err_t c3_native_concurrent_bis_enable_crypto(c3_native_concurrent_bis_t *ctx,
                                                 const uint8_t bcode[16],
                                                 const c3_biginfo_security_t *sec,
                                                 const uint32_t bis_aa[2])
{
    if (!ctx || !bcode || !sec || !sec->encrypted || !bis_aa || !bis_aa[0]) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xPortInIsrContext() || !ctx->active) {
        return ESP_ERR_INVALID_STATE;
    }
    c3_native_concurrent_bis_clear_crypto(ctx);
    if (!c3_bis_crypto_init(&ctx->crypto[0], bcode, sec, bis_aa[0])) {
        c3_native_concurrent_bis_clear_crypto(ctx);
        return ESP_FAIL;
    }
    if (bis_aa[1] && !c3_bis_crypto_init(&ctx->crypto[1], bcode, sec, bis_aa[1])) {
        c3_native_concurrent_bis_clear_crypto(ctx);
        return ESP_FAIL;
    }
    ctx->crypto_failures = 0u;
    ctx->crypto_enabled = true;
    return ESP_OK;
}

static bool enqueue_rx(uint8_t bis,
                       uint64_t counter,
                       uint8_t header,
                       const uint8_t *data,
                       unsigned length,
                       void *context,
                       bool encrypted)
{
    c3_native_concurrent_bis_t *ctx = context;
    if (!ctx || !ctx->active || bis < 1u || bis > 2u || !data || !length) {
        return false;
    }
    if (encrypted) {
        if (length < 5u || length > (unsigned)ctx->sdu_bytes + 4u ||
            length > C3_NATIVE_CONCURRENT_MAX_WIRE) {
            return false;
        }
    } else if (length > ctx->sdu_bytes) {
        return false;
    }

    uint64_t anchor_hus = 0u;
    bool have_anchor = false;
    if (ctx->anchor_fn) {
        have_anchor = ctx->anchor_fn(counter, &anchor_hus, ctx->anchor_ctx);
        if (have_anchor) {
            anchor_hus %= C3_BIS_SDU_CLOCK_WRAP;
        }
    }

    bool stored = false;
    CONC_LOCK(&ctx->lock);
    if ((ctx->head - ctx->tail) < C3_NATIVE_CONCURRENT_RING_CAP) {
        c3_native_concurrent_sdu_t *slot = &ctx->ring[ctx->head % C3_NATIVE_CONCURRENT_RING_CAP];
        slot->counter = counter;
        slot->anchor_hus = anchor_hus;
        slot->length = (uint16_t)length;
        slot->bis = bis;
        slot->header = header;
        slot->have_anchor = have_anchor;
        slot->encrypted = encrypted;
        memcpy(slot->data, data, length);
        ++ctx->head;
        ++ctx->rx_queued;
        stored = true;
    } else {
        ++ctx->ring_drops;
    }
    CONC_UNLOCK(&ctx->lock);
    return stored;
}

bool c3_native_concurrent_bis_on_rx(uint8_t bis,
                                    uint64_t counter,
                                    const uint8_t *data,
                                    unsigned length,
                                    void *context)
{
    return enqueue_rx(bis, counter, 0u, data, length, context, false);
}

bool c3_native_concurrent_bis_on_rx_pdu(uint8_t bis,
                                        uint64_t counter,
                                        uint8_t header,
                                        const uint8_t *data,
                                        unsigned length,
                                        void *context)
{
    c3_native_concurrent_bis_t *ctx = context;
    bool enc = ctx && ctx->crypto_enabled;
    return enqueue_rx(bis, counter, header, data, length, context, enc);
}

unsigned c3_native_concurrent_bis_drain(c3_native_concurrent_bis_t *ctx,
                                        unsigned max_items)
{
    if (!ctx || !c3_native_iso_relay_owner_ready()) {
        return 0u;
    }
    unsigned drained = 0u;
    while (drained < max_items) {
        c3_native_concurrent_sdu_t item;
        bool has_item = false;
        CONC_LOCK(&ctx->lock);
        if (ctx->head != ctx->tail) {
            item = ctx->ring[ctx->tail % C3_NATIVE_CONCURRENT_RING_CAP];
            ++ctx->tail;
            has_item = true;
        }
        CONC_UNLOCK(&ctx->lock);
        if (!has_item) {
            break;
        }

        unsigned idx = (unsigned)(item.bis - 1u);
        uint8_t plain[C3_BIS_SDU_BYTES];
        const uint8_t *payload = item.data;
        uint16_t payload_len = item.length;
        if (item.encrypted) {
            size_t plain_len = 0u;
            if (!ctx->crypto_enabled ||
                !c3_bis_crypto_decrypt(&ctx->crypto[idx], item.counter, item.header,
                                       item.data, item.length, plain, sizeof(plain), &plain_len) ||
                plain_len == 0u || plain_len > ctx->sdu_bytes) {
                ++ctx->crypto_failures;
                continue;
            }
            payload = plain;
            payload_len = (uint16_t)plain_len;
        }

        uint64_t anchor = 0u;
        bool anchor_ok = item.have_anchor;
        if (anchor_ok) {
            anchor = item.anchor_hus % C3_BIS_SDU_CLOCK_WRAP;
        } else if (ctx->have_anchor[idx] && item.counter >= ctx->next_counter[idx] - 1u) {
            uint64_t prev_counter = ctx->next_counter[idx] - 1u;
            uint64_t delta = (item.counter - prev_counter) * (uint64_t)ctx->interval_hus;
            anchor = (ctx->last_anchor_hus[idx] + delta) % C3_BIS_SDU_CLOCK_WRAP;
            anchor_ok = true;
        }

        if (ctx->have_counter[idx] && item.counter > ctx->next_counter[idx]) {
            uint64_t missing = item.counter - ctx->next_counter[idx];
            if (missing > C3_NATIVE_CONCURRENT_MAX_GAP) {
                missing = C3_NATIVE_CONCURRENT_MAX_GAP;
            }
            for (uint64_t m = 0u; m < missing; ++m) {
                uint64_t mc = ctx->next_counter[idx] + m;
                uint64_t l_anchor = 0u;
                if (ctx->have_anchor[idx]) {
                    uint64_t prev_counter = ctx->next_counter[idx] - 1u;
                    l_anchor = (ctx->last_anchor_hus[idx] +
                                (mc - prev_counter) * (uint64_t)ctx->interval_hus) %
                               C3_BIS_SDU_CLOCK_WRAP;
                }
                c3_bis_receiver_frame_t lost = {
                    .payload = NULL,
                    .length = 0u,
                    .valid = false,
                    .event_counter = (uint16_t)(mc & 0xFFFFu),
                    .anchor_hus = l_anchor,
                    .selected_subevent = 0u,
                };
                c3_native_iso_relay_frame_bis(item.bis, &lost);
                ++ctx->drained_lost;
            }
        }

        c3_bis_receiver_frame_t frame = {
            .payload = payload,
            .length = payload_len,
            .valid = true,
            .event_counter = (uint16_t)(item.counter & 0xFFFFu),
            .anchor_hus = anchor,
            .selected_subevent = 0u,
        };
        c3_native_iso_relay_frame_bis(item.bis, &frame);
        ctx->next_counter[idx] = item.counter + 1u;
        ctx->have_counter[idx] = true;
        if (anchor_ok) {
            ctx->last_anchor_hus[idx] = anchor;
            ctx->have_anchor[idx] = true;
        }
        ++ctx->drained_valid;
        ++drained;
    }
    return drained;
}

void c3_native_concurrent_bis_finish(c3_native_concurrent_bis_t *ctx,
                                     uint8_t reason)
{
    if (!ctx) {
        return;
    }
    (void)c3_native_concurrent_bis_drain(ctx, C3_NATIVE_CONCURRENT_RING_CAP);
    c3_native_concurrent_bis_clear_crypto(ctx);
    ctx->active = false;
    c3_native_iso_relay_disconnected(reason);
}
