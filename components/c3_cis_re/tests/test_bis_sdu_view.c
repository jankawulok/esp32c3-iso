#include "c3_bis_sdu_view.h"
#include <assert.h>
#include <string.h>
int main(void)
{
    c3_bis_sdu_delivery_t d={.sdu={.valid=true,.length=155,.counter=65535,
        .subevent=2},.anchor_hus=17,.sync_hus=19,.presentation_hus=21};
    d.sdu.payload[0]=42;
    c3_bis_receiver_frame_t v;
    assert(c3_bis_sdu_view(&d,&v));
    assert(v.payload==d.sdu.payload && v.length==155 && v.payload[0]==42);
    assert(v.valid && v.event_counter==65535 && v.selected_subevent==2);
    assert(v.anchor_hus==17 && v.sync_hus==19 && v.presentation_hus==21);
    memset(&v,0xa5,sizeof(v));
    c3_bis_receiver_frame_t untouched=v;
    d.sdu.length=156;
    assert(!c3_bis_sdu_view(&d,&v));
    assert(memcmp(&v,&untouched,sizeof(v))==0);
    d.sdu.length=0;
    assert(!c3_bis_sdu_view(&d,&v));
    d.sdu.valid=false;d.sdu.length=1;
    assert(!c3_bis_sdu_view(&d,&v));
    d.sdu.length=0;
    assert(c3_bis_sdu_view(&d,&v));
    assert(!v.valid && v.payload==NULL && v.length==0 && v.event_counter==65535);
    assert(!c3_bis_sdu_view(NULL,&v));
    assert(!c3_bis_sdu_view(&d,NULL));
    return 0;
}
