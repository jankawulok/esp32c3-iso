#ifndef C3_BIGINFO_H
#define C3_BIGINFO_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* BIGInfo AD data only, excluding AD length/type. Public wire layout.
 * Decoding does not establish synchronization or validate all timing relations. */
typedef struct {
    uint16_t offset, iso_interval, max_sdu, base_crc_init;
    uint8_t offset_units, num_bis, nse, bn, pto, irc, max_pdu;
    uint8_t phy, framed, raw_octet12;
    uint32_t sub_interval_us, bis_spacing_us, seed_access_address, sdu_interval_us;
    uint8_t channel_map[5];
    uint64_t payload_count;
} c3_biginfo_t;
typedef enum {
    C3_BIGINFO_OK, C3_BIGINFO_BAD_ARGUMENT, C3_BIGINFO_BAD_LENGTH,
    C3_BIGINFO_ENCRYPTED_UNSUPPORTED
} c3_biginfo_result_t;
c3_biginfo_result_t c3_biginfo_decode(const uint8_t *data, size_t length,
                                    c3_biginfo_t *info);
/* Exact inverse of c3_biginfo_decode for unencrypted 33-byte BIGInfo and
 * 35-byte AD structure ([0x22, 0x2C, <33 B>]). IRAM-safe on ESP32-C3. */
c3_biginfo_result_t c3_biginfo_encode(const c3_biginfo_t *info,
                                      uint8_t out[33]);
c3_biginfo_result_t c3_biginfo_encode_ad(const c3_biginfo_t *info,
                                         uint8_t out[35]);
/* Advance big_anchor_hs/payload_count by iso_interval_units (1.25 ms = 4 HS)
 * until the next BIG anchor is at least 2 HS (625 us) ahead of pa_tx_hs on the
 * 28-bit half-slot ring, then encode Core Spec BIG_Offset and Offset_Units. */
bool c3_biginfo_compute_offset(uint32_t pa_tx_hs,
                               uint32_t *big_anchor_hs,
                               uint64_t *payload_count,
                               uint16_t iso_interval_units,
                               uint16_t *out_offset,
                               uint8_t *out_units);
/* BIS1..31; number0 is BIG control. Does not validate the seed AA constraints. */
bool c3_biginfo_radio_parameters(uint32_t seed, uint16_t base_crc, uint8_t number,
                                uint32_t *access_address, uint32_t *crc_init);

/* Public immutable BIG transport fields; offsets, map and payload count may
 * change between periodic announcements. No struct-padding comparison. */
bool c3_biginfo_same_transport(const c3_biginfo_t *a,const c3_biginfo_t *b);
bool c3_biginfo_not_older(const c3_biginfo_t *previous,const c3_biginfo_t *next);

#endif
