#include "c3_big_control_watch.h"
void c3_big_control_watch_audio(c3_big_control_watch_t *w,uint16_t counter,uint8_t cssn)
{
    if(!w || w->fault || cssn>7u) return;
    if(!w->initialized) { w->initialized=true;w->known_cssn=cssn;return; }
    if(cssn==w->known_cssn) return;
    if(w->pending) {
        if(cssn!=w->pending_cssn) w->fault=true;
        return;
    }
    w->pending=true;w->pending_cssn=cssn;w->first_counter=counter;
}
void c3_big_control_watch_accepted(c3_big_control_watch_t *w,uint8_t cssn)
{
    if(!w || w->fault || cssn>7u) return;
    if(w->pending && cssn!=w->pending_cssn) return;
    w->initialized=true;w->known_cssn=cssn;w->pending=false;
}
bool c3_big_control_watch_tick(c3_big_control_watch_t *w,uint16_t counter)
{
    if(!w) return false;
    if(w->pending) {
        uint16_t elapsed=(uint16_t)(counter-w->first_counter);
        if(elapsed>=6u && elapsed<0x8000u) w->fault=true;
    }
    return !w->fault;
}
