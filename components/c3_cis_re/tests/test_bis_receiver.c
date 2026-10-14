#include "c3_bis_receiver.h"
#include <assert.h>
#include <stddef.h>
static unsigned calls;
static bool want_valid;
static uint16_t want_counter=65535;
static void receive(const c3_bis_receiver_frame_t *f,void *context)
{
    assert(context==&calls);
    assert(f->valid==want_valid);
    assert(f->event_counter==want_counter);
    assert(f->anchor_hus==100u && f->sync_hus==200u && f->presentation_hus==300u);
    if(want_valid) { assert(f->length==155u && f->payload[0]==42u); }
    else { assert(f->length==0u && f->payload==NULL); }
    ++calls;
}
int main(void)
{
    c3_bis_receiver_status_t status;
    c3_broadcast_source_t source={.address_type=1,.sid=2,.address={1,2,3,4,5,6}};
    c3_bis_receiver_selection_t selection;
    assert(c3_bis_receiver_select_first());
    assert(c3_bis_receiver_get_selection(&selection) && selection.first_available && !selection.source_filtered);
    assert(c3_bis_receiver_source_matches(0,&source));
    assert(c3_bis_receiver_source_matches(0x123456,&source));
    assert(c3_bis_receiver_source_matches(0xffffff,&source));
    assert(!c3_bis_receiver_source_matches(0x1000000,&source));
    assert(!c3_bis_receiver_source_matches(0,NULL));
    source.sid=16;assert(!c3_bis_receiver_source_matches(0,&source));source.sid=2;
    assert(c3_bis_receiver_select(0x123456,&source));
    assert(c3_bis_receiver_get_selection(&selection) && !selection.first_available);
    assert(c3_bis_receiver_source_matches(0x123456,&source));
    assert(!c3_bis_receiver_source_matches(0x654321,&source));
    source.address[0]=9;assert(!c3_bis_receiver_source_matches(0x123456,&source));
    assert(c3_bis_receiver_select_first());
    assert(!c3_bis_receiver_request_stop());
    assert(c3_bis_receiver_request_start());
    assert(!c3_bis_receiver_request_start());
    assert(!c3_bis_receiver_select_first());
    assert(!c3_bis_receiver_select(1,NULL));
    c3_bis_receiver_get_status(&status);
    assert(status.state==C3_BIS_RECEIVER_START_PENDING);
    assert(c3_bis_receiver_begin());
    assert(!c3_bis_receiver_begin());
    assert(c3_bis_receiver_request_stop());
    c3_bis_receiver_receiving();
    assert(c3_bis_receiver_request_stop());
    assert(c3_bis_receiver_stop_requested());
    c3_bis_receiver_stopping();
    c3_bis_receiver_get_status(&status);
    assert(status.state==C3_BIS_RECEIVER_STOPPING);
    c3_bis_receiver_finish(true);
    assert(c3_bis_receiver_request_start());
    assert(!c3_bis_receiver_request_start());
    c3_bis_receiver_get_status(&status);
    assert(status.state==C3_BIS_RECEIVER_START_PENDING);
    assert(c3_bis_receiver_begin());
    assert(!c3_bis_receiver_stop_requested());
    c3_bis_sdu_delivery_t d={.sdu={.valid=true,.counter=65535,.length=155,.payload={42}},
        .anchor_hus=100,.sync_hus=200,.presentation_hus=300};
    c3_bis_receiver_dispatch(&d);assert(calls==0);
    c3_bis_receiver_bind(receive,&calls);
    c3_bis_receiver_dispatch(NULL);assert(calls==0);
    want_valid=true;c3_bis_receiver_dispatch(&d);assert(calls==1);
    want_valid=false;d.sdu.valid=false;c3_bis_receiver_dispatch(&d);assert(calls==1);
    d.sdu.length=0;c3_bis_receiver_dispatch(&d);assert(calls==2);
    c3_bis_delivery_sequence_t sequence={0};
    c3_bis_sequence_result_t admission=C3_BIS_SEQUENCE_STALE;
    uint16_t missing=99;
    d.sdu.length=155; /* malformed loss must not consume its sequence */
    assert(!c3_bis_receiver_delivery(&sequence,&d,&admission,&missing));
    assert(!sequence.seen && missing==99 && admission==C3_BIS_SEQUENCE_STALE);
    d.sdu.length=0;
    assert(c3_bis_receiver_delivery(&sequence,&d,&admission,&missing));
    assert(admission==C3_BIS_SEQUENCE_FORWARD && missing==0 && calls==3);
    assert(c3_bis_receiver_delivery(&sequence,&d,&admission,&missing));
    assert(admission==C3_BIS_SEQUENCE_DUPLICATE && calls==3);
    d.sdu.counter=65534;
    assert(c3_bis_receiver_delivery(&sequence,&d,&admission,&missing));
    assert(admission==C3_BIS_SEQUENCE_STALE && calls==3 && sequence.previous==65535);
    d.sdu.counter=0;want_counter=0;
    assert(c3_bis_receiver_delivery(&sequence,&d,&admission,&missing));
    assert(admission==C3_BIS_SEQUENCE_FORWARD && missing==0 && calls==4);
    c3_bis_receiver_get_status(&status);
    /* Direct dispatch before callback binding also counts its valid SDU. */
    assert(status.valid_frames==2 && status.missing_frames==3);
    assert(!c3_bis_receiver_delivery(&sequence,&d,NULL,&missing));
    assert(sequence.previous==0 && calls==4);
    c3_bis_receiver_bind(NULL,NULL);c3_bis_receiver_dispatch(&d);assert(calls==4);
    c3_bis_receiver_finish(false);
    assert(!c3_bis_receiver_request_start());
    assert(!c3_bis_receiver_begin());
}
