#include "c3_iso_arbiter_shadow.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static c3_iso_shadow_node_t node(uint32_t id,uint64_t time)
{
    return (c3_iso_shadow_node_t){id,{.start_hus=time%C3_ISO_SCHED_WRAP,
        .duration_hus=1000,.priority=5}};
}
static bool step(c3_iso_shadow_calendar_t *c,uint64_t now,c3_iso_shadow_step_result_t *r)
{
    now%=C3_ISO_SCHED_WRAP;
    return c3_iso_shadow_step(c,(uint32_t)(now/625),(uint32_t)(now%625),2,r);
}
static void seed(c3_iso_shadow_calendar_t *c,unsigned count,uint64_t base)
{
    assert(c3_iso_shadow_calendar_init(c,1));
    for(unsigned i=0;i<count;++i)c->pending[i]=node(i+1,base+2200*i);
    c->count=(uint8_t)count;c->last_id=count;
}
static void boundaries(void)
{
    c3_iso_shadow_calendar_t c,before;
    c3_iso_shadow_step_result_t r={0},saved;
    seed(&c,0,0);assert(step(&c,0,&r) && r.action==C3_ISO_STEP_IDLE && !r.timer.has_head);
    seed(&c,2,10000);assert(step(&c,0,&r) && r.action==C3_ISO_STEP_WAIT && c.count==2);
    assert(step(&c,8750,&r) && r.action==C3_ISO_STEP_START && r.start.id==1);
    assert(c.start_callback_pending && c.arbiter_owned && c.event_live && c.count==1);
    before=c;assert(step(&c,10950,&r) && r.action==C3_ISO_STEP_BUSY && !memcmp(&c,&before,sizeof c));
    assert(c3_iso_shadow_start_complete(&c,1,1,C3_ISO_PUBLICATION_UNKNOWN));
    before=c;assert(step(&c,10950,&r) && r.action==C3_ISO_STEP_BUSY && !memcmp(&c,&before,sizeof c));
    /* The first late event is deferred, a following DUE event starts once. */
    seed(&c,2,10000);assert(step(&c,10950,&r));
    assert(r.action==C3_ISO_STEP_START && r.start.id==2 && r.deferred_id==1 && r.cancellation_needed);
    assert(c.cancel_count==1 && c.canceled[0].id==1 && !c.count);
    /* Native double-late assertion is surfaced without partial mutation. */
    seed(&c,2,10000);before=c;
    assert(step(&c,20000,&r) && r.action==C3_ISO_STEP_DOUBLE_LATE && !memcmp(&c,&before,sizeof c));
    seed(&c,1,10000);assert(step(&c,20000,&r) && r.action==C3_ISO_STEP_IDLE && r.deferred_id==1);
    assert(c.cancel_count==1 && r.cancellation_needed && !r.timer.has_head);
    assert(c3_iso_shadow_dispatch_begin(&c));before=c;
    assert(step(&c,20000,&r) && r.action==C3_ISO_STEP_BUSY && !memcmp(&c,&before,sizeof c));
    /* No space for a late receipt: fail without losing the event. */
    seed(&c,1,10000);
    for(unsigned i=0;i<8;++i)c.canceled[i]=node(i+2,30000+2200*i);
    c.cancel_count=8;c.last_id=9;before=c;saved=r;
    assert(!step(&c,20000,&r) && !memcmp(&c,&before,sizeof c) && !memcmp(&r,&saved,sizeof r));
    seed(&c,1,10000);c.revision=UINT32_MAX;before=c;
    assert(!step(&c,8750,&r) && !memcmp(&c,&before,sizeof c));
    seed(&c,1,10000);before=c;saved=r;
    assert(!c3_iso_shadow_step(&c,0,625,2,&r) && !memcmp(&c,&before,sizeof c) && !memcmp(&r,&saved,sizeof r));
    assert(!c3_iso_shadow_step(&c,0,0,2,(void *)&c) && !memcmp(&c,&before,sizeof c));
}
static void repeated(void)
{
    c3_iso_shadow_calendar_t c;
    assert(c3_iso_shadow_calendar_init(&c,7));
    uint32_t id=0,started=0,canceled=0;
    /* Seven logical opportunities: three copies each for two channels and ACL.
     * Synthetic geometry exercises lifecycle only, not real RF feasibility/QoS.
     * Cross wrap, reuse the empty calendar, alternate retirement ordering. */
    for(unsigned round=0;round<4000;++round) {
        uint64_t base=(C3_ISO_SCHED_WRAP-60000u+20000u*(uint64_t)round)%C3_ISO_SCHED_WRAP;
        uint64_t admission=(base+C3_ISO_SCHED_WRAP-5000u)%C3_ISO_SCHED_WRAP;
        for(unsigned slot=0;slot<7;++slot) {
            c3_iso_shadow_node_t n=node(++id,base+2200u*slot);
            c3_iso_shadow_proposal_t p;
            assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,(uint32_t)(admission/625),
                (uint32_t)(admission%625),2,&p));
            assert(p.result.decision==C3_ISO_SHADOW_ALLOW && c3_iso_shadow_calendar_commit(&c,&p));
        }
        uint32_t first=id-6;
        /* Explicitly cancel redundant never-published opportunities. */
        if(round%2==0) {
            assert(c3_iso_shadow_calendar_cancel(&c,7,first+2));
            assert(c3_iso_shadow_calendar_cancel(&c,7,first+5));
        }
        assert(c3_iso_shadow_dispatch_begin(&c));
        while(c.callback_pending || c.dispatch_remaining) {
            c3_iso_shadow_node_t n;assert(c3_iso_shadow_dispatch_take(&c,&n));
            assert(c3_iso_shadow_dispatch_complete(&c,7,n.id));++canceled;
        }
        assert(c3_iso_shadow_dispatch_end(&c));
        for(unsigned slot=0;slot<7;++slot) {
            if(round%2==0 && (slot==2 || slot==5))continue;
            c3_iso_shadow_step_result_t r;
            uint64_t now=(base+2200u*slot+C3_ISO_SCHED_WRAP-1250u)%C3_ISO_SCHED_WRAP;
            assert(step(&c,now,&r) && r.action==C3_ISO_STEP_START && r.start.id==first+slot);
            uint32_t active=r.start.id;
            assert(c3_iso_shadow_start_complete(&c,7,active,C3_ISO_PUBLICATION_CONFIRMED));
            c3_iso_shadow_calendar_t before=c;
            assert(!c3_iso_shadow_program_retired(&c,6,active) && !memcmp(&c,&before,sizeof c));
            assert(!c3_iso_shadow_active_removed(&c,7,active+1) && !memcmp(&c,&before,sizeof c));
            if((round+slot)%2) {
                assert(c3_iso_shadow_program_retired(&c,7,active) && c.event_live);
                assert(c3_iso_shadow_active_removed(&c,7,active));
            } else {
                assert(c3_iso_shadow_active_removed(&c,7,active) && c.event_live);
                assert(c3_iso_shadow_program_retired(&c,7,active));
            }
            assert(!c.event_live);++started;
        }
        assert(!c.count && !c.cancel_count && !c.event_live && !c.dispatch_open);
    }
    assert(started==24000 && canceled==4000 && id==28000);
    assert(c3_iso_shadow_calendar_next_generation(&c,8));
    printf("arbiter dispatch: PASS (%u started, %u canceled; synthetic, no radio)\n",started,canceled);
}
/* Independent composition of public primitives: original copy/commit step.
 * Compare the compact implementation's live state, not unused array tail bytes. */
