#include "c3_bis_encoded.h"
#include <assert.h>
#include <string.h>
typedef struct { bool full;unsigned calls;uint16_t counter;uint8_t copy,data[100]; } worker_t;
static bool submit(uint16_t counter,uint64_t anchor,uint8_t copy,
    const uint8_t *payload,uint8_t bytes,void *context)
{
    worker_t *w=context;assert(anchor<C3_BIS_SDU_CLOCK_WRAP && bytes==100);
    ++w->calls;if(w->full)return false;
    w->counter=counter;w->copy=copy;memcpy(w->data,payload,bytes);return true;
}
int main(void)
{
    c3_bis_encoded_t state;
    c3_bis_timing_t timing={.big_sync_delay_us=7038,.presentation_delay_us=40000};
    worker_t worker={0};uint8_t payload[100];memset(payload,0x42,sizeof payload);
    assert(c3_bis_encoded_init(&state,2,1,100,&timing,8000,NULL,submit,&worker));
    c3_bis_encoded_t saved=state;
    assert(!c3_bis_encoded_init(&state,2,2,100,&timing,8000,NULL,submit,&worker));
    assert(!memcmp(&state,&saved,sizeof state));
    assert(c3_bis_encoded_offer(&state,1,9,1000,1200,0,payload,100)==C3_BIS_ENCODED_REJECTED && !worker.calls);
    assert(c3_bis_encoded_offer(&state,2,9,1000,1200,2,payload,100)==C3_BIS_ENCODED_ACCEPTED);
    assert(worker.counter==9 && worker.copy==2 && worker.data[0]==0x42);
    payload[0]=0x77;assert(worker.data[0]==0x42);
    worker.full=true;
    assert(c3_bis_encoded_offer(&state,2,10,21000,22000,0,payload,100)==C3_BIS_ENCODED_BACKPRESSURE);
    assert(c3_bis_encoded_offer(&state,2,10,21000,22000,3,payload,100)==C3_BIS_ENCODED_REJECTED);
    c3_bis_sdu_delivery_t delivery={.sdu={.counter=65535,.length=100,.valid=true,.subevent=2},
        .anchor_hus=1000,.sync_hus=15076,.presentation_hus=95076};
    memcpy(delivery.sdu.payload,payload,100);
    c3_bis_receiver_frame_t view;
    c3_bis_sequence_result_t result;uint16_t missing;
    assert(c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing));
    assert(result==C3_BIS_SEQUENCE_FORWARD && !missing && view.payload==delivery.sdu.payload);
    c3_bis_receiver_frame_t saved_view=view;
    assert(c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing));
    assert(result==C3_BIS_SEQUENCE_DUPLICATE && !memcmp(&view,&saved_view,sizeof view));
    delivery.sdu.counter=0;delivery.sdu.valid=false;delivery.sdu.length=0;delivery.sdu.subevent=0;
    assert(c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing));
    assert(result==C3_BIS_SEQUENCE_FORWARD && !missing && !view.payload && !view.length);
    delivery.sdu.counter=65535;
    assert(c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing) && result==C3_BIS_SEQUENCE_STALE);
    delivery.sdu.counter=2;
    assert(c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing) && missing==1);
    saved=state;saved_view=view;result=C3_BIS_SEQUENCE_DUPLICATE;missing=91;
    delivery.sdu.valid=true;delivery.sdu.length=99;
    assert(!c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing));
    assert(!memcmp(&state,&saved,sizeof state) && !memcmp(&view,&saved_view,sizeof view));
    assert(result==C3_BIS_SEQUENCE_DUPLICATE && missing==91);
    delivery.sdu.length=100;delivery.anchor_hus=C3_BIS_SDU_CLOCK_WRAP;
    assert(!c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing));
    c3_bis_dual_t dual;c3_bis_dual_pair_t pair;
    assert(c3_bis_encoded_init(&state,1,2,100,&timing,8000,&dual,NULL,NULL));
    uint64_t anchor=C3_BIS_SDU_CLOCK_WRAP-10000;
    assert(c3_bis_encoded_offer(&state,2,65535,anchor,1000,2,payload,100)==C3_BIS_ENCODED_ACCEPTED);
    assert(c3_bis_encoded_dual_pending(&state)==1u);
    assert(!c3_bis_encoded_pair_take(&state,5999,&pair));
    assert(c3_bis_encoded_pair_take(&state,6000,&pair));
    assert(!pair.channel[0].valid && pair.channel[1].valid && dual.recovered[1]==1);
    assert(c3_bis_encoded_dual_pending(&state)==0u);
    assert(c3_bis_encoded_offer(&state,1,0,10000,11000,1,payload,100)==C3_BIS_ENCODED_ACCEPTED);
    assert(c3_bis_encoded_offer(&state,1,0,10000,12000,2,payload,100)==C3_BIS_ENCODED_DUPLICATE);
    assert(c3_bis_encoded_pair_take(&state,26000,&pair));
    assert(pair.channel[0].counter==0 && pair.channel[0].valid && !pair.channel[1].valid);
    assert(c3_bis_encoded_dual_pending(&state)==0u);
    assert(!c3_bis_encoded_admit(&state,&delivery,&view,&result,&missing));
    return 0;
}
