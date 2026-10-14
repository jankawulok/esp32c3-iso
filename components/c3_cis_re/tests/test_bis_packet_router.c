#include "c3_bis_packet_router.h"
#include <assert.h>
#include <string.h>
typedef struct { unsigned publishes;bool publish_ok,admit;uint8_t cssn; } fixture_t;
static bool publish(const c3_big_channel_map_ind_t *map,uint8_t cssn,void *context)
{
    fixture_t *f=context;assert(map->channel_map[0]==255u);
    ++f->publishes;f->cssn=cssn;return f->publish_ok;
}
static bool admit(const c3_big_control_packet_t *control,void *context)
{ assert(control->kind==C3_BIG_CONTROL_MAP);return ((fixture_t *)context)->admit; }
int main(void)
{
    c3_bis_packet_router_t router;
    fixture_t f={.publish_ok=true,.admit=true};
    uint8_t audio[100]={0},map[]={0,255,255,255,255,31,20,0},term[]={1,0x16,20,0};
    c3_bis_packet_result_t result;
    assert(c3_bis_packet_router_init(&router,1,2,100,6,publish,admit,&f));
    c3_bis_packet_router_t saved=router;
    assert(!c3_bis_packet_router_init(&router,2,2,100,6,publish,admit,&f));
    assert(!memcmp(&router,&saved,sizeof router));
    c3_bis_packet_t p={.counter=10,.slot=0,.bis_index=1,.length=100,.payload=audio};
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_AUDIO);
    p.slot=5;p.bis_index=2;p.copy_index=2;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_AUDIO);
    p.bis_index=3;p.header=4;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED);
    assert(!router.watch.pending);
    p.bis_index=2;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_AUDIO && router.watch.pending);
    p.header=7;p.payload=map;p.length=sizeof map;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED && !f.publishes);
    p.slot=6;p.bis_index=0;p.copy_index=0;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_CONTROL);
    assert(result.applied==C3_BIG_CONTROL_APPLY_MAP && f.publishes==1 && f.cssn==1 && !router.watch.pending);
    /* Failed publication never acknowledges the new CSSN. */
    p=(c3_bis_packet_t){.counter=11,.slot=0,.bis_index=1,.header=8,.length=100,.payload=audio};
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_AUDIO && router.watch.pending);
    p=(c3_bis_packet_t){.counter=11,.slot=6,.header=11,.length=sizeof map,.payload=map};
    f.publish_ok=false;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_CONTROL);
    assert(result.applied==C3_BIG_CONTROL_APPLY_MAP_FAILED && router.watch.pending && router.watch.known_cssn==1);
    f.admit=false;unsigned count=f.publishes;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_FILTERED && f.publishes==count);
    /* Termination bypasses the map filter and blocks all subsequent audio. */
    p.payload=term;p.length=sizeof term;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_CONTROL);
    assert(result.applied==C3_BIG_CONTROL_APPLY_TERMINATE && router.terminated && router.termination.reason==0x16);
    term[1]=0x08;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_CONTROL);
    assert(result.applied==C3_BIG_CONTROL_APPLY_DUPLICATE && router.termination.reason==0x16);
    p=(c3_bis_packet_t){.slot=0,.bis_index=1,.payload=audio,.length=100};
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_BLOCKED);
    /* New session and selected BIS2 identity. */
    assert(c3_bis_packet_router_init(&router,2,1,100,3,publish,NULL,&f));
    p.bis_index=1;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED);
    p.bis_index=2;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_AUDIO);
    p.length=99;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED);
    p=(c3_bis_packet_t){.slot=3,.bis_index=2,.header=3,.payload=term,.length=sizeof term};
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED && !router.terminated);
    p.bis_index=0;p.header=67;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED);
    p.header=3;uint8_t unknown[]={2};p.payload=unknown;p.length=1;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_CONTROL && result.applied==C3_BIG_CONTROL_APPLY_REJECTED);
    p.payload=NULL;
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_REJECTED);
    assert(!router.terminated);
    p=(c3_bis_packet_t){.slot=0,.bis_index=2,.header=4,.payload=audio,.length=100,.counter=11};
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_AUDIO && router.watch.pending);
    assert(!c3_big_control_watch_tick(&router.watch,17));
    assert(c3_bis_packet_route(&router,&p,&result)==C3_BIS_PACKET_BLOCKED);
    return 0;
}