static bool reference(c3_iso_shadow_calendar_t *c,uint32_t nc,uint32_t nf,uint8_t delay,
    c3_iso_shadow_step_result_t *out)
{
    c3_iso_shadow_step_result_t r={0};
    if(!c3_iso_shadow_timer_plan(c,nc,nf,delay,&r.timer))return false;
    r.cancellation_needed=c->cancel_count!=0;
    if(c->event_live || c->dispatch_open){r.action=C3_ISO_STEP_BUSY;*out=r;return true;}
    c3_iso_shadow_calendar_t next=*c;
    if(r.timer.has_head && r.timer.head_timing==C3_ISO_PREPARE_LATE) {
        r.deferred_id=next.pending[0].id;
        if(!c3_iso_shadow_calendar_cancel(&next,next.generation,r.deferred_id) ||
           !c3_iso_shadow_timer_plan(&next,nc,nf,delay,&r.timer))return false;
        if(r.timer.has_head && r.timer.head_timing==C3_ISO_PREPARE_LATE) {
            r.action=C3_ISO_STEP_DOUBLE_LATE;r.deferred_id=0;
            assert(c3_iso_shadow_timer_plan(c,nc,nf,delay,&r.timer));*out=r;return true;
        }
        r.cancellation_needed=true;
    }
    if(!r.timer.has_head)r.action=C3_ISO_STEP_IDLE;
    else if(r.timer.head_timing==C3_ISO_PREPARE_WAIT)r.action=C3_ISO_STEP_WAIT;
    else {
        if(!c3_iso_shadow_prepare_take(&next,nc,nf,delay,&r.start))return false;
        r.action=C3_ISO_STEP_START;
    }
    assert(c3_iso_shadow_timer_plan(&next,nc,nf,delay,&r.timer));
    *c=next;*out=r;return true;
}
static void differential(void)
{
    uint32_t random=0x531101;
    for(unsigned k=0;k<40000;++k) {
        random=random*1664525u+1013904223u;
        uint64_t base=(k&1)?C3_ISO_SCHED_WRAP-9000u:10000u;
        c3_iso_shadow_calendar_t a,b,before;
        seed(&a,random%8,base);
        a.cancel_count=(uint8_t)((random>>4)%9);
        for(unsigned i=0;i<a.cancel_count;++i)a.canceled[i]=node(100+i,50000+2200*i);
        a.last_id=200;
        a.revision=k%11==0?UINT32_MAX:(k%7==0?UINT32_MAX-1:1);
        if(k%17==0){a.dispatch_open=true;a.dispatch_remaining=a.cancel_count;}
        if(k%19==0) {
            a.active=node(201,30000);a.last_id=201;
            a.event_live=a.arbiter_owned=a.programmer_owned=true;
        }
        uint64_t now=(base+C3_ISO_SCHED_WRAP-5000u+(random>>8)%24000u)%C3_ISO_SCHED_WRAP;
        uint32_t nc=(uint32_t)(now/625),nf=(uint32_t)(now%625);uint8_t delay=(uint8_t)((random>>20)%8);
        if(k%23==0)nf=625;
        b=before=a;
        c3_iso_shadow_step_result_t x={0},y={0},saved={0};
        bool ok=c3_iso_shadow_step(&a,nc,nf,delay,&x);
        assert(ok==reference(&b,nc,nf,delay,&y));
        if(!ok) {
            assert(!memcmp(&a,&before,sizeof a) && !memcmp(&b,&before,sizeof b));
            assert(!memcmp(&x,&saved,sizeof x) && !memcmp(&y,&saved,sizeof y));continue;
        }
        assert(a.count==b.count && a.cancel_count==b.cancel_count && a.revision==b.revision);
        assert(a.event_live==b.event_live && a.arbiter_owned==b.arbiter_owned &&
            a.programmer_owned==b.programmer_owned && a.start_callback_pending==b.start_callback_pending);
        assert(!memcmp(a.pending,b.pending,a.count*sizeof a.pending[0]));
        assert(!memcmp(a.canceled,b.canceled,a.cancel_count*sizeof a.canceled[0]));
        if(a.event_live)assert(!memcmp(&a.active,&b.active,sizeof a.active));
        assert(x.action==y.action && x.deferred_id==y.deferred_id && x.cancellation_needed==y.cancellation_needed);
        assert(x.timer.generation==y.timer.generation && x.timer.revision==y.timer.revision &&
            x.timer.has_head==y.timer.has_head && x.timer.head_id==y.timer.head_id &&
            x.timer.head_timing==y.timer.head_timing && x.timer.target.coarse==y.timer.target.coarse &&
            x.timer.target.fine==y.timer.target.fine);
        if(x.action==C3_ISO_STEP_START)assert(!memcmp(&x.start,&y.start,sizeof x.start));
    }
    puts("compact dispatch: PASS (40000 differential transactions)");
}
static void timer_revalidation(void)
{
    c3_iso_shadow_calendar_t c,before;
    c3_iso_shadow_timer_plan_t p,bad;
    seed(&c,1,10000);
    assert(c3_iso_shadow_timer_plan(&c,0,0,2,&p));
    before=c;
    assert(c3_iso_shadow_timer_validate(&c,&p,0,0,2));
    assert(!memcmp(&c,&before,sizeof c));
    /* A once-valid timer must not be armed after preparation becomes due. */
    assert(!c3_iso_shadow_timer_validate(&c,&p,14,0,2));
    assert(!c3_iso_shadow_timer_validate(&c,&p,16,0,2));
    bad=p;bad.generation++;assert(!c3_iso_shadow_timer_validate(&c,&bad,0,0,2));
    bad=p;bad.revision++;assert(!c3_iso_shadow_timer_validate(&c,&bad,0,0,2));
    bad=p;bad.head_id++;assert(!c3_iso_shadow_timer_validate(&c,&bad,0,0,2));
    bad=p;bad.target.fine++;assert(!c3_iso_shadow_timer_validate(&c,&bad,0,0,2));
    assert(c3_iso_shadow_calendar_cancel(&c,c.generation,1));
    assert(!c3_iso_shadow_timer_validate(&c,&p,0,0,2));
    assert(c3_iso_shadow_timer_plan(&c,0,0,2,&p));
    assert(c3_iso_shadow_timer_validate(&c,&p,0,0,2)); /* deferred SW work remains independent */
    assert(c.cancel_count==1);
    seed(&c,0,0);
    assert(c3_iso_shadow_timer_plan(&c,0,0,2,&p));
    assert(c3_iso_shadow_timer_validate(&c,&p,0,0,2));
    c.uncertain=true;assert(!c3_iso_shadow_timer_validate(&c,&p,0,0,2));
    puts("timer plan revalidation: PASS");
}
int main(void){boundaries();repeated();differential();timer_revalidation();return 0;}
