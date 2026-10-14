#include "c3_bis_rx_candidate.h"
#include <assert.h>
int main(void) {
 const unsigned char data[]={0x29,0x16,0x51,0x18,0x40,0x9c,0x00,0x01,0x02,0x06,0x00,0x00,0x00,0x00,0x0a,0x02,0x01,0x08,0x02,0x02,0x01,0x03,0x04,0x64,0x00,0x00,0x01,0x06,0x05,0x03,0x01,0x00,0x00,0x00,0x02,0x06,0x05,0x03,0x02,0x00,0x00,0x00};
 c3_biginfo_t info={.num_bis=2,.sdu_interval_us=10000,.max_sdu=251};
 c3_bis_rx_candidate_t candidate;
 c3_bis_rx_candidate_reset();
 assert(c3_bis_rx_candidate_offer(data,sizeof(data),&info,&candidate)==C3_BIS_RX_CANDIDATE_ACCEPTED);
 assert(candidate.base.bis_index==1 && candidate.base.channel_allocation==1);
 assert(candidate.bis2_supported && candidate.bis2_base.channel_allocation==2);
 assert(c3_bis_rx_candidate_select(&candidate,2));
 assert(candidate.base.bis_index==2 && candidate.base.channel_allocation==2 && candidate.base.frame_bytes==100);
 assert(!c3_bis_rx_candidate_select(&candidate,3) && candidate.base.bis_index==2);
 assert(c3_bis_rx_candidate_select(&candidate,2));
 info.payload_count=1; c3_bis_rx_candidate_t fresh;
 assert(c3_bis_rx_candidate_refresh(&candidate,&info,&fresh));
 assert(fresh.base.bis_index==2 && fresh.bis2_supported);
 return 0;
}
