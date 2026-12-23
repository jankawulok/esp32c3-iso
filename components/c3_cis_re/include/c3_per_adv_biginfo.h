#pragma once

#include "c3_biginfo.h"
#include <stdbool.h>
#include <stdint.h>

/*
 * Dynamic BIGInfo ACAD injector for stock NimBLE Periodic Advertising
 * (AUX_SYNC_IND) on ESP32-C3 ECO3 rev 0.3+/0.4.
 *
 * Verified against esp32c3_rev3_rom.elf:
 *   r_ip_funcs_ro[0x798 / 4] = 0x40001b7c (__call_r_lld_per_adv_evt_start_chm_upd)
 *   ROM body                 = 0x40022a24 (r_lld_per_adv_evt_start_chm_upd)
 *   r_lld_per_adv_ext_pkt_prepare (0x4002227a..0x400225d0) proves ext_hdr_buf
 *   (EM 0x2000 + act_id * 75, TXDESC+12) does NOT store the 1-byte Extended
 *   Header Flags field; hardware synthesizes it from TXDESC+6[15:8] whenever
 *   TXAELENGTH > 0. ACAD bytes are written at ext_hdr_buf + env[89] + (chm_upd_ind ? 9 : 0).
 */

#define C3_PER_ADV_CHM_UPD_IP_OFF          0x798u
#define C3_PER_ADV_CHM_UPD_STOCK_TRAMPOLINE 0x40001b7cu
#define C3_PER_ADV_EXT_HDR_EM_BASE         0x2000u
#define C3_PER_ADV_EXT_HDR_EM_STRIDE       75u
#define C3_PER_ADV_TXDESC_EM_BASE          0x1400u
#define C3_PER_ADV_TXDESC_PER_ACT          9u
#define C3_PER_ADV_TXDESC_STRIDE           14u
#define C3_PER_ADV_CS_EM_BASE              0x0400u
#define C3_PER_ADV_CS_STRIDE               90u

#define C3_PER_ADV_BIGINFO_AD_LEN_UNENC    35u
#define C3_PER_ADV_BIGINFO_AD_LEN_ENC      59u
#define C3_PER_ADV_MAX_EXT_HDR_LEN         63u
#define C3_PER_ADV_MAX_ADV_LEN             255u

typedef struct {
    bool enabled;
    bool encrypted;
    uint8_t act_id;
    c3_biginfo_t info;
    uint8_t enc_ad_template[C3_PER_ADV_BIGINFO_AD_LEN_ENC];
    uint32_t next_big_anchor_hs;
    uint64_t next_payload_count;

    /* Idempotent duration tracking (reset whenever ROM rebuilds env+16 / CS+32). */
    bool dur_valid;
    uint32_t base_dur_hus;
    uint32_t last_stamped_dur_hus;
    uint16_t base_max_evt_slots;
    uint16_t last_stamped_max_evt_slots;

    /* Diagnostic counters (task-drained, never logged in ISR). */
    uint32_t injected;
    uint32_t skipped_chm_budget;
    uint32_t skipped_advlen_budget;
    uint32_t skipped_offset_err;
    uint32_t skipped_encode_err;
    uint32_t last_ota_ext_hdr_len;
    uint32_t last_ota_adv_len;
} c3_per_adv_biginfo_state_t;

typedef enum {
    C3_PA_STAMP_DISABLED = 0,
    C3_PA_STAMP_WRONG_ACT,
    C3_PA_STAMP_OK,
    C3_PA_STAMP_SKIPPED_HDR_BUDGET,
    C3_PA_STAMP_SKIPPED_ADVLEN_BUDGET,
    C3_PA_STAMP_SKIPPED_OFFSET,
    C3_PA_STAMP_SKIPPED_ENCODE,
} c3_per_adv_stamp_rc_t;

void c3_per_adv_biginfo_init(c3_per_adv_biginfo_state_t *st);

bool c3_per_adv_biginfo_set_unenc(c3_per_adv_biginfo_state_t *st,
                                  uint8_t act_id,
                                  const c3_biginfo_t *info,
                                  uint32_t first_big_anchor_hs);

bool c3_per_adv_biginfo_set_enc_template(c3_per_adv_biginfo_state_t *st,
                                         uint8_t act_id,
                                         const c3_biginfo_t *base_info,
                                         const uint8_t ad_template[C3_PER_ADV_BIGINFO_AD_LEN_ENC],
                                         uint32_t first_big_anchor_hs);

void c3_per_adv_biginfo_set_anchor(c3_per_adv_biginfo_state_t *st,
                                   uint32_t next_big_anchor_hs,
                                   uint64_t next_payload_count);

/* Pure-C IRAM-safe stamping core used by both the ESP32-C3 IP+0x798 hook and host tests. */
c3_per_adv_stamp_rc_t c3_per_adv_biginfo_stamp(c3_per_adv_biginfo_state_t *st,
                                               uint8_t env[96],
                                               uint16_t txdesc[7],
                                               uint16_t cs[45],
                                               uint8_t ext_hdr_buf[C3_PER_ADV_EXT_HDR_EM_STRIDE]);

/* Extra TX air-time in HUS (0.5 us) for injected BIGInfo AD bytes. */
uint32_t c3_per_adv_biginfo_extra_hus(bool encrypted, uint8_t phy);

/* ESP32-C3 runtime IP+0x798 hook lifecycle (safe no-ops on host). */
bool c3_per_adv_biginfo_install(void);
bool c3_per_adv_biginfo_uninstall(void);
bool c3_per_adv_biginfo_is_installed(void);
bool c3_per_adv_biginfo_configure_unenc(uint8_t act_id,
                                        const c3_biginfo_t *info,
                                        uint32_t first_big_anchor_hs);
bool c3_per_adv_biginfo_configure_enc(uint8_t act_id,
                                      const c3_biginfo_t *base_info,
                                      const uint8_t ad_template[C3_PER_ADV_BIGINFO_AD_LEN_ENC],
                                      uint32_t first_big_anchor_hs);
void c3_per_adv_biginfo_disable(void);
void c3_per_adv_biginfo_update_anchor(uint32_t next_big_anchor_hs,
                                      uint64_t next_payload_count);
void c3_per_adv_biginfo_get_state(c3_per_adv_biginfo_state_t *out);
