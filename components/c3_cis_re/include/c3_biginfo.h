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
/* BIS1..31; number0 is BIG control. Does not validate the seed AA constraints. */
bool c3_biginfo_radio_parameters(uint32_t seed, uint16_t base_crc, uint8_t number,
                                uint32_t *access_address, uint32_t *crc_init);

/* Public immutable BIG transport fields; offsets, map and payload count may
 * change between periodic announcements. No struct-padding comparison. */
bool c3_biginfo_same_transport(const c3_biginfo_t *a,const c3_biginfo_t *b);
bool c3_biginfo_not_older(const c3_biginfo_t *previous,const c3_biginfo_t *next);

#endif
