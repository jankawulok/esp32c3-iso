#include <assert.h>
#include <string.h>
#include "c3_big_control.h"
typedef struct { unsigned calls;bool accept; } publish_t;
static bool publish_map(const c3_big_channel_map_ind_t *map,uint8_t cssn,void *context)
{
    publish_t *p=context;++p->calls;
    assert(map->instant==2 && map->channel_map[0]==3 && cssn==2);
    return p->accept;
}
int main(void)
{
    uint8_t terminate[] = {1, 0x13, 0xfe, 0xff};
    c3_big_terminate_ind_t term = {0};
    assert(c3_big_terminate_decode(terminate, sizeof terminate, &term));
    assert(term.reason == 0x13 && term.instant == 65534);
    c3_big_terminate_ind_t term_saved = term;
    for (unsigned n=0;n<4;++n) assert(!c3_big_terminate_decode(terminate,n,&term));
    assert(!c3_big_terminate_decode(terminate,5,&term));
    assert(!c3_big_terminate_decode(NULL,4,&term));
    assert(!c3_big_terminate_decode(terminate,4,NULL));
    terminate[0]=0;
    assert(!c3_big_terminate_decode(terminate,4,&term));
    terminate[0]=1; terminate[1]=0;
    assert(!c3_big_terminate_decode(terminate,4,&term));
    assert(term.reason==term_saved.reason && term.instant==term_saved.instant);
    terminate[1]=255; terminate[2]=0; terminate[3]=0;
    assert(c3_big_terminate_decode(terminate,4,&term));
    assert(term.reason==255 && term.instant==0);
    uint8_t p[] = {0, 0xe7, 0xff, 0xff, 0xff, 0x1f, 2, 0};
    c3_big_channel_map_ind_t out = {{0}, 0};
    assert(c3_big_channel_map_decode(p, 8, 65530, &out) == C3_BIG_MAP_OK);
    assert(out.instant == 2 && !memcmp(out.channel_map, p + 1, 5));
    assert(c3_big_channel_map_decode(p, 8, 1, &out) == C3_BIG_MAP_OK);
    assert(c3_big_channel_map_decode(p, 8, 2, &out) == C3_BIG_MAP_OK);
    c3_big_channel_map_ind_t saved = out;
    assert(c3_big_channel_map_decode(p, 8, 3, &out) == C3_BIG_MAP_INSTANT_PASSED);
    assert(!memcmp(&saved, &out, sizeof out));
    assert(c3_big_channel_map_decode(p, 8, (uint16_t)(2-32767), &out) == C3_BIG_MAP_INSTANT_PASSED);
    assert(c3_big_channel_map_decode(p, 8, (uint16_t)(2-32766), &out) == C3_BIG_MAP_OK);
    for (unsigned n = 0; n < 8; ++n)
        assert(c3_big_channel_map_decode(p, n, 0, &out) == C3_BIG_MAP_BAD_LENGTH);
    assert(c3_big_channel_map_decode(p, 9, 0, &out) == C3_BIG_MAP_BAD_LENGTH);
    p[5] = 0x3f;
    assert(c3_big_channel_map_decode(p, 8, 0, &out) == C3_BIG_MAP_INVALID);
    memset(p + 1, 0, 5); p[1] = 1;
    assert(c3_big_channel_map_decode(p, 8, 0, &out) == C3_BIG_MAP_INVALID);
    p[1] = 3;
    assert(c3_big_channel_map_decode(p, 8, 0, &out) == C3_BIG_MAP_OK);
    p[0] = 1;
    assert(c3_big_channel_map_decode(p, 8, 0, &out) == C3_BIG_MAP_UNSUPPORTED);
    assert(c3_big_channel_map_decode(NULL, 8, 0, &out) == C3_BIG_MAP_BAD_ARGUMENT);
    assert(c3_big_channel_map_decode(p, 8, 0, NULL) == C3_BIG_MAP_BAD_ARGUMENT);

    uint8_t old_map[5] = {0xe7,255,255,255,31};
    uint8_t update[8] = {0,255,255,255,255,31,2,0};
    c3_big_map_state_t state;
    assert(c3_big_map_init(&state, old_map));
    assert(c3_big_map_stage(&state, update, 8, 4, 65530) == C3_BIG_MAP_STAGED);
    assert(c3_big_map_apply(&state, 65535) == C3_BIG_MAP_UNCHANGED);
    assert(!memcmp(state.active_map, old_map, 5));
    assert(c3_big_map_stage(&state, update, 8, 4, 1) == C3_BIG_MAP_DUPLICATE);
    assert(c3_big_map_stage(&state, update, 8, 5, 1) == C3_BIG_MAP_CONFLICT);
    update[1] = 0xf7;
    assert(c3_big_map_stage(&state, update, 8, 4, 1) == C3_BIG_MAP_CONFLICT);
    update[1] = 255;
    assert(c3_big_map_apply(&state, 2) == C3_BIG_MAP_APPLIED);
    assert(!state.pending && !memcmp(state.active_map, update + 1, 5));
    assert(c3_big_map_apply(&state, 3) == C3_BIG_MAP_UNCHANGED);
    assert(c3_big_map_stage(&state, update, 8, 4, 3) == C3_BIG_MAP_REJECTED);
    assert(c3_big_map_init(&state, old_map));
    assert(c3_big_map_stage(&state, update, 8, 7, 0) == C3_BIG_MAP_STAGED);
    assert(c3_big_map_apply(&state, 3) == C3_BIG_MAP_MISSED);
    assert(state.pending && !memcmp(state.active_map, old_map, 5));
    assert(c3_big_map_stage(&state, update, 8, 8, 0) == C3_BIG_MAP_REJECTED);

    c3_biginfo_t info = {.num_bis=1,.nse=3,.sub_interval_us=994,
        .bis_spacing_us=994,.iso_interval=8,.seed_access_address=0x12345678,
        .base_crc_init=0x9c64,.channel_map={255,255,255,255,31}};
    c3_big_control_plan_t plan;
    assert(c3_big_control_plan(&info, 0, 0, &plan));
    assert(plan.offset_us == 2982 && plan.start_hus == 5964);
    assert(plan.access_address == (0x12345678u ^ 0x02a40000u));
    assert(plan.crc_init == 0x9c6400 && plan.channel < 37);
    info.num_bis=2; info.bis_spacing_us=3500;
    assert(c3_big_control_plan(&info, 0, 65535, &plan));
    assert(plan.offset_us == 7000 && plan.event_counter == 65535);
    info.bis_spacing_us=400; info.sub_interval_us=994;
    assert(c3_big_control_plan(&info, 0, 0, &plan) && plan.offset_us == 2982);
    info.bis_spacing_us=1200; info.sub_interval_us=2400;
    assert(c3_big_control_plan(&info, 0, 0, &plan) && plan.offset_us == 7200 && plan.start_hus == 14400);
    info.bis_spacing_us=1000; info.sub_interval_us=994;
    c3_big_control_plan_t saved_plan=plan;
    assert(!c3_big_control_plan(&info, 0, 0, &plan));
    assert(!memcmp(&saved_plan, &plan, sizeof plan));
    info.num_bis=1; info.bis_spacing_us=10000;
    assert(!c3_big_control_plan(&info, 0, 0, &plan));
    info.bis_spacing_us=994;
    const uint64_t wrap=UINT64_C(625)<<28;
    assert(c3_big_control_plan(&info, wrap-100, 0, &plan));
    assert(plan.start_hus == 5864);
    info.channel_map[4]=255;
    assert(!c3_big_control_plan(&info, 0, 0, &plan));
    c3_big_control_packet_t packet={0};
    uint8_t stop[]={1,0x13,2,0};
    assert(c3_big_control_packet_decode(0x1f,stop,4,65530,&packet));
    assert(packet.kind==C3_BIG_CONTROL_TERMINATE && packet.cssn==7);
    assert(packet.termination.reason==0x13 && packet.termination.instant==2);
    c3_big_control_packet_t packet_saved=packet;
    assert(!c3_big_control_packet_decode(0x3f,stop,4,65530,&packet));
    assert(!memcmp(&packet,&packet_saved,sizeof packet));
    assert(!c3_big_control_packet_decode(0x5f,stop,4,65530,&packet));
    assert(!c3_big_control_packet_decode(0x1c,stop,4,65530,&packet));
    assert(!c3_big_control_packet_decode(3,NULL,4,0,&packet));
    uint8_t map[]={0,3,0,0,0,0,2,0};
    assert(c3_big_control_packet_decode(3,map,8,65530,&packet));
    assert(packet.kind==C3_BIG_CONTROL_MAP && packet.map.instant==2);
    assert(c3_big_control_packet_decode(3,map,8,3,&packet));
    assert(packet.kind==C3_BIG_CONTROL_REJECTED &&
           packet.map_result==C3_BIG_MAP_INSTANT_PASSED);
    stop[1]=0;
    assert(c3_big_control_packet_decode(3,stop,4,0,&packet));
    assert(packet.kind==C3_BIG_CONTROL_REJECTED);
    c3_big_control_watch_t watch={0};
    bool terminated=false;
    c3_big_terminate_ind_t latched={.reason=42,.instant=99};
    publish_t publication={0};
    assert(c3_big_control_apply(NULL,&watch,&terminated,&latched,publish_map,&publication)==C3_BIG_CONTROL_APPLY_INVALID);
    assert(!terminated && latched.reason==42 && !publication.calls);
    c3_big_control_watch_audio(&watch,0,0);
    c3_big_control_watch_audio(&watch,1,2);
    assert(watch.pending && watch.known_cssn==0);
    assert(c3_big_control_packet_decode(3u|(2u<<2),map,8,65530,&packet));
    assert(c3_big_control_apply(&packet,&watch,&terminated,&latched,NULL,&publication)==C3_BIG_CONTROL_APPLY_INVALID);
    assert(!publication.calls && watch.pending);
    assert(c3_big_control_apply(&packet,&watch,&terminated,&latched,publish_map,&publication)==C3_BIG_CONTROL_APPLY_MAP_FAILED);
    assert(publication.calls==1 && watch.pending && watch.known_cssn==0 && !terminated);
    publication.accept=true;
    assert(c3_big_control_apply(&packet,&watch,&terminated,&latched,publish_map,&publication)==C3_BIG_CONTROL_APPLY_MAP);
    assert(publication.calls==2 && !watch.pending && watch.known_cssn==2 && !terminated);
    stop[1]=0x13;
    assert(c3_big_control_packet_decode(3u|(3u<<2),stop,4,0,&packet));
    assert(c3_big_control_apply(&packet,&watch,&terminated,&latched,NULL,NULL)==C3_BIG_CONTROL_APPLY_TERMINATE);
    assert(terminated && latched.reason==0x13 && watch.known_cssn==3 && publication.calls==2);
    uint16_t first_instant=latched.instant;
    stop[1]=0x16;
    assert(c3_big_control_packet_decode(3u|(4u<<2),stop,4,0,&packet));
    assert(c3_big_control_apply(&packet,&watch,&terminated,&latched,publish_map,&publication)==C3_BIG_CONTROL_APPLY_DUPLICATE);
    assert(latched.reason==0x13 && latched.instant==first_instant && watch.known_cssn==3 && publication.calls==2);
    assert(c3_big_control_packet_decode(3,map,8,3,&packet));
    assert(c3_big_control_apply(&packet,&watch,&terminated,&latched,publish_map,&publication)==C3_BIG_CONTROL_APPLY_REJECTED);
    assert(publication.calls==2 && latched.reason==0x13);
    return 0;
}
