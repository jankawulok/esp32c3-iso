#include "c3_bis_rx_policy.h"
#include <stddef.h>
c3_bis_rx_stop_reason_t c3_bis_rx_policy(const c3_bis_rx_policy_input_t *s)
{
    if (!s) return C3_BIS_RX_STOP_CLOCK;
    if (s->application_stop) return C3_BIS_RX_STOP_APPLICATION;
    if (s->terminated) return C3_BIS_RX_STOP_TERMINATION;
    if (s->map_fault) return C3_BIS_RX_STOP_MAP;
    if (s->begin_us<0 || s->now_us<s->begin_us || s->last_audio_us<0 ||
        s->last_audio_us>s->now_us)
        return C3_BIS_RX_STOP_CLOCK;
    int64_t reference=s->last_audio_us ? s->last_audio_us : s->begin_us;
    if (s->silence_ms && s->now_us-reference >= (int64_t)s->silence_ms*1000)
        return C3_BIS_RX_STOP_SILENCE;
    return C3_BIS_RX_CONTINUE;
}

c3_bis_rx_supervision_t c3_bis_rx_supervise(
    const c3_bis_rx_policy_input_t *input,
    c3_big_control_watch_t *watch, uint16_t event_counter)
{
    c3_bis_rx_supervision_t result = { .reason=C3_BIS_RX_STOP_CLOCK };
    if (!input) return result;
    c3_bis_rx_policy_input_t policy=*input;
    if (watch && !policy.application_stop && !policy.terminated &&
        !c3_big_control_watch_tick(watch,event_counter)) {
        result.control_fault=true;
        policy.map_fault=true;
    }
    result.reason=c3_bis_rx_policy(&policy);
    return result;
}
