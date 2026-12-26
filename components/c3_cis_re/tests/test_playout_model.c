#include "c3_bis_playout_model.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static void dma(void) {
 c3_playout_dma_model_t s;
 assert(c3_playout_dma_init(&s,1,2,240));uint32_t token;uint64_t first=999;
 assert(!c3_playout_dma_eof(&s,1,0,&first) && first==999); /* startup silence */
 assert(c3_playout_dma_lease(&s,0,&token));
 assert(c3_playout_dma_commit(&s,0,1,token,0,120,0));
 assert(c3_playout_dma_commit(&s,0,1,token,120,120,120));
 assert(c3_playout_dma_eof(&s,1,0,&first) && first==0);
 assert(!c3_playout_dma_commit(&s,0,1,token,0,240,240)); /* reuse */
 assert(c3_playout_dma_lease(&s,0,&token));
 assert(c3_playout_dma_commit(&s,0,1,token,0,100,240));
 first=999;assert(!c3_playout_dma_eof(&s,1,0,&first) && first==999); /* partial abandonment */
 assert(!c3_playout_dma_commit(&s,0,1,token,100,140,340)); /* EOF during copy */
 assert(c3_playout_dma_lease(&s,1,&token));
 assert(c3_playout_dma_commit(&s,1,1,token,0,120,1000));
 assert(!c3_playout_dma_commit(&s,1,1,token,120,120,999)); /* sample discontinuity */
 assert(!c3_playout_dma_eof(&s,1,1,&first));
 assert(c3_playout_dma_init(&s,2,2,240));
 assert(!c3_playout_dma_commit(&s,1,1,1,0,240,0)); /* stale session */
 assert(!c3_playout_dma_eof(&s,1,1,&first));
 assert(!c3_playout_dma_init(&s,2,9,240));
}
static void clock_map(void) {
 const uint64_t wrap=167772160000ULL;
 c3_playout_clock_map_t c;uint64_t out=123;uint32_t uncertainty=0;
 assert(c3_playout_clock_init(&c,1,wrap));
 assert(!c3_playout_clock_project(&c,0,&out,&uncertainty) && out==123);
 assert(c3_playout_clock_observe(&c,wrap-1000000,1000000,1000004));
 assert(c3_playout_clock_observe(&c,1000000,2000100,2000104)); /* +100ppm, wrap */
 assert(c3_playout_clock_project(&c,3000000,&out,&uncertainty));
 assert(out==3000202 && uncertainty>0);
 c3_playout_clock_map_t before=c;
 assert(!c3_playout_clock_observe(&c,3000000,4000000,4000001)); /* implausible slope */
 assert(!memcmp(&c,&before,sizeof c));
 assert(!c3_playout_clock_observe(&c,3000000,3000000,3000100)); /* wide bracket */
 assert(!c3_playout_clock_observe(&c,999999,3000000,3000001)); /* backwards */
 assert(!c3_playout_clock_project(&c,9000000,&out,&uncertainty)); /* holdover bound */
 assert(c3_playout_clock_init(&c,2,wrap));
 assert(c3_playout_clock_observe(&c,1000000,1000000,1000000));
 assert(c3_playout_clock_observe(&c,3000000,1999900,1999900)); /* -100ppm */
 assert(c3_playout_clock_project(&c,5000000,&out,&uncertainty) && out==2999800);
 int32_t phase=123;uint32_t bound=123;
 assert(c3_playout_candidate_error(&c,2,5000000,3000000,3000100,&phase,&bound));
 assert(phase==200 && bound>0);
 phase=123;bound=123;
 assert(!c3_playout_candidate_error(&c,1,5000000,3000000,3000100,&phase,&bound));
 assert(phase==123 && bound==123);
 assert(!c3_playout_candidate_error(&c,2,5000000,1,3000100,&phase,&bound));
 uint64_t base=(1ULL<<32)+500000;
 assert(c3_playout_clock_init(&c,3,wrap));
 assert(c3_playout_clock_observe(&c,0,base,base));
 assert(c3_playout_clock_observe(&c,2000000,base+1000000,base+1000000));
 uint64_t when=base+1000500;
 assert(c3_playout_candidate_error(&c,3,2000000,(uint32_t)when,when+30,&phase,&bound));
 assert(phase==500); /* local32bit EOF wrap extended against64bit now */

}
static void simulate(int drift) {
 c3_playout_shadow_t s={0};int32_t command=0,phase=0,previous=0;
 assert(!c3_playout_shadow_observe(&s,1,0,0,10,true,&command));
 for(unsigned sec=1;sec<=1800;sec++) {
  phase+=drift-command;
  int jitter=(sec%7==0)?20:0;
  assert(c3_playout_shadow_observe(&s,1,(uint64_t)sec*1000000,phase+jitter,10,true,&command));
  assert(abs(command)<=100 && abs(command-previous)<=1);previous=command;
  assert(abs(phase)<=2000);
 }
 assert(abs(command-drift)<12 && abs(phase)<500);
 int32_t unchanged=123;
 assert(!c3_playout_shadow_observe(&s,1,1801000000ULL,100,101,true,&unchanged) && unchanged==123);
 assert(s.command_ppm==command && s.integral_ppm==0);
 assert(!c3_playout_shadow_observe(&s,2,1802000000ULL,0,1,true,&unchanged));
 assert(s.generation==2 && s.command_ppm==0);
}
static void discontinuity(void) {
 for(unsigned kind=0;kind<4;kind++) {
  c3_playout_shadow_t s={0};int32_t out=999;
  assert(!c3_playout_shadow_observe(&s,1,1000000,0,10,true,&out));
  assert(c3_playout_shadow_observe(&s,1,2000000,100,10,true,&out));
  int32_t held=s.command_ppm;out=999;
  uint64_t now=kind==2?5000001:(kind==3?1000000:3000000);
  int32_t phase=kind==0?2001:(kind==1?-2001:0);
  assert(!c3_playout_shadow_observe(&s,1,now,phase,10,true,&out));
  assert(s.reacquire_required && out==999 && s.command_ppm==held);
  assert(!c3_playout_shadow_observe(&s,1,6000000,0,10,true,&out));
  assert(s.reacquire_required && out==999);
  /* Models owner-completed reanchor, not automatic phase-zero relabeling. */
  assert(!c3_playout_shadow_observe(&s,2,7000000,0,10,true,&out));
  assert(!s.reacquire_required && s.command_ppm==0 && out==999);
  assert(c3_playout_shadow_observe(&s,2,8000000,0,10,true,&out));
  assert(out==0);
 }
}
static void phase_servo(void) {
 /* Case 1: +120 us startup offset + +27 ppm true crystal drift; RF ff arrives at t=2s.
  * Must converge smoothly to 0 us within 3s, stay within +/-5 us, and respect +/-15 ppm slew. */
 c3_playout_phase_servo_t s;
 c3_playout_phase_servo_init(&s);
 double phase_us=120.0;
 int32_t cmd=0,prev_cmd=0;
 for(unsigned frame=1;frame<=6000;frame++) {
  if(frame==200)c3_playout_phase_servo_set_ff(&s,27);
  if(frame==1000)c3_playout_phase_servo_set_ff(&s,25); /* slight RF ff mismatch (-2 ppm) */
  phase_us+=(27.0-cmd)*0.01; /* 10 ms per frame */
  int32_t sample=(int32_t)(phase_us+(phase_us>=0?0.5:-0.5));
  int32_t out=999;
  if(c3_playout_phase_servo_observe(&s,sample,&out)) {
   assert(out>=-100 && out<=100);
   assert(abs(out-prev_cmd)<=15);
   prev_cmd=cmd=out;
  } else assert(out==999);
  if(frame==350)assert(phase_us>-15.0 && phase_us<15.0);
  if(frame>=1500)assert(phase_us>-5.0 && phase_us<5.0);
 }
 /* Case 2: Negative offset (-150 us) with -35 ppm drift and single glitch outlier rejected. */
 c3_playout_phase_servo_init(&s);
 phase_us=-150.0;cmd=0;prev_cmd=0;
 int32_t dummy=999;
 assert(!c3_playout_phase_servo_observe(&s,5000,&dummy) && dummy==999 && s.err_count==0);
 assert(!c3_playout_phase_servo_observe(&s,-5000,&dummy) && dummy==999 && s.err_count==0);
 for(unsigned frame=1;frame<=3000;frame++) {
  if(frame==200)c3_playout_phase_servo_set_ff(&s,-35);
  phase_us+=(-35.0-cmd)*0.01;
  int32_t sample=(int32_t)(phase_us+(phase_us>=0?0.5:-0.5));
  int32_t out=0;
  if(c3_playout_phase_servo_observe(&s,sample,&out)) {
   assert(out>=-100 && out<=100 && abs(out-prev_cmd)<=15);
   prev_cmd=cmd=out;
  }
  if(frame>=1000)assert(phase_us>-5.0 && phase_us<5.0);
 }
}
int main(void) { discontinuity();dma();clock_map();simulate(50);simulate(-50);simulate(0);phase_servo();return 0; }
