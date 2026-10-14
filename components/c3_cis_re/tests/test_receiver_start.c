#include "c3_bis_receiver_owner.h"
#include <assert.h>
#include <stddef.h>
typedef struct { unsigned init,prepare,run,rearm,complete,disable,life; bool init_ok,clean,stop;unsigned waits; } test_t;
static bool initialize(void *p) { test_t *t=p;++t->init;return t->init_ok; }
static bool prepare(uint32_t n,void *p) { test_t *t=p;assert(n==++t->prepare);return true; }
static bool run(void *p) { test_t *t=p;++t->run;if(t->stop) assert(c3_bis_receiver_request_stop());return true; }
static bool rearm(void *p) { ++((test_t *)p)->rearm;return true; }
static bool complete(uint32_t n,bool clean,void *p)
{ test_t *t=p;assert(n==++t->complete && clean);return t->clean; }
static void disable(void *p) { ++((test_t *)p)->disable; }
static void frame(const c3_bis_receiver_frame_t *f,void *p) { (void)f;(void)p;assert(false); }
static void lifecycle(const c3_bis_receiver_status_t *s,void *p)
{ assert(s);++((test_t *)p)->life; }
static void *expected_wait_context;
static bool wait_start(void *p) { assert(p==expected_wait_context);++((test_t *)p)->waits;return false; }
static void idle(void)
{ c3_bis_receiver_status_t s;c3_bis_receiver_get_status(&s);assert(s.state==C3_BIS_RECEIVER_IDLE); }
int main(void)
{
    test_t t={.init_ok=true,.clean=true};
    const c3_bis_receiver_owner_ops_t ops={prepare,run,rearm,complete,disable};
    c3_bis_receiver_start_t config={.ops=&ops,.frame=frame,.lifecycle=lifecycle,
        .context=&t,.initialize=initialize,.mode=C3_BIS_OWNER_AUTOMATIC,.max_sessions=2};
    c3_bis_receiver_start_stage_t stage;
    assert(!c3_bis_receiver_start(NULL,&stage) && stage==C3_BIS_START_ARGUMENT);
    config.wait_start=wait_start;
    assert(!c3_bis_receiver_start(&config,&stage) && !t.init);idle();
    config.wait_start=NULL;config.mode=C3_BIS_OWNER_CONTROLLED;
    assert(!c3_bis_receiver_start(&config,&stage) && !t.init);idle();
    config.mode=C3_BIS_OWNER_AUTOMATIC;config.frame=NULL;
    assert(!c3_bis_receiver_start(&config,&stage) && !t.init);idle();
    config.frame=frame;
    assert(c3_bis_receiver_request_start());
    assert(!c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_STATE && !t.init);
    assert(c3_bis_receiver_begin());c3_bis_receiver_finish(true);idle();
    t.init_ok=false;
    assert(!c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_INITIALIZE);
    assert(t.init==1 && !t.prepare && !t.life);idle();
    t=(test_t){.init_ok=true,.clean=true};
    assert(c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_CLEAN);
    assert(t.init==1 && t.prepare==2 && t.run==2 && t.rearm==1 && t.complete==2 && t.disable==1);
    assert(t.life>0);idle();
    unsigned notified=t.life;
    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    c3_bis_receiver_finish(true);assert(t.life==notified);idle();
    t=(test_t){.init_ok=true,.clean=true};
    config.mode=C3_BIS_OWNER_CONTROLLED;config.wait_start=wait_start;config.max_sessions=1;
    assert(c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_CLEAN);
    assert(t.run==1 && !t.rearm && t.disable==1);idle();
    t=(test_t){.init_ok=true,.clean=true,.stop=true};
    config.mode=C3_BIS_OWNER_UNTIL_STOP;config.wait_start=NULL;config.max_sessions=0;
    assert(c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_CLEAN);
    assert(t.run==1 && !t.rearm && t.disable==1);idle();
    t=(test_t){.init_ok=true,.clean=true,.stop=true};
    expected_wait_context=&t;
    config.mode=C3_BIS_OWNER_CONTROLLED;config.wait_start=wait_start;config.max_sessions=0;
    assert(c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_CLEAN);
    assert(t.waits==1 && t.run==1 && !t.rearm);idle();
    config.mode=C3_BIS_OWNER_AUTOMATIC;config.wait_start=NULL;config.max_sessions=2;
    t=(test_t){.init_ok=true,.clean=false};
    assert(!c3_bis_receiver_start(&config,&stage) && stage==C3_BIS_START_SERVICE);
    assert(t.prepare==1 && t.run==1 && t.complete==1 && !t.rearm && t.disable==1);
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    assert(status.state==C3_BIS_RECEIVER_FAILED);
    assert(!c3_bis_receiver_request_start());
    return 0;
}
