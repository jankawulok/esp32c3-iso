#pragma once

#include "c3_biginfo.h"
#include "c3_bis_channel.h"
#include <stdbool.h>
#include <stdint.h>

/*
 * ESP32-C3 ECO3 BIS Broadcaster RF TX Driver (FORMAT=2 MASTER_CONNECT primitive)
 * and Phase 1 Silicon Bench Gate Harness.
 *
 * Verified against live ESP32-C3 ECO3 v0.4 two-board OTA (2026-12-24):
 *   - FORMAT=28 (TXTEST) always emits hardware DTM patterns (never EM[TXDATAPTR]).
 *   - FORMAT=2 transmits arbitrary EM payloads verbatim, auto-terminates without
 *     RFTEST_ABORT (short RX window CS+26 = 0x0010), uses RFTESTCNTL = 0, and
 *     controls whitening via global RWBLECNTL[14] (WHIT_DSB = 0 for whitened BIS).
 *   - Note: hardware clears TXDESC+2[3:2] (SN/NESN) while passing bits [5:4] and
 *     [1:0] (LLID, CSTF, CSSN[2]) verbatim.
 *
 * Strict runtime discipline:
 *   - Plain C, fixed static pools/rings, zero heap allocation.
 *   - Zero logging in controller callbacks or ISRs.
 *   - Global RWBLECNTL[14] (WHIT_DSB) = 0 and RFTESTCNTL = 0 hygiene on start/end/skip.
 */

#define C3_BIS_TX_MAX_BIS           2u
#define C3_BIS_TX_MAX_SUBEVENTS     3u
#define C3_BIS_TX_MAX_SLOTS         (C3_BIS_TX_MAX_BIS * C3_BIS_TX_MAX_SUBEVENTS)
#define C3_BIS_TX_PING_PONG         2u
#define C3_BIS_TX_MAX_PDU           251u
#define C3_BIS_TX_COMP_RING_CAP     8u
#define C3_BIS_TX_T_MSS_US          150u
#define C3_BIS_TX_TIGHT_DEAD_AIR_US 220u /* < stock PREFETCHABORT (200us) + 20us margin */
#define C3_BIS_TX_MIN_STEP_US       314u /* > 312.5 us half-slot so consecutive RAWSTP differ */

#define C3_BIS_TX_PACKING_SEQUENTIAL  0u
#define C3_BIS_TX_PACKING_INTERLEAVED 1u

#define C3_BIS_TX_CS_WORDS          45u
#define C3_BIS_TX_TXDESC_WORDS      7u
#define C3_BIS_TX_FORMAT_CONN_MST   2u
#define C3_BIS_TX_FORMAT_TXTEST     28u
#define C3_BIS_TX_RXWINSZDEF_SHORT  0x0010u

#define C3_BIS_TX_CS_EM_BASE        0x0400u
#define C3_BIS_TX_CS_STRIDE         90u
#define C3_BIS_TX_TXDESC_EM_BASE    0x1400u
#define C3_BIS_TX_TXDESC_PER_ACT    9u
#define C3_BIS_TX_TXDESC_STRIDE     14u

#define C3_BIS_TX_MMIO_RWBLECNTL    0x60031000u
#define C3_BIS_TX_WHIT_DSB_BIT      (1u << 14)
#define C3_BIS_TX_NESN_DSB_BIT      (1u << 18)
#define C3_BIS_TX_SN_DSB_BIT        (1u << 19)
#define C3_BIS_TX_RFTEST_ABORT_BIT  (1u << 26)
#define C3_BIS_TX_MMIO_RFTESTCNTL   0x600310d0u
#define C3_BIS_TX_MMIO_RFTESTTXSTAT 0x600310d4u
#define C3_BIS_TX_MMIO_TIMGENCNTL   0x600310e0u
#define C3_BIS_TX_TIMGEN_TIGHT      0x010e00f0u /* PREFETCH=240 hus (120us), PREFETCHABORT=270 hus (135us) */
#define C3_BIS_TX_RFTEST_TXPKTCNTEN (1u << 11)
#define C3_BIS_TX_RFTEST_TXLENGTHSRC (1u << 14)
#define C3_BIS_TX_RFTEST_INFINITETX (1u << 15)
#define C3_BIS_TX_ABORT_MARGIN_US   400u

#define C3_BIS_TX_TXDONE_BIT        0x8000u
#define C3_BIS_TX_DEFAULT_PRIO      250u

