#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "c3_base.h"
#include "c3_biginfo.h"

typedef enum {
    C3_BIS_RX_CANDIDATE_ACCEPTED,
    C3_BIS_RX_CANDIDATE_ALREADY_READY,
    C3_BIS_RX_CANDIDATE_NO_BASE,
    C3_BIS_RX_CANDIDATE_MALFORMED,
    C3_BIS_RX_CANDIDATE_UNSUPPORTED
} c3_bis_rx_candidate_result_t;
typedef struct {
    c3_biginfo_t biginfo;
    c3_base_selection_t base;
    c3_base_selection_t bis1_base, bis2_base;
    bool bis2_supported;
} c3_bis_rx_candidate_t;

c3_bis_rx_candidate_result_t c3_bis_rx_candidate_offer(
    const uint8_t *adv_data, size_t adv_length, const c3_biginfo_t *biginfo,
    c3_bis_rx_candidate_t *accepted);
bool c3_bis_rx_candidate_select(c3_bis_rx_candidate_t *,uint8_t);
void c3_bis_rx_candidate_reset(void);
bool c3_bis_rx_candidate_ready(void);
bool c3_bis_rx_candidate_get(c3_bis_rx_candidate_t *candidate);
bool c3_bis_rx_candidate_refresh(const c3_bis_rx_candidate_t *candidate,
                                 const c3_biginfo_t *latest,
                                 c3_bis_rx_candidate_t *refreshed);
