#pragma once
#include "c3_coex_identity.h"
/* Component recording format, never an ACL environment C layout. Raw schedule
 * fields are copied from evidenced native consumers, without invoking start. */
typedef struct {
    c3_coex_identity_t identity;
    uint32_t lifecycle_epoch; /* component observer ticket;0=untracked */
    uint32_t captured_coarse,captured_fine;
    uint32_t scheduled_coarse,scheduled_fine,duration_hus;
    uint32_t start_callback,cancel_callback,frame_callback;
    uint8_t priority,state_raw;
    /* Raw inputs evidenced in evt_time_update(_eco); not native layouts. */
    uint32_t minimum_hus,update_callback,eco_formula_hus;
    uint16_t raw136,raw138,fixed_time,private_margin;
    uint8_t raw147,raw148,config21;
    bool calculation_valid;
} c3_acl_timing_snapshot_t;
/* Task-only companion to identity capture; one critical snapshot, existing
 * native mapper resolved beforehand. Failure preserves output. No new hooks. */
bool c3_coex_acl_timing_capture(uint16_t handle,c3_acl_timing_snapshot_t *);
#define C3_ACL_MATCH_ACTIVE_POINTER 1u
#define C3_ACL_MATCH_PENDING_HEAD 2u
#define C3_ACL_MATCH_SECONDARY_HEAD 4u
#define C3_ACL_MATCH_RADIO_HEAD 8u
/* Read-only attribution flags. Arbiter pointer matches and radio-head ownership
 * are INDEPENDENT. No flag authorizes a write, retirement or ACL/BIS admission.
 * Unknown/foreign callbacks are never assigned ACL ownership. */
bool c3_acl_timing_classify(const c3_acl_timing_snapshot_t *,uint16_t handle,uint8_t *flags);
