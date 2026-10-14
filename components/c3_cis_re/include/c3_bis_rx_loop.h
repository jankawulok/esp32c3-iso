#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "c3_bis_sdu_task.h"
#include "c3_bis_profile.h"
#include "c3_bis_plan.h"
#include "c3_bis_rx_candidate.h"
/* Blocking receiver-owner task loop after confirmed radio start. Callbacks
 * borrow context for the call, never run in ISR/controller context. The component
 * drains radio and completion records; application hooks poll native commands,
 * consume/decode SDUs and decide control/silence/stop policy. No allocation. */
typedef struct {
    void (*poll)(void *context);
    void (*consume)(void *context);
    bool (*stop)(void *context);
} c3_bis_rx_loop_hooks_t;
/* False means invalid invocation/unsupported backend, not clean radio shutdown.
 * True means a stop policy/time/quota fired; caller must retire radio ownership. */
bool c3_bis_rx_loop(const c3_bis_rx_loop_hooks_t *hooks,void *context,
                     int64_t begin_us,uint32_t run_seconds,uint32_t drain_period_ms);
/* Pure task/application-context profile selection from decoded BIGInfo+BASE. */
bool c3_bis_rx_profile_select(const c3_biginfo_t *info,
                              const c3_base_selection_t *base,
                              unsigned payload_capacity,c3_bis_profile_t *out);
/* Request queued-radio retirement and keep final payload delivery alive for
 * up to250ms. False retains ownership; never issue HCI end after false. Uses
 * poll/consume hooks only. This is a task timeout, not an RF timing bound. */
bool c3_bis_rx_retire(const c3_bis_rx_loop_hooks_t *hooks,void *context);
typedef struct { int submit_rc; bool confirmed; uint32_t result; } c3_bis_rx_end_t;
typedef struct { int submit_rc; bool confirmed; uint32_t result; } c3_bis_rx_start_t;
/* Register one compact HCI DTM receipt listener in the NimBLE host. Normal task
 * calls only; no listener replacement/second registration is accepted. */
int c3_bis_rx_host_listen_start(void);
int c3_bis_rx_host_listen_stop(void);
void c3_bis_rx_host_receipt_clear(void);
bool c3_bis_rx_host_wait(unsigned event,uint32_t *result,uint32_t timeout_ms);
/* Call after the listener and qualified RX ownership are installed. */
bool c3_bis_rx_start(unsigned channel,unsigned phy,c3_bis_rx_start_t *receipt);
/* After successful retirement; clear stale end-receipt state first and keep
 * listener registered. Performs HCI Test End and bounded event wait. Clears no
 * application state/listener.
 * False means HCI status/receipt/static-owner release failed; retain state. */
bool c3_bis_rx_end(c3_bis_rx_end_t *receipt);
/* Serialized owner-task SDU worker lifecycle. Stop joins within the worker's
 * bounded contract, then lets the application consumer drain final decoded
 * deliveries before reporting whether restart is safe. Decoder stays in app. */
esp_err_t c3_bis_rx_sdu_start(const c3_bis_timing_t *timing);
/* Task-side value copy of the next worker delivery; false means queue empty. */
bool c3_bis_rx_sdu_take(c3_bis_sdu_delivery_t *delivery);
esp_err_t c3_bis_rx_sdu_stop(c3_bis_sdu_task_stats_t *stats,
                              void (*consume)(void),
                              bool *restart_ready);

/* Ordered listener -> static owner -> HCI RX start. Partial failure retains
 * installed ownership for analysis; caller must not blindly start advertising.
 * Existing probe/SDU/sink setup must be complete first. Owner task only. */
typedef struct {
    int listener_rc;
    bool listener_installed, owner_installed;
    c3_bis_rx_start_t start;
} c3_bis_rx_open_t;
bool c3_bis_rx_open(unsigned channel,unsigned phy,c3_bis_rx_open_t *receipt);

/* After successful radio retirement. Stop HCI, drain producer, join/drain SDU
 * worker, then clear sink and unregister listener. On failed receipt retain
 * remaining ownership and decoder storage. No automatic retry/rollback. */
typedef struct {
    c3_bis_rx_end_t end;
    esp_err_t worker_rc;
    bool worker_restart_ready;
    int listener_rc;
} c3_bis_rx_finish_t;
bool c3_bis_rx_finish(c3_bis_sdu_task_stats_t *stats,void (*consume)(void),
    c3_bis_rx_finish_t *receipt);

/* Cold qualified BASE profile + receive backing setup; no radio start/decoder
 * open. Call after confirmed handoff/future plan. On partial failure retain
 * backing for analysis; profile output commits only on success. */
typedef enum {
    C3_BIS_RX_PREPARE_ARGUMENT, C3_BIS_RX_PREPARE_PROFILE,
    C3_BIS_RX_PREPARE_TIMING, C3_BIS_RX_PREPARE_CONFIGURE,
    C3_BIS_RX_PREPARE_BACKING, C3_BIS_RX_PREPARE_TRACE,
    C3_BIS_RX_PREPARE_READY
} c3_bis_rx_prepare_stage_t;
bool c3_bis_rx_prepare(const c3_biginfo_t *,const c3_bis_plan_t *,
    const c3_base_selection_t *,c3_bis_profile_t *,c3_bis_rx_prepare_stage_t *);

/* Codec-independent owner session after RX start: drain loop, request stopping,
 * retire radio, HCI end, drain SDUs and release listener. No codec/I2S calls.
 * Partial failure returns its stage and retains unconfirmed ownership. */
typedef enum { C3_BIS_RX_SESSION_ARGUMENT, C3_BIS_RX_SESSION_LOOP,
    C3_BIS_RX_SESSION_RETIRE, C3_BIS_RX_SESSION_FINISH,
    C3_BIS_RX_SESSION_CLEAN } c3_bis_rx_session_stage_t;
typedef struct { c3_bis_rx_session_stage_t stage; c3_bis_rx_finish_t finish; }
    c3_bis_rx_session_receipt_t;
bool c3_bis_rx_session_run(const c3_bis_rx_loop_hooks_t *,void *context,
    int64_t begin_us,uint32_t run_seconds,uint32_t drain_period_ms,
    c3_bis_sdu_task_stats_t *,void (*consume)(void),c3_bis_rx_session_receipt_t *);
