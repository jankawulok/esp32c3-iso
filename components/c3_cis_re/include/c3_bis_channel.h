#ifndef C3_BIS_CHANNEL_H
#define C3_BIS_CHANNEL_H
#include <stdbool.h>
#include <stdint.h>
/* Public CSA#2 ISO state. Initialize for each event; advance for subevents. */
typedef struct {
    uint8_t used[37], count, index;
    uint16_t id, prn;
} c3_bis_channel_t;
bool c3_bis_channel_event(c3_bis_channel_t *state, const uint8_t map[5],
                          uint32_t access_address, uint16_t counter, uint8_t *channel);
bool c3_bis_channel_next(c3_bis_channel_t *state, uint8_t *channel);
#endif
