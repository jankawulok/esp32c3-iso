/*
 * SPDX-FileCopyrightText: 2020 Intel Corporation
 * SPDX-FileCopyrightText: 2021-2024 Nordic Semiconductor ASA
 * SPDX-FileContributor: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "esp_ble_iso_common_api.h"

esp_err_t esp_ble_iso_data_parse(const uint8_t ltv[], size_t size,
                                 bool (*func)(uint8_t type,
                                              const uint8_t *data,
                                              uint8_t data_len,
                                              void *user_data),
                                 void *user_data)
{
    if (ltv == NULL || func == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    for (size_t i = 0; i < size;) {
        const size_t remaining = size - i;
        const uint8_t len = ltv[i];
        uint8_t data_len;
        uint8_t type;

        /* LTV item format: [len][type][value...], total item size is len + 1.
         * len includes type and value, but excludes itself.
         */
        if (len < sizeof(uint8_t) || len > (remaining - 1)) {
            return ESP_ERR_INVALID_SIZE;
        }

        type = ltv[i + 1];
        data_len = len - sizeof(uint8_t);

        /* Skip empty value entries in strict parsing mode. */
        if (data_len == 0) {
            i += (size_t)len + 1;
            continue;
        }

        if (func(type, &ltv[i + 2], data_len, user_data) == false) {
            return ESP_OK;
        }

        i += (size_t)len + 1;
    }

    return ESP_OK;
}
