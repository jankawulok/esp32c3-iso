#include "c3_bis_frame_sink.h"
#include <assert.h>
static unsigned calls;
static const c3_bis_receiver_frame_t *expected;
static void receive(const c3_bis_receiver_frame_t *frame,void *context)
{
    assert(context==&calls && frame==expected);
    assert(frame->event_counter==65535 && frame->presentation_hus==300);
    ++calls;
}
int main(void)
{
    c3_bis_frame_sink_t sink={0};
    uint8_t bytes[155]={42};
    c3_bis_receiver_frame_t frame={.valid=true,.payload=bytes,.length=155,
        .event_counter=65535,.presentation_hus=300};
    assert(!c3_bis_frame_sink_init(NULL,155,NULL,NULL));
    assert(!c3_bis_frame_sink_init(&sink,0,NULL,NULL));
    assert(!c3_bis_frame_sink_accept(&sink,&frame));
    assert(c3_bis_frame_sink_init(&sink,155,receive,&calls));
    expected=&frame;
    assert(c3_bis_frame_sink_accept(&sink,&frame) && sink.valid==1 && calls==1);
    frame.length=154;
    assert(!c3_bis_frame_sink_accept(&sink,&frame) && calls==1);
    frame.length=155;frame.payload=NULL;
    assert(!c3_bis_frame_sink_accept(&sink,&frame));
    frame.valid=false;
    assert(!c3_bis_frame_sink_accept(&sink,&frame));
    frame.length=0;
    assert(c3_bis_frame_sink_accept(&sink,&frame) && sink.missing==1 && calls==2);
    frame.payload=bytes;
    assert(!c3_bis_frame_sink_accept(&sink,&frame));
    assert(!c3_bis_frame_sink_accept(&sink,NULL));
    assert(sink.rejected==5 && calls==2);
    assert(c3_bis_frame_sink_init(&sink,155,NULL,NULL));
    frame.payload=NULL;
    assert(c3_bis_frame_sink_accept(&sink,&frame) && sink.missing==1);
    assert(sink.valid==0 && sink.rejected==0 && calls==2);
}
