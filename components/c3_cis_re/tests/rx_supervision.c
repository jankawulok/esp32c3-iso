#include <assert.h>
#include "c3_bis_rx_policy.h"
int main(void) {
 c3_bis_rx_policy_input_t p={.begin_us=100,.now_us=200};
 c3_big_control_watch_t w={.initialized=true,.pending=true,.first_counter=65533};
 c3_bis_rx_supervision_t r=c3_bis_rx_supervise(&p,&w,2);
 assert(r.reason==C3_BIS_RX_CONTINUE && !r.control_fault);
 r=c3_bis_rx_supervise(&p,&w,3);
 assert(r.reason==C3_BIS_RX_STOP_MAP && r.control_fault);
 w.fault=false;p.application_stop=true;
 r=c3_bis_rx_supervise(&p,&w,4);
 assert(r.reason==C3_BIS_RX_STOP_APPLICATION && !w.fault);
 p.application_stop=false;p.terminated=true;
 r=c3_bis_rx_supervise(&p,&w,4);
 assert(r.reason==C3_BIS_RX_STOP_TERMINATION && !w.fault);
 p.terminated=false;p.silence_ms=1;p.now_us=1100;
 r=c3_bis_rx_supervise(&p,0,0);
 assert(r.reason==C3_BIS_RX_STOP_SILENCE);
 assert(c3_bis_rx_supervise(0,0,0).reason==C3_BIS_RX_STOP_CLOCK);
 /* Verify extracted composition against the previous decision sequence for
  * every precedence combination, including counter wrap and half-range. */
 const uint16_t counters[]={65533,65534,2,3,4,32765};
 for(unsigned mask=0;mask<32;mask++) {
  for(unsigned i=0;i<sizeof(counters)/sizeof(counters[0]);i++) {
   c3_bis_rx_policy_input_t input={.application_stop=(mask&1)!=0,
    .terminated=(mask&2)!=0,.map_fault=(mask&4)!=0,
    .begin_us=100,.now_us=(mask&8)?50:2100,
    .last_audio_us=0,.silence_ms=(mask&16)?1:0};
   c3_big_control_watch_t expected={.initialized=true,.pending=true,
    .first_counter=65533},actual=expected;
   bool fault=false;
   c3_bis_rx_policy_input_t previous=input;
   if(!previous.application_stop && !previous.terminated &&
      !c3_big_control_watch_tick(&expected,counters[i])) {
    fault=true;previous.map_fault=true;
   }
   c3_bis_rx_supervision_t result=c3_bis_rx_supervise(&input,&actual,counters[i]);
   assert(result.reason==c3_bis_rx_policy(&previous));
   assert(result.control_fault==fault);
   assert(actual.fault==expected.fault && actual.pending==expected.pending);
  }
 }
 return 0;
}
