#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Single task owner. This is a conservative receiver policy, not a required
 * Core timeout. CSSN has only three bits: eight entirely unheard procedures
 * cannot be distinguished. First received CSSN establishes a baseline. */
typedef struct {
    uint16_t first_counter;
    uint8_t known_cssn, pending_cssn;
    bool initialized, pending, fault;
} c3_big_control_watch_t;
void c3_big_control_watch_audio(c3_big_control_watch_t *watch,uint16_t counter,uint8_t cssn);
void c3_big_control_watch_accepted(c3_big_control_watch_t *watch,uint8_t cssn);
bool c3_big_control_watch_tick(c3_big_control_watch_t *watch,uint16_t counter);
