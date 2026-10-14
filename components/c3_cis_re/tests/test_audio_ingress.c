#include <assert.h>
#include "c3_bis_audio_ingress.h"
static unsigned calls;
static bool accept=true;
static uint8_t bytes[200];
bool c3_bis_sdu_task_submit(uint16_t counter,uint64_t anchor,uint8_t subevent,
                          const uint8_t *payload,uint8_t length)
{
 assert(counter==65535 && anchor==100 && subevent==2);
 assert(payload==bytes && length==200);++calls;return accept;
}
int main(void)
{
 assert(c3_bis_audio_offer(0x3c,bytes,200,200,65535,100,2)==C3_BIS_AUDIO_QUEUED);
 accept=false;
 assert(c3_bis_audio_offer(0,bytes,200,200,65535,100,2)==C3_BIS_AUDIO_BACKPRESSURE);
 assert(calls==2);
 assert(c3_bis_audio_offer(3,bytes,200,200,65535,100,2)==C3_BIS_AUDIO_REJECTED);
 assert(c3_bis_audio_offer(0x40,bytes,200,200,65535,100,2)==C3_BIS_AUDIO_REJECTED);
 assert(c3_bis_audio_offer(0,bytes,199,200,65535,100,2)==C3_BIS_AUDIO_REJECTED);
 assert(c3_bis_audio_offer(0,bytes,201,201,65535,100,2)==C3_BIS_AUDIO_REJECTED);
 assert(c3_bis_audio_offer(0,bytes,200,200,65535,C3_BIS_SDU_CLOCK_WRAP,2)==C3_BIS_AUDIO_REJECTED);
 assert(c3_bis_audio_offer(0,bytes,200,200,65535,100,3)==C3_BIS_AUDIO_REJECTED);
 assert(c3_bis_audio_offer(0,0,200,200,65535,100,2)==C3_BIS_AUDIO_REJECTED);
 assert(calls==2);return 0;
}
