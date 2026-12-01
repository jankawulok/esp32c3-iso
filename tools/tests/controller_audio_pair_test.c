#include "controller_audio_pair.h"
#include <assert.h>
#include <string.h>
int main(void){controller_pair_window_t q={0};controller_pair_t out;
uint8_t left[100],right[100];memset(left,0x12,100);memset(right,0x34,100);
assert(controller_pair_offer(&q,1,CONTROLLER_PAIR_MASK,left,100)==1);
assert(controller_pair_offer(&q,2,0,right,100)==1);
assert(controller_pair_offer(&q,1,0,left,100)==1);
assert(controller_pair_offer(&q,1,0,right,100)==0);
assert(controller_pair_take(&q,&out)==1 && out.counter==CONTROLLER_PAIR_MASK);
assert(controller_pair_take(&q,&out)==3 && out.counter==0);
assert(!memcmp(out.data[0],left,100)&&!memcmp(out.data[1],right,100));
assert(out.length[0]==100&&out.length[1]==100);
assert(controller_pair_offer(&q,1,0,left,100)==-1);
assert(controller_pair_offer(&q,2,17,right,100)==-2);
assert(controller_pair_take(&q,&out)==0 && out.counter==1);
assert(controller_pair_offer(&q,3,2,left,100)==-3);
assert(controller_pair_offer(&q,1,2,left,120)==-3);
controller_pair_window_t q120={0};
uint8_t left120[120],right120[120];memset(left120,0x5a,120);memset(right120,0xa5,120);
assert(controller_pair_offer(&q120,1,42,left120,120)==1);
assert(controller_pair_offer(&q120,2,42,right120,120)==1);
assert(controller_pair_offer(&q120,1,42,left,100)==-3);
assert(controller_pair_take(&q120,&out)==3&&out.counter==42&&out.length[0]==120&&out.length[1]==120);
assert(!memcmp(out.data[0],left120,120)&&!memcmp(out.data[1],right120,120));
return 0;}