#define C3_BIS_TX_LLID_DATA_CONT    0x00u /* Unframed end/complete or empty PDU */
#define C3_BIS_TX_LLID_DATA_START   0x01u /* Framed / start */
#define C3_BIS_TX_LLID_BIG_CTRL     0x03u

typedef struct {
    uint8_t num_bis;              /* 1 or 2 */
    uint8_t nse;                  /* 1..3 (Phase 3 target: 3) */
    uint8_t irc;                  /* 1..3 (Phase 3 target: 3) */
    uint8_t phy;                  /* BIGInfo PHY: 0=1M, 1=2M (target: 1) */
    uint8_t max_pdu;              /* 1..251 */
    uint8_t tx_pwr_idx;           /* CS+24 TX power index */
    uint8_t ant_tx;               /* 0 or 1 */
    uint8_t ant_rx;               /* 0 or 1 */
    uint16_t iso_interval;        /* 1.25 ms units (10 ms = 8) */
    uint32_t sub_interval_us;     /* e.g. 1200 us */
    uint32_t bis_spacing_us;      /* e.g. 3600 us */
    uint32_t sdu_interval_us;     /* e.g. 10000 us */
    uint32_t seed_aa;
    uint16_t base_crc_init;
    uint8_t chmap[5];             /* Bits 0..36; bits 37..39 must be 0 */
    uint8_t act_id;               /* Dedicated non-zero controller activity slot (legacy 1-CS) */
    uint8_t packing;              /* C3_BIS_TX_PACKING_SEQUENTIAL or _INTERLEAVED */
    uint8_t slot_count;           /* >= num_bis*nse enables upfront multi-CS ET mode */
    uint8_t slot_ids[C3_BIS_TX_MAX_SLOTS]; /* Dedicated CS activity IDs for multi-CS ET */
    uint16_t em_bufs[C3_BIS_TX_MAX_BIS][C3_BIS_TX_PING_PONG];
} c3_bis_tx_config_t;

typedef struct {
    uint8_t bis_idx;
    uint8_t copy_idx;
    uint8_t act_id;
    uint8_t channel;
    uint8_t header_byte0;
    uint8_t payload_len;
    uint16_t txdesc_em_off;
    uint16_t data_em_off;
    uint32_t coarse_hs;
    uint32_t fine_hus;
    uint32_t dur_hus;
} c3_bis_tx_et_slot_t;

typedef struct {
    uint8_t count;
    uint8_t bank_idx;
    bool tight_timgen;
    uint32_t anchor_hs;
    uint32_t anchor_fine_hus;
    uint32_t event_dur_hus;
    uint32_t min_step_us;
    uint32_t min_dead_air_us;
    c3_bis_tx_et_slot_t slots[C3_BIS_TX_MAX_SLOTS];
} c3_bis_tx_batch_plan_t;

typedef struct {
    bool staged;
    bool is_empty_pdu;
    uint16_t seq_num;
    uint64_t payload_count;
    uint32_t anchor_hs;
    uint32_t anchor_fine_hus;
    uint32_t event_start_hus;
    uint8_t payload_len;
    uint8_t header_byte0;
    uint8_t channels[C3_BIS_TX_MAX_SUBEVENTS];
    uint16_t cs_image[C3_BIS_TX_CS_WORDS];
    uint16_t txdesc_image[C3_BIS_TX_TXDESC_WORDS];
    uint8_t payload[C3_BIS_TX_MAX_PDU];
    uint8_t copies_done;
    uint8_t copies_pkt_ok;
} c3_bis_tx_bank_t;

typedef struct {
    uint8_t bis_idx;
    uint16_t seq_num;
    uint32_t anchor_ts_us;
    uint32_t offset_us;
    bool empty_pdu;
    bool pkt_ok;
} c3_bis_tx_completion_t;

