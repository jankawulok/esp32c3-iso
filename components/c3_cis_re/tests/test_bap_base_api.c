#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp_ble_audio_bap_api.h"

typedef struct {
    unsigned sg_count;
    bool stop_on_first;
    const esp_ble_audio_bap_base_subgroup_t *subgroups[2];
} sg_iter_ctx_t;

typedef struct {
    unsigned bis_count;
    bool stop_on_first;
    uint8_t indexes[4];
    uint8_t first_len;
    const uint8_t *first_data;
} bis_iter_ctx_t;

static bool on_subgroup(const esp_ble_audio_bap_base_subgroup_t *sg, void *user_data)
{
    sg_iter_ctx_t *ctx = user_data;
    if (ctx->sg_count < 2u) {
        ctx->subgroups[ctx->sg_count] = sg;
    }
    ++ctx->sg_count;
    return !ctx->stop_on_first;
}

static bool on_bis(const esp_ble_audio_bap_base_subgroup_bis_t *bis, void *user_data)
{
    bis_iter_ctx_t *ctx = user_data;
    if (ctx->bis_count == 0u) {
        ctx->first_len = bis->data_len;
        ctx->first_data = bis->data;
    }
    if (ctx->bis_count < 4u) {
        ctx->indexes[ctx->bis_count] = bis->index;
    }
    ++ctx->bis_count;
    return !ctx->stop_on_first;
}

