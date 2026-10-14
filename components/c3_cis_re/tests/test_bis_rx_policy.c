#include "c3_bis_rx_policy.h"
#include <assert.h>
int main(void) {
 c3_bis_rx_policy_input_t s={.begin_us=1000,.now_us=100999,.silence_ms=100};
 assert(c3_bis_rx_policy(&s)==C3_BIS_RX_CONTINUE);
 s.now_us=101000;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_STOP_SILENCE);
 s.last_audio_us=100000;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_CONTINUE);
 s.now_us=200000;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_STOP_SILENCE);
 s.silence_ms=0;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_CONTINUE);
 s.last_audio_us=200001;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_STOP_CLOCK);
 s.map_fault=true;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_STOP_MAP);
 s.terminated=true;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_STOP_TERMINATION);
 s.application_stop=true;assert(c3_bis_rx_policy(&s)==C3_BIS_RX_STOP_APPLICATION);
 s=(c3_bis_rx_policy_input_t){.begin_us=1000,.now_us=2000,.last_audio_us=500,.silence_ms=100};
 assert(c3_bis_rx_policy(&s)==C3_BIS_RX_CONTINUE);
 assert(c3_bis_rx_policy(0)==C3_BIS_RX_STOP_CLOCK);
 return 0;
}