typedef struct {
    bool active;
    c3_bis_tx_config_t cfg;
    uint32_t bis_aa[C3_BIS_TX_MAX_BIS];
    uint32_t bis_crc[C3_BIS_TX_MAX_BIS];
    uint16_t evt_counter;
    uint64_t payload_count;
    uint32_t next_anchor_hs;
    uint8_t active_bank;
    uint8_t stage_bank;
    uint8_t cur_bis;
    uint8_t cur_copy;
    c3_bis_tx_bank_t banks[C3_BIS_TX_MAX_BIS][C3_BIS_TX_PING_PONG];

    /* Lock-free task-drained completion ring (single ISR producer, single task consumer). */
    c3_bis_tx_completion_t comp_ring[C3_BIS_TX_COMP_RING_CAP];
    volatile uint32_t comp_head;
    volatile uint32_t comp_tail;

    /* Counters. */
    uint32_t events_staged;
    uint32_t subevents_started;
    uint32_t subevents_ended;
    uint32_t subevents_skipped;
    uint32_t pkt_ok;
    uint32_t pkt_missing;
    uint32_t pkt_overrun;
    uint32_t abort_writes;
    uint16_t last_cs_pkt_count;
    uint32_t last_rftest_tx_stat;
    uint32_t empty_pdus;
    uint32_t whit_dsb_cleared_cnt;
    uint32_t rftestcntl_cleared_cnt;
    int32_t min_lead_hus[C3_BIS_TX_MAX_BIS][C3_BIS_TX_MAX_SUBEVENTS];
    uint32_t late_push[C3_BIS_TX_MAX_BIS][C3_BIS_TX_MAX_SUBEVENTS];
    uint32_t deferred_cnt[C3_BIS_TX_MAX_BIS][C3_BIS_TX_MAX_SUBEVENTS];
    uint32_t fault;
} c3_bis_tx_engine_t;

typedef struct {
    uint8_t gate_id;
    bool passed;
    bool txdone_set;
    bool end_evt_fired;
    bool abort_fired;
    uint16_t cs_pkt_count;
    uint32_t rftest_tx_stat;
    uint16_t txptr_after;
    uint16_t txphce_after;
    uint32_t rwblecntl_armed;
    uint32_t rwblecntl_after;
    uint32_t rftestcntl_after;
    uint32_t rw_tx_on_pulses;
    uint32_t rw_tx_on_width_us;
    uint32_t detail;
} c3_bis_tx_bench_result_t;

typedef struct {
    uint8_t num_bis;
    uint8_t nse;
    uint8_t payload_len;
    uint32_t duration_ms;
    bool passed;
    uint32_t events_staged;
    uint32_t subevents_started;
    uint32_t subevents_ended;
    uint32_t subevents_skipped;
    uint32_t pkt_ok;
    uint32_t pkt_missing;
    uint32_t pkt_overrun;
    uint32_t abort_writes;
    uint32_t bank_flips;
    uint32_t sub_interval_us;
    uint32_t bis_spacing_us;
    bool multi_et_used;
    uint32_t engine_fault;
    uint8_t sched_fault;
} c3_bis_tx_soak_result_t;

/* Pure-C encoding and framing helpers (IRAM-safe). */
bool c3_bis_tx_compute_tight_timing(uint8_t num_bis,
                                    uint8_t nse,
                                    uint8_t max_pdu,
                                    uint8_t phy,
                                    uint8_t packing,
                                    uint32_t *out_sub_interval_us,
                                    uint32_t *out_bis_spacing_us);
bool c3_bis_tx_build_batch_plan(const c3_bis_tx_engine_t *eng,
                                uint8_t bank_idx,
                                uint32_t anchor_hs,
                                uint32_t anchor_fine_hus,
                                c3_bis_tx_batch_plan_t *out);
void c3_bis_tx_subevent_anchor(uint32_t anchor_hs,
                               uint32_t anchor_fine_hus,
                               uint8_t bis_idx,
                               uint8_t copy_idx,
                               uint32_t sub_interval_us,
                               uint32_t bis_spacing_us,
                               uint32_t *out_hs,
                               uint32_t *out_fine_hus);
uint8_t c3_bis_tx_pdu_header(uint8_t llid, uint8_t cssn, uint8_t cstf);
uint32_t c3_bis_tx_airtime_hus(uint8_t payload_len, uint8_t phy);
uint32_t c3_bis_tx_abort_budget_us(uint8_t payload_len, uint8_t phy);
uint16_t c3_bis_tx_txdesc_em_offset(uint8_t act_id);
uint16_t c3_bis_tx_cs_em_offset(uint8_t act_id);

void c3_bis_tx_build_cs(uint16_t cs[C3_BIS_TX_CS_WORDS],
                        uint8_t tx_phy,
                        uint8_t ant_tx,
                        uint8_t ant_rx,
                        uint32_t access_address,
                        uint32_t crc_init,
                        uint8_t channel_idx,
                        uint8_t tx_pwr_idx,
                        uint16_t txdesc_em_off);

void c3_bis_tx_build_txdesc(uint16_t txdesc[C3_BIS_TX_TXDESC_WORDS],
                            uint8_t header_byte0,
                            uint8_t payload_len,
                            uint16_t data_em_off);

