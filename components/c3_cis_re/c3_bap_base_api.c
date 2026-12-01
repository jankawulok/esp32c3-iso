/* Source-level implementation of the official esp_ble_audio_bap_base_* APIs
 * using BAP v1.0.1 Table 3.15 wire format. Zero heap, zero logging. */
#include "esp_ble_audio_bap_api.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define BAP_BASE_UUID_LO 0x51u
#define BAP_BASE_UUID_HI 0x18u
#define BAP_BASE_MIN_LEN 16u
#define BAP_BASE_HDR_LEN 4u
#define BAP_BASE_SG_FIXED_LEN 6u

typedef struct {
    uint8_t num_bis;
    uint8_t codec_id;
    uint16_t cid;
    uint16_t vid;
    uint8_t cc_len;
    const uint8_t *cc;
    uint8_t meta_len;
    const uint8_t *meta;
    const uint8_t *bis_start;
    size_t total_len;
} sg_view_t;

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_le24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static bool parse_subgroup(const uint8_t *sg,
                           size_t avail,
                           sg_view_t *out,
                           uint32_t *seen_bis_mask)
{
    if (!sg || avail < BAP_BASE_SG_FIXED_LEN + 2u) {
        return false;
    }
    uint8_t num_bis = sg[0];
    if (num_bis < 1u || num_bis > ESP_BLE_ISO_BIS_INDEX_MAX) {
        return false;
    }

    size_t pos = BAP_BASE_SG_FIXED_LEN;
    uint8_t cc_len = sg[pos++];
    if (pos + cc_len + 1u > avail) {
        return false;
    }
    const uint8_t *cc = sg + pos;
    pos += cc_len;

    uint8_t meta_len = sg[pos++];
    if (pos + meta_len > avail) {
        return false;
    }
    const uint8_t *meta = sg + pos;
    pos += meta_len;

    const uint8_t *bis_start = sg + pos;
    uint32_t local_mask = seen_bis_mask ? *seen_bis_mask : 0u;
    for (unsigned b = 0u; b < num_bis; ++b) {
        if (pos + 2u > avail) {
            return false;
        }
        uint8_t bis_idx = sg[pos++];
        if (bis_idx < ESP_BLE_ISO_BIS_INDEX_MIN || bis_idx > ESP_BLE_ISO_BIS_INDEX_MAX) {
            return false;
        }
        uint32_t bit = ESP_BLE_ISO_BIS_INDEX_BIT(bis_idx);
        if (local_mask & bit) {
            return false;
        }
        local_mask |= bit;
        uint8_t bis_cc_len = sg[pos++];
        if (pos + bis_cc_len > avail) {
            return false;
        }
        pos += bis_cc_len;
    }

    if (seen_bis_mask) {
        *seen_bis_mask = local_mask;
    }
    if (out) {
        *out = (sg_view_t){
            .num_bis = num_bis,
            .codec_id = sg[1],
            .cid = read_le16(sg + 2),
            .vid = read_le16(sg + 4),
            .cc_len = cc_len,
            .cc = cc,
            .meta_len = meta_len,
            .meta = meta,
            .bis_start = bis_start,
            .total_len = pos,
        };
    }
    return true;
}

static bool walk_base(const uint8_t *wire,
                      size_t max_len,
                      size_t *out_size,
                      uint32_t *out_bis_mask)
{
    if (!wire || max_len < BAP_BASE_MIN_LEN) {
        return false;
    }
    uint8_t num_sg = wire[3];
    if (num_sg == 0u) {
        return false;
    }

    size_t pos = BAP_BASE_HDR_LEN;
    uint32_t bis_mask = 0u;
    for (unsigned g = 0u; g < num_sg; ++g) {
        sg_view_t sg;
        if (!parse_subgroup(wire + pos, max_len - pos, &sg, &bis_mask)) {
            return false;
        }
        pos += sg.total_len;
    }
    if (out_size) {
        *out_size = pos;
    }
    if (out_bis_mask) {
        *out_bis_mask = bis_mask;
    }
    return true;
}

const esp_ble_audio_bap_base_t *
esp_ble_audio_bap_base_get_base_from_ad(uint8_t data_type, const uint8_t *data, uint8_t data_len)
{
    if (data_type != BT_DATA_SVC_DATA16 || !data || data_len < 2u + BAP_BASE_MIN_LEN) {
        return NULL;
    }
    if (data[0] != BAP_BASE_UUID_LO || data[1] != BAP_BASE_UUID_HI) {
        return NULL;
    }
    const uint8_t *wire = data + 2;
    size_t avail = (size_t)data_len - 2u;
    size_t parsed_len = 0u;
    if (!walk_base(wire, avail, &parsed_len, NULL) || parsed_len != avail) {
        return NULL;
    }
    return (const esp_ble_audio_bap_base_t *)wire;
}