int main(void)
{
    /* AD Service Data (0x16): UUID 0x1851 LE + 1 subgroup with 2 BISes (LC3 48kHz, FL/FR) */
    static const uint8_t stereo_ad[] = {
        0x51, 0x18,                         /* Basic Audio Announcement UUID */
        0x40, 0x9c, 0x00,                   /* Presentation delay: 40000 us */
        0x01,                               /* 1 subgroup */
        0x02,                               /* num_bis = 2 */
        0x06, 0x00, 0x00, 0x00, 0x00,       /* LC3: id=6, cid=0, vid=0 */
        0x0a,                               /* codec cfg len = 10 */
        0x02, 0x01, 0x08,                   /* freq 48kHz */
        0x02, 0x02, 0x01,                   /* 10ms */
        0x03, 0x04, 0x64, 0x00,             /* 100 octets/frame */
        0x04,                               /* meta len = 4 */
        0x03, 0x02, 0x04, 0x00,             /* Streaming Audio Contexts = Media */
        0x01, 0x06, 0x05, 0x03, 0x01, 0x00, 0x00, 0x00, /* BIS 1: FL */
        0x02, 0x06, 0x05, 0x03, 0x02, 0x00, 0x00, 0x00, /* BIS 2: FR */
    };

    const esp_ble_audio_bap_base_t *base =
        esp_ble_audio_bap_base_get_base_from_ad(BT_DATA_SVC_DATA16, stereo_ad, sizeof(stereo_ad));
    assert(base != NULL);

    size_t sz = 0u;
    assert(esp_ble_audio_bap_base_get_size(base, &sz) == ESP_OK);
    assert(sz == sizeof(stereo_ad) - 2u);

    uint32_t pres_delay = 0u;
    assert(esp_ble_audio_bap_base_get_pres_delay(base, &pres_delay) == ESP_OK);
    assert(pres_delay == 40000u);

    uint8_t sg_count = 0u;
    assert(esp_ble_audio_bap_base_get_subgroup_count(base, &sg_count) == ESP_OK);
    assert(sg_count == 1u);

    uint32_t bis_mask = 0u;
    assert(esp_ble_audio_bap_base_get_bis_indexes(base, &bis_mask) == ESP_OK);
    assert(bis_mask == (ESP_BLE_ISO_BIS_INDEX_BIT(1) | ESP_BLE_ISO_BIS_INDEX_BIT(2)));

    sg_iter_ctx_t sg_ctx = {0};
    assert(esp_ble_audio_bap_base_foreach_subgroup(base, on_subgroup, &sg_ctx) == ESP_OK);
    assert(sg_ctx.sg_count == 1u && sg_ctx.subgroups[0] != NULL);

    const esp_ble_audio_bap_base_subgroup_t *sg0 = sg_ctx.subgroups[0];
    sg_ctx.sg_count = 0u;
    sg_ctx.stop_on_first = true;
    assert(esp_ble_audio_bap_base_foreach_subgroup(base, on_subgroup, &sg_ctx) == ESP_FAIL);
    assert(sg_ctx.sg_count == 1u);

    esp_ble_audio_bap_base_codec_id_t cid = {0};
    assert(esp_ble_audio_bap_base_get_subgroup_codec_id(sg0, &cid) == ESP_OK);
    assert(cid.id == 0x06u && cid.cid == 0u && cid.vid == 0u);

    uint8_t *sg_data = NULL, *sg_meta = NULL;
    assert(esp_ble_audio_bap_base_get_subgroup_codec_data(sg0, &sg_data) == ESP_OK);
    assert(sg_data != NULL && sg_data[0] == 0x02u && sg_data[2] == 0x08u);
    assert(esp_ble_audio_bap_base_get_subgroup_codec_meta(sg0, &sg_meta) == ESP_OK);
    assert(sg_meta != NULL && sg_meta[0] == 0x03u && sg_meta[1] == 0x02u);

    uint8_t cc_buf[32] = {0}, meta_buf[16] = {0};
    esp_ble_audio_codec_cfg_t cfg = {.data = cc_buf, .meta = meta_buf};
    assert(esp_ble_audio_bap_base_subgroup_codec_to_codec_cfg(sg0, &cfg) == ESP_OK);
    assert(cfg.id == 0x06u && cfg.data_len == 10u && cfg.meta_len == 4u);
    assert(memcmp(cfg.data, sg_data, 10u) == 0 && memcmp(cfg.meta, sg_meta, 4u) == 0);

    esp_ble_audio_codec_cfg_t bad_cfg = {0};
    assert(esp_ble_audio_bap_base_subgroup_codec_to_codec_cfg(sg0, &bad_cfg) == ESP_FAIL);

    uint8_t sg_bis_cnt = 0u;
    uint32_t sg_bis_mask = 0u;
    assert(esp_ble_audio_bap_base_get_subgroup_bis_count(sg0, &sg_bis_cnt) == ESP_OK);
    assert(sg_bis_cnt == 2u);
    assert(esp_ble_audio_bap_base_subgroup_get_bis_indexes(sg0, &sg_bis_mask) == ESP_OK);
    assert(sg_bis_mask == 0x03u);

    bis_iter_ctx_t bis_ctx = {0};
    assert(esp_ble_audio_bap_base_subgroup_foreach_bis(sg0, on_bis, &bis_ctx) == ESP_OK);
    assert(bis_ctx.bis_count == 2u && bis_ctx.indexes[0] == 1u && bis_ctx.indexes[1] == 2u);
    assert(bis_ctx.first_len == 6u && bis_ctx.first_data[2] == 0x01u);

    esp_ble_audio_bap_base_subgroup_bis_t bis1 = {
        .index = 1u,
        .data_len = bis_ctx.first_len,
        .data = (uint8_t *)(uintptr_t)bis_ctx.first_data,
    };
    uint8_t bis_cc_buf[16] = {0};
    esp_ble_audio_codec_cfg_t bis_cfg = {.data = bis_cc_buf};
    assert(esp_ble_audio_bap_base_subgroup_bis_codec_to_codec_cfg(&bis1, &bis_cfg) == ESP_OK);
    assert(bis_cfg.data_len == 6u && bis_cc_buf[2] == 0x01u);
    assert(esp_ble_audio_bap_base_subgroup_bis_codec_to_codec_cfg(&bis1, &bad_cfg) == ESP_FAIL);

    bis_ctx.bis_count = 0u;
    bis_ctx.stop_on_first = true;
    assert(esp_ble_audio_bap_base_subgroup_foreach_bis(sg0, on_bis, &bis_ctx) == ESP_FAIL);
    assert(bis_ctx.bis_count == 1u);

    /* Multi-subgroup AD verification (UUID + 2 subgroups: BIS1 and BIS3) */
    static const uint8_t two_sg_ad[] = {
        0x51, 0x18,
        0x10, 0x27, 0x00, 0x02,
        0x01, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x01, 0x06, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00,
    };
    const esp_ble_audio_bap_base_t *base2 =
        esp_ble_audio_bap_base_get_base_from_ad(BT_DATA_SVC_DATA16, two_sg_ad, sizeof(two_sg_ad));
    assert(base2 != NULL);
    assert(esp_ble_audio_bap_base_get_subgroup_count(base2, &sg_count) == ESP_OK && sg_count == 2u);
    assert(esp_ble_audio_bap_base_get_bis_indexes(base2, &bis_mask) == ESP_OK);
    assert(bis_mask == (ESP_BLE_ISO_BIS_INDEX_BIT(1) | ESP_BLE_ISO_BIS_INDEX_BIT(3)));

    sg_ctx = (sg_iter_ctx_t){0};
    assert(esp_ble_audio_bap_base_foreach_subgroup(base2, on_subgroup, &sg_ctx) == ESP_OK);
    assert(sg_ctx.sg_count == 2u);
    assert(esp_ble_audio_bap_base_get_subgroup_codec_id(sg_ctx.subgroups[1], &cid) == ESP_OK);
    assert(cid.cid == 1u && cid.vid == 2u);
    assert(esp_ble_audio_bap_base_subgroup_get_bis_indexes(sg_ctx.subgroups[1], &sg_bis_mask) == ESP_OK);
    assert(sg_bis_mask == ESP_BLE_ISO_BIS_INDEX_BIT(3));

    /* Negative/malformed checks */
    assert(esp_ble_audio_bap_base_get_base_from_ad(0xFFu, stereo_ad, sizeof(stereo_ad)) == NULL);
    assert(esp_ble_audio_bap_base_get_base_from_ad(BT_DATA_SVC_DATA16, NULL, sizeof(stereo_ad)) == NULL);
    assert(esp_ble_audio_bap_base_get_base_from_ad(BT_DATA_SVC_DATA16, stereo_ad, sizeof(stereo_ad) - 1u) == NULL);

    uint8_t bad_uuid[sizeof(two_sg_ad)];
    memcpy(bad_uuid, two_sg_ad, sizeof(bad_uuid));
    bad_uuid[0] = 0x52u;
    assert(esp_ble_audio_bap_base_get_base_from_ad(BT_DATA_SVC_DATA16, bad_uuid, sizeof(bad_uuid)) == NULL);

    uint8_t dup_bis[sizeof(two_sg_ad)];
    memcpy(dup_bis, two_sg_ad, sizeof(dup_bis));
    dup_bis[sizeof(dup_bis) - 2u] = 0x01u;
    assert(esp_ble_audio_bap_base_get_base_from_ad(BT_DATA_SVC_DATA16, dup_bis, sizeof(dup_bis)) == NULL);

    assert(esp_ble_audio_bap_base_get_size(NULL, &sz) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_base_get_pres_delay(base, NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_base_get_subgroup_count(base, NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_base_get_bis_indexes(NULL, &bis_mask) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_base_foreach_subgroup(base, NULL, NULL) == ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_base_subgroup_bis_codec_to_codec_cfg(NULL, &bis_cfg) == ESP_ERR_INVALID_ARG);

    puts("BAP BASE parser API: PASS");
    return 0;
}