void c3_bis_tx_build_prog_desc(uint32_t prog[8],
                               uint32_t frame_cbk,
                               uint32_t coarse_hs,
                               uint32_t fine_hus,
                               uint32_t dur_hus,
                               uint32_t token,
                               uint8_t act_id);

/* Pure-C state machine (host-testable and used directly on ESP32-C3). */
bool c3_bis_tx_engine_init(c3_bis_tx_engine_t *eng, const c3_bis_tx_config_t *cfg,
                           uint32_t first_anchor_hs, uint64_t first_payload_count);

bool c3_bis_tx_engine_stage_bis(c3_bis_tx_engine_t *eng,
                                uint8_t bank_idx,
                                uint8_t bis_idx,
                                uint16_t evt_counter,
                                uint64_t payload_count,
                                uint32_t anchor_hs,
                                uint32_t anchor_fine_hus,
                                const uint8_t *sdu,
                                uint8_t sdu_len,
                                uint16_t seq_num,
                                bool has_sdu);

void c3_bis_tx_engine_advance_event(c3_bis_tx_engine_t *eng);

bool c3_bis_tx_engine_next_subevent(c3_bis_tx_engine_t *eng,
                                    uint8_t *out_bank,
                                    uint8_t *out_bis,
                                    uint8_t *out_copy,
                                    uint32_t *out_hs,
                                    uint32_t *out_fine_hus,
                                    bool *out_bank_flipped);

bool c3_bis_tx_engine_on_end(c3_bis_tx_engine_t *eng,
                             uint8_t bank_idx,
                             uint8_t bis_idx,
                             uint8_t copy_idx,
                             uint32_t frame_status,
                             bool abort_fired,
                             bool emit_completion);

void c3_bis_tx_engine_on_skip(c3_bis_tx_engine_t *eng,
                              uint8_t bank_idx,
                              uint8_t bis_idx,
                              uint8_t copy_idx);

bool c3_bis_tx_engine_pop_completion(c3_bis_tx_engine_t *eng,
                                     c3_bis_tx_completion_t *out);

void c3_bis_tx_engine_build_biginfo(const c3_bis_tx_engine_t *eng,
                                    c3_biginfo_t *out);

/* ESP32-C3 runtime backend lifecycle & Phase 1 bench gate entry points. */
bool c3_bis_tx_driver_register_broadcaster_ops(void);
void c3_bis_tx_driver_unregister_broadcaster_ops(void);
void c3_bis_tx_driver_poll(void);
bool c3_bis_tx_driver_is_active(void);
void c3_bis_tx_driver_get_engine_snapshot(c3_bis_tx_engine_t *out);

/* Phase 1 bench gates (require attached ESP32-C3 v0.4; return false on host). */
bool c3_bis_tx_bench_gate1_single_shot(uint8_t act_id, uint8_t channel_idx,
                                       uint8_t tx_pwr_idx, c3_bis_tx_bench_result_t *out);
bool c3_bis_tx_bench_gate2_header_passthrough(uint8_t act_id, uint8_t channel_idx,
                                              uint8_t header_byte0,
                                              c3_bis_tx_bench_result_t *out);
bool c3_bis_tx_bench_gate3_whitening_custom_aa(uint8_t act_id, uint8_t channel_idx,
                                               uint32_t aa, uint32_t crc_init,
                                               c3_bis_tx_bench_result_t *out);
bool c3_bis_tx_bench_gate4_nonzero_act_id(uint8_t act_id, uint8_t channel_idx,
                                          c3_bis_tx_bench_result_t *out);
bool c3_bis_tx_bench_gate5_biginfo_acad(uint8_t per_adv_act_id,
                                        const c3_biginfo_t *info,
                                        uint32_t first_big_anchor_hs,
                                        c3_bis_tx_bench_result_t *out);
bool c3_bis_tx_bench_run_custom(uint8_t gate_id, uint8_t act_id, uint8_t channel_idx,
                                uint8_t phy, uint8_t tx_pwr_idx, uint8_t header_byte0,
                                uint32_t aa, uint32_t crc_init, bool whitening_on,
                                const uint8_t *payload, uint8_t payload_len,
                                uint32_t abort_budget_us_override,
                                c3_bis_tx_bench_result_t *out);
bool c3_bis_tx_bench_continuous_soak(uint8_t act_id,
                                     uint8_t num_bis,
                                     uint8_t nse,
                                     uint8_t payload_len,
                                     uint32_t duration_ms,
                                     c3_bis_tx_soak_result_t *out);