esp_err_t esp_ble_audio_bap_base_get_size(const esp_ble_audio_bap_base_t *base,
                                          size_t *base_size)
{
    if (!base || !base_size) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t sz = 0u;
    if (!walk_base((const uint8_t *)base, SIZE_MAX, &sz, NULL)) {
        return ESP_FAIL;
    }
    *base_size = sz;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_pres_delay(const esp_ble_audio_bap_base_t *base,
                                                uint32_t *pres_delay)
{
    if (!base || !pres_delay) {
        return ESP_ERR_INVALID_ARG;
    }
    *pres_delay = read_le24((const uint8_t *)base);
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_subgroup_count(const esp_ble_audio_bap_base_t *base,
                                                    uint8_t *subgroup_count)
{
    if (!base || !subgroup_count) {
        return ESP_ERR_INVALID_ARG;
    }
    *subgroup_count = ((const uint8_t *)base)[3];
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_bis_indexes(const esp_ble_audio_bap_base_t *base,
                                                 uint32_t *bis_indexes)
{
    if (!base || !bis_indexes) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t mask = 0u;
    if (!walk_base((const uint8_t *)base, SIZE_MAX, NULL, &mask)) {
        return ESP_FAIL;
    }
    *bis_indexes = mask;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_foreach_subgroup(const esp_ble_audio_bap_base_t *base,
                                                  bool (*func)(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                               void *user_data),
                                                  void *user_data)
{
    if (!base || !func) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint8_t *wire = (const uint8_t *)base;
    uint8_t num_sg = wire[3];
    if (num_sg == 0u) {
        return ESP_FAIL;
    }
    size_t pos = BAP_BASE_HDR_LEN;
    for (unsigned g = 0u; g < num_sg; ++g) {
        const uint8_t *sg_ptr = wire + pos;
        sg_view_t sg;
        if (!parse_subgroup(sg_ptr, SIZE_MAX - pos, &sg, NULL)) {
            return ESP_FAIL;
        }
        if (!func((const esp_ble_audio_bap_base_subgroup_t *)sg_ptr, user_data)) {
            return ESP_FAIL;
        }
        pos += sg.total_len;
    }
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_subgroup_codec_id(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                       esp_ble_audio_bap_base_codec_id_t *codec_id)
{
    if (!subgroup || !codec_id) {
        return ESP_ERR_INVALID_ARG;
    }
    sg_view_t sg;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, &sg, NULL)) {
        return ESP_FAIL;
    }
    *codec_id = (esp_ble_audio_bap_base_codec_id_t){
        .id = sg.codec_id,
        .cid = sg.cid,
        .vid = sg.vid,
    };
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_subgroup_codec_data(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                         uint8_t **data)
{
    if (!subgroup || !data) {
        return ESP_ERR_INVALID_ARG;
    }
    sg_view_t sg;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, &sg, NULL)) {
        return ESP_FAIL;
    }
    *data = sg.cc_len ? (uint8_t *)(uintptr_t)sg.cc : NULL;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_subgroup_codec_meta(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                         uint8_t **meta)
{
    if (!subgroup || !meta) {
        return ESP_ERR_INVALID_ARG;
    }
    sg_view_t sg;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, &sg, NULL)) {
        return ESP_FAIL;
    }
    *meta = sg.meta_len ? (uint8_t *)(uintptr_t)sg.meta : NULL;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_subgroup_codec_to_codec_cfg(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                             esp_ble_audio_codec_cfg_t *codec_cfg)
{
    if (!subgroup || !codec_cfg) {
        return ESP_ERR_INVALID_ARG;
    }
    sg_view_t sg;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, &sg, NULL)) {
        return ESP_FAIL;
    }
    if ((sg.cc_len > 0u && !codec_cfg->data) ||
        (sg.meta_len > 0u && !codec_cfg->meta)) {
        return ESP_FAIL;
    }
    codec_cfg->id = sg.codec_id;
    codec_cfg->cid = sg.cid;
    codec_cfg->vid = sg.vid;
    codec_cfg->data_len = sg.cc_len;
    if (sg.cc_len > 0u) {
        memcpy(codec_cfg->data, sg.cc, sg.cc_len);
    }
    codec_cfg->meta_len = sg.meta_len;
    if (sg.meta_len > 0u) {
        memcpy(codec_cfg->meta, sg.meta, sg.meta_len);
    }
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_get_subgroup_bis_count(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                        uint8_t *bis_count)
{
    if (!subgroup || !bis_count) {
        return ESP_ERR_INVALID_ARG;
    }
    sg_view_t sg;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, &sg, NULL)) {
        return ESP_FAIL;
    }
    *bis_count = sg.num_bis;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_subgroup_get_bis_indexes(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                          uint32_t *bis_indexes)
{
    if (!subgroup || !bis_indexes) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t mask = 0u;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, NULL, &mask)) {
        return ESP_FAIL;
    }
    *bis_indexes = mask;
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_subgroup_foreach_bis(const esp_ble_audio_bap_base_subgroup_t *subgroup,
                                                      bool (*func)(const esp_ble_audio_bap_base_subgroup_bis_t *bis,
                                                                   void *user_data),
                                                      void *user_data)
{
    if (!subgroup || !func) {
        return ESP_ERR_INVALID_ARG;
    }
    sg_view_t sg;
    if (!parse_subgroup((const uint8_t *)subgroup, SIZE_MAX, &sg, NULL)) {
        return ESP_FAIL;
    }
    const uint8_t *p = sg.bis_start;
    for (unsigned b = 0u; b < sg.num_bis; ++b) {
        uint8_t bis_idx = *p++;
        uint8_t cc_len = *p++;
        const esp_ble_audio_bap_base_subgroup_bis_t item = {
            .index = bis_idx,
            .data_len = cc_len,
            .data = cc_len ? (uint8_t *)(uintptr_t)p : NULL,
        };
        if (!func(&item, user_data)) {
            return ESP_FAIL;
        }
        p += cc_len;
    }
    return ESP_OK;
}

esp_err_t esp_ble_audio_bap_base_subgroup_bis_codec_to_codec_cfg(const esp_ble_audio_bap_base_subgroup_bis_t *bis,
                                                                 esp_ble_audio_codec_cfg_t *codec_cfg)
{
    if (!bis || !codec_cfg) {
        return ESP_ERR_INVALID_ARG;
    }
    if (bis->data_len > 0u && (!bis->data || !codec_cfg->data)) {
        return ESP_FAIL;
    }
    codec_cfg->data_len = bis->data_len;
    if (bis->data_len > 0u) {
        memcpy(codec_cfg->data, bis->data, bis->data_len);
    }
    return ESP_OK;
}
