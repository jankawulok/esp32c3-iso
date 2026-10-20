#include "c3_acl_bis_single.h"
#include "c3_activity_guard.h"
#include "c3_acl_timing.h"
#include "c3_backing_observation.h"
#include "c3_rx_backing_plan.h"
#include "c3_rx_deadline.h"
#include "c3_start_values.h"
#include "c3_bt_probe.h"
#include "c3_bis_clock.h"
#include "c3_acl_bis_gap.h"
#include "c3_et_identity.h"
#include "c3_queue_retirement.h"
extern uint16_t lld_exp_sync_pos_tab[];
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <string.h>
#include <inttypes.h>
extern uint8_t sch_arb_env[],sch_prog_env[],*p_lld_env;
#define Q8(n) (*(volatile uint8_t *)(sch_prog_env+(n)))
extern uintptr_t *r_plf_funcs_p;
extern uintptr_t __real_r_sch_prog_push(uintptr_t);
extern uintptr_t __real_r_lld_rxdesc_check_hack(uintptr_t);
#define TOKEN 0x531001u
#define ACTIVITY 2u
#define BUDGET_US 1000u
static DRAM_ATTR _Alignas(4) uint8_t object[132];
static DRAM_ATTR _Alignas(4) uint32_t program[8];
static DRAM_ATTR portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR atomic_bool published,eof,retired,fault,used;
static DRAM_ATTR uintptr_t rx_base,et_base;
static DRAM_ATTR uint32_t anchor_c,anchor_f,removal,packets,good,deadline_calls,deadline_writes;
static DRAM_ATTR uint16_t packet_words[10];
static DRAM_ATTR uint8_t payload[200];
static DRAM_ATTR unsigned copied;
static DRAM_ATTR uint8_t queue_slot,queue_count,queue_producer;
static DRAM_ATTR gptimer_handle_t timer;
/* Last observations only, not a complete event history or ownership receipt. */
static DRAM_ATTR volatile uint32_t deadline_observed[3],frame_observed[4];
typedef struct { unsigned opportunities,received,accepted,rejected; } progress_record_t;
static DRAM_ATTR progress_record_t progress_ring[8];
static DRAM_ATTR atomic_uint progress_head,progress_tail,progress_dropped;
static void progress_publish(unsigned opportunities,unsigned received,unsigned accepted,unsigned rejected)
{
    unsigned head=atomic_load_explicit(&progress_head,memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&progress_tail,memory_order_acquire);
    if(head-tail>=8u){atomic_fetch_add(&progress_dropped,1u);return;}
    progress_ring[head&7u]=(progress_record_t){opportunities,received,accepted,rejected};
    atomic_store_explicit(&progress_head,head+1u,memory_order_release);
}
void c3_acl_bis_progress_drain(void)
{
    unsigned tail=atomic_load_explicit(&progress_tail,memory_order_relaxed);
    if(tail==atomic_load_explicit(&progress_head,memory_order_acquire))return;
    progress_record_t p=progress_ring[tail&7u];
    atomic_store_explicit(&progress_tail,tail+1u,memory_order_release);
    ESP_LOGI("c3_acl_bis_single","stream progress opportunities=%u received=%u missing=%u clock=%u/%u progress_dropped=%u",
        p.opportunities,p.received,p.opportunities-p.received,p.accepted,p.rejected,atomic_load(&progress_dropped));
}
static uint16_t saved[45],expected[45];
static uintptr_t backing;
static inline void IRAM_ATTR time_read(uint32_t *coarse,uint32_t *fine)
{
    register uint32_t a0 __asm__("a0"),a1 __asm__("a1");
    __asm__ volatile("call r_rwip_time_get":"=r"(a0),"=r"(a1)::
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    *coarse=a0;*fine=a1;
}
static inline uint32_t IRAM_ATTR load32(const uint8_t *p,unsigned n)
{ return *(volatile const uint32_t *)(p+n); }
/* Actual EOF-handler return is not a queue-retirement receipt. */
extern uintptr_t __wrap_r_lld_con_frm_cbk(uintptr_t,uintptr_t,uintptr_t);
static DRAM_ATTR struct { uint32_t env,c,f,duration,prepared,program_hus;unsigned slot;bool valid,program_valid; } acl_budget;
static DRAM_ATTR uint16_t observed_handle;
static DRAM_ATTR uint32_t budget_count,budget_unmatched,budget_status1,budget_duration_min,budget_duration_max;
static DRAM_ATTR uint32_t budget_changed,budget_anchor_bad,budget_program_count,budget_program_min,budget_program_max,budget_program_unavailable;
static DRAM_ATTR int32_t budget_program_slack_min,budget_program_slack_max;
static DRAM_ATTR int32_t budget_span_min,budget_span_max,budget_slack_min,budget_slack_max;
static DRAM_ATTR uint32_t budget_eof_sequence,budget_eof_c,budget_eof_f;
static DRAM_ATTR struct {
    c3_queue_retirement_t queue;
    uint32_t anchor,sequence;
    bool valid;
} acl_retirement;
static DRAM_ATTR uint32_t acl_retirement_ok,acl_retirement_bad,acl_retirement_no_eof;
static DRAM_ATTR uint32_t acl_retirement_delay_min,acl_retirement_delay_max;
/* Published only by a qualified queue transition; invalidated at next start.
 * Task readers copy under mux. This is observation, never admission permission. */
static DRAM_ATTR struct {uint32_t anchor,anchor_f,c,f,env,next_c,next_f;uint16_t event;bool valid;} acl_completed;
void IRAM_ATTR c3_acl_bis_budget_start(uintptr_t env)
{
    if(!atomic_load(&used))return;
    acl_completed.valid=false;
    acl_budget.valid=false;acl_budget.program_valid=false;
    if((env&3u) || env<0x3fc80000u || env>0x3fce0000u-126u)return;
    acl_budget.env=env;acl_budget.c=*(volatile uint32_t *)(env+4u);
    acl_budget.f=*(volatile uint32_t *)(env+8u);acl_budget.duration=*(volatile uint32_t *)(env+16u);
    acl_budget.prepared=acl_budget.duration;acl_budget.slot=Q8(257);
    acl_budget.valid=acl_budget.f<625u && acl_budget.duration<=INT32_MAX;
}
void IRAM_ATTR c3_acl_bis_budget_prepared(uintptr_t env)
{
    if(!atomic_load(&used) || !acl_budget.valid || acl_budget.env!=env)return;
    acl_budget.prepared=*(volatile uint32_t *)(env+16u);
    if(acl_budget.prepared!=acl_budget.duration)++budget_changed;
    unsigned slot=acl_budget.slot;
    if(slot>=16u || Q8(257)!=((slot+1u)&15u) || !Q8(16u*slot+12u) ||
       load32(sch_prog_env+16u*slot,0)!=acl_budget.c ||
       load32(sch_prog_env+16u*slot,8)!=observed_handle ||
       load32(sch_prog_env+16u*slot,4)!=(uintptr_t)__wrap_r_lld_con_frm_cbk ||
       et_base<0x3fc80000u || et_base>0x3fce0000u-256u) {++budget_program_unavailable;return;}
    volatile const uint16_t *hardware=(volatile const uint16_t *)(et_base+16u*slot);
    uint32_t programmed_c=hardware[1]|((uint32_t)(hardware[2]&0xfffu)<<16);
    uint32_t programmed_f=hardware[3];
    if(programmed_c!=acl_budget.c || programmed_f>624u || 624u-programmed_f!=acl_budget.f) {
        ++budget_anchor_bad;acl_budget.valid=false;return;
    }
    uint16_t raw=hardware[5];
    if(raw&0x8000u){++budget_program_unavailable;return;}
    acl_budget.program_hus=(uint32_t)raw*2u;acl_budget.program_valid=true;
}
void IRAM_ATTR c3_acl_bis_budget_frame(uintptr_t coarse,uintptr_t token,uintptr_t status)
{
    if(!atomic_load(&used) || status>1u)return;
    if(!acl_budget.valid || token!=observed_handle || coarse!=acl_budget.c) {++budget_unmatched;return;}
    acl_budget.valid=false;
    if(status==1u)++budget_status1;
    uint32_t c,f;time_read(&c,&f);
    uint32_t dc=(c-acl_budget.c)&0x0fffffffu;
    if(dc>1024u || f>=625u){++budget_unmatched;return;}
    int32_t span=(int32_t)(dc*625u)+(int32_t)f-(int32_t)acl_budget.f;
    if(span<0){++budget_unmatched;return;}
    int32_t slack=(int32_t)acl_budget.duration-span;
    if(!budget_count || acl_budget.duration<budget_duration_min)budget_duration_min=acl_budget.duration;
    if(!budget_count || acl_budget.duration>budget_duration_max)budget_duration_max=acl_budget.duration;
    if(!budget_count || span<budget_span_min)budget_span_min=span;
    if(!budget_count || span>budget_span_max)budget_span_max=span;
    if(!budget_count || slack<budget_slack_min)budget_slack_min=slack;
    if(!budget_count || slack>budget_slack_max)budget_slack_max=slack;
    if(acl_budget.program_valid) {
        uint32_t duration=acl_budget.program_hus;int32_t slack=(int32_t)duration-span;
        if(!budget_program_count || duration<budget_program_min)budget_program_min=duration;
        if(!budget_program_count || duration>budget_program_max)budget_program_max=duration;
        if(!budget_program_count || slack<budget_program_slack_min)budget_program_slack_min=slack;
        if(!budget_program_count || slack>budget_program_slack_max)budget_program_slack_max=slack;
        ++budget_program_count;
    }
    ++budget_count;
    budget_eof_c=c;budget_eof_f=f;++budget_eof_sequence;
}
static void IRAM_ATTR acl_retirement_before(void)
{
    acl_retirement.valid=false;
    if(!atomic_load(&used) || !acl_budget.valid || !acl_budget.program_valid)return;
    unsigned slot=Q8(256);
    if(slot>=16u || slot!=acl_budget.slot ||
       load32(sch_prog_env+16u*slot,0)!=acl_budget.c ||
       load32(sch_prog_env+16u*slot,4)!=(uintptr_t)__wrap_r_lld_con_frm_cbk ||
       load32(sch_prog_env+16u*slot,8)!=observed_handle)return;
    acl_retirement.queue=(c3_queue_retirement_t){slot,Q8(257),Q8(258),Q8(16u*slot+12u)};
    acl_retirement.anchor=acl_budget.c;
    acl_retirement.sequence=budget_eof_sequence;acl_retirement.valid=true;
}
static void IRAM_ATTR acl_retirement_after(void)
{
    if(!acl_retirement.valid)return;
    acl_retirement.valid=false;
    if(budget_eof_sequence!=acl_retirement.sequence+1u ||
       acl_budget.c!=acl_retirement.anchor){++acl_retirement_no_eof;return;}
    unsigned slot=acl_retirement.queue.consumer;
    c3_queue_retirement_t after={Q8(256),Q8(257),Q8(258),Q8(16u*slot+12u)};
    if(!c3_queue_retirement_matches(acl_retirement.queue,after)){
        ++acl_retirement_bad;return;
    }
    uint32_t c,f;time_read(&c,&f);
    uint32_t dc=(c-budget_eof_c)&0x0fffffffu;
    if(dc>1024u || f>=625u){++acl_retirement_bad;return;}
    int32_t delay=(int32_t)(dc*625u)+(int32_t)f-(int32_t)budget_eof_f;
    if(delay<0){++acl_retirement_bad;return;}
    if(!acl_retirement_ok || (uint32_t)delay<acl_retirement_delay_min)acl_retirement_delay_min=delay;
    if(!acl_retirement_ok || (uint32_t)delay>acl_retirement_delay_max)acl_retirement_delay_max=delay;
    ++acl_retirement_ok;
    acl_completed.anchor=acl_retirement.anchor;acl_completed.anchor_f=acl_budget.f;acl_completed.c=c;
    acl_completed.f=f;acl_completed.env=acl_budget.env;
    acl_completed.next_c=*(volatile const uint32_t *)(acl_budget.env+4u);
    acl_completed.next_f=*(volatile const uint32_t *)(acl_budget.env+8u);
    acl_completed.event=*(volatile const uint16_t *)(acl_budget.env+124u);
    acl_completed.valid=true;
}
/* Rolling recent history. Masking serializes producers and task stop on C3.
 * Freeze on observed ownership disagreement; this grants no radio permission. */
#define TRANSITION_DEPTH 64u
static DRAM_ATTR struct { uint32_t kind,c,f,active,queue,callback,token,arg0,arg1,flags,et_head,et_next,et_masks,identity; }
    transitions[TRANSITION_DEPTH];
static DRAM_ATTR unsigned transition_count,identity_matches,identity_checks,identity_reasons[9];
static DRAM_ATTR bool transition_stopped,transition_disagreement;
void IRAM_ATTR c3_acl_bis_transition(unsigned kind,uintptr_t arg0,uintptr_t arg1)
{
    UBaseType_t level=portSET_INTERRUPT_MASK_FROM_ISR();
    if(atomic_load(&used) && !transition_stopped) {
        unsigned n=transition_count%TRANSITION_DEPTH,q=Q8(256),count=Q8(258);
        transitions[n].kind=kind;
        time_read(&transitions[n].c,&transitions[n].f);
        transitions[n].active=load32(sch_arb_env,8);
        transitions[n].queue=q|((uint32_t)Q8(257)<<8)|((uint32_t)count<<16);
        transitions[n].callback=q<16u?load32(sch_prog_env+16u*q,4):0;
        transitions[n].token=q<16u?load32(sch_prog_env+16u*q,8):0;
        bool valid=q<16u && count>0u && count<=16u && Q8(16u*q+12u);
        bool published_now=atomic_load(&published),eof_now=atomic_load(&eof);
        transitions[n].flags=(valid?1u:0u)|(published_now?2u:0u)|(eof_now?4u:0u);
        transitions[n].arg0=arg0;transitions[n].arg1=arg1;
        transitions[n].et_head=transitions[n].et_next=UINT32_MAX;
        transitions[n].et_masks=0;
        transitions[n].identity=C3_ET_UNAVAILABLE;
        uintptr_t base=et_base;
        if(base>=0x3fc80000u && base<=0x3fce0000u-256u) {
            uint32_t masks=0,first_head=UINT32_MAX;
            if(q<16u)first_head=*(volatile uint16_t *)(base+16u*q)|
                ((uint32_t)*(volatile uint16_t *)(base+16u*q+8u)<<16);
            for(unsigned j=0;j<16u;++j) {
                unsigned state=(*(volatile uint16_t *)(base+16u*j)>>3)&7u;
                if(state==2u)masks|=1u<<j;
                if(state==1u)masks|=1u<<(j+16u);
            }
            transitions[n].et_masks=masks;
            if(q<16u) {
                unsigned next=(q+1u)&15u;
                transitions[n].et_head=*(volatile uint16_t *)(base+16u*q)|
                    ((uint32_t)*(volatile uint16_t *)(base+16u*q+8u)<<16);
                transitions[n].et_next=*(volatile uint16_t *)(base+16u*next)|
                    ((uint32_t)*(volatile uint16_t *)(base+16u*next+8u)<<16);
                transitions[n].flags|=8u;
                uint32_t second_mask=0;
                for(unsigned j=0;j<16u;++j)
                    if(((*(volatile uint16_t *)(base+16u*j)>>3)&7u)==2u)second_mask|=1u<<j;
                c3_et_identity_t identity={
                    .callback=transitions[n].callback,.token=transitions[n].token,
                    .head=transitions[n].et_head,.raw2_mask=masks&0xffffu,
                    .consumer=q,.count=count,.available=true,
                    .stable=first_head==transitions[n].et_head && second_mask==(masks&0xffffu),
                    .valid=valid,.published=published_now,.eof=eof_now};
                uint32_t errors=c3_et_identity_errors(&identity,program[0],TOKEN,
                    (1024u+90u*ACTIVITY)/2u);
                transitions[n].identity=errors;
                if(valid && published_now && !eof_now && identity.callback==program[0] && identity.token==TOKEN) {
                    ++identity_checks;if(!errors)++identity_matches;
                    for(unsigned bit=0;bit<9u;++bit)if(errors&(1u<<bit))++identity_reasons[bit];
                }
            }
        }
        ++transition_count;
        if(valid && published_now && !eof_now &&
           transitions[n].callback==program[0] && transitions[n].token==TOKEN &&
           transitions[n].active!=(uintptr_t)object) {
            transition_disagreement=true;transition_stopped=true;
        }
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(level);
}
void c3_acl_bis_transition_drain(void)
{
    /* Stop producers before reading: failure can retain used/controller state. */
    UBaseType_t level=portSET_INTERRUPT_MASK_FROM_ISR();
    transition_stopped=true;
    unsigned end=transition_count,begin=end>TRANSITION_DEPTH?end-TRANSITION_DEPTH:0u;
    portCLEAR_INTERRUPT_MASK_FROM_ISR(level);
    ESP_LOGI("c3_acl_order","total=%u retained=%u disagreement=%u",end,end-begin,transition_disagreement);
    ESP_LOGI("c3_acl_identity","checks=%u matches=%u reasons unavailable/changed/queue/lifetime/callback/token/ref/state/multiple=%u/%u/%u/%u/%u/%u/%u/%u/%u",
        identity_checks,identity_matches,identity_reasons[0],identity_reasons[1],identity_reasons[2],identity_reasons[3],identity_reasons[4],identity_reasons[5],identity_reasons[6],identity_reasons[7],identity_reasons[8]);
    for(unsigned n=begin;n<end;++n) {
        unsigned i=n%TRANSITION_DEPTH;
        ESP_LOGI("c3_acl_order","n=%u kind=%" PRIu32 " time=%" PRIu32 ",%" PRIu32
            " active=%08" PRIx32 " queue=%06" PRIx32 " callback=%08" PRIx32
            " token=%08" PRIx32 " args=%08" PRIx32 "/%08" PRIx32 " flags=%02" PRIx32,
            n,transitions[i].kind,transitions[i].c,transitions[i].f,
            transitions[i].active,transitions[i].queue,transitions[i].callback,
            transitions[i].token,transitions[i].arg0,transitions[i].arg1,transitions[i].flags);
        ESP_LOGI("c3_acl_et","n=%u head=%08" PRIx32 " next=%08" PRIx32 " raw2/raw1_masks=%08" PRIx32 " identity_errors=%03" PRIx32,
            n,transitions[i].et_head,transitions[i].et_next,transitions[i].et_masks,transitions[i].identity);
    }
}
static bool IRAM_ATTR queue_owned(void)
{
    unsigned i=Q8(256),n=Q8(258);
    if(!atomic_load(&published) || i>=16u || !n || n>16u)return false;
    const volatile uint8_t *p=sch_prog_env+16u*i;
    return p[12] && load32((const uint8_t *)p,4)==program[0] && load32((const uint8_t *)p,8)==TOKEN;
}
/* Global stop still requires arbiter identity as well as queue identity.
 * Completion is dispatched by the native queue head; see end handler evidence. */
static bool IRAM_ATTR head_owned(void)
{ return queue_owned() && load32(sch_arb_env,8)==(uintptr_t)object; }
static uintptr_t IRAM_ATTR call1(uintptr_t fn,uintptr_t arg)
{
    register uintptr_t a0 __asm__("a0")=arg;
    __asm__ volatile("jalr ra,%1,0":"+r"(a0):"r"(fn):
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    return a0;
}
static uint32_t IRAM_ATTR remove_active(void)
{
    register uintptr_t a0 __asm__("a0")=(uintptr_t)object;
    register uintptr_t a1 __asm__("a1")=1u;
    __asm__ volatile("call r_sch_arb_remove":"+r"(a0),"+r"(a1)::
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    return a0;
}
static void IRAM_ATTR drain_rx(void)
{
    for(unsigned n=0;n<10u;++n) {
        if(!__real_r_lld_rxdesc_check_hack(ACTIVITY))return;
        uint8_t cursor=*(volatile uint8_t *)((uintptr_t)p_lld_env+216u);
        if(cursor>=10u){atomic_store(&fault,true);return;}
        volatile uint16_t *d=(volatile uint16_t *)(rx_base+20u*cursor);
        if((d[6]>>11)!=ACTIVITY){atomic_store(&fault,true);return;}
        ++packets;
        unsigned len=d[2]>>8;
        if(!(d[1]&15u) && len && len<=sizeof payload && !copied) {
            uintptr_t p=call1(r_plf_funcs_p[47],d[9]);
            if(p>=0x3fc80000u && p<=0x3fce0000u-len) {
                for(unsigned i=0;i<10u;++i)packet_words[i]=d[i];
                for(unsigned i=0;i<len;++i)payload[i]=((volatile uint8_t *)p)[i];
                copied=len;++good;
            }
        }
        /* Same native free boundary as the existing owned drain. No foreign
         * activity is consumed; checker activity tag was independently tested. */
        __asm__ volatile("call __real_r_lld_rxdesc_free":::
            "ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    }
    atomic_store(&fault,true);
}
static void IRAM_ATTR frame(uintptr_t coarse,uintptr_t token,uintptr_t status)
{
    (void)coarse;
    c3_acl_bis_transition(6u,token,status);
    portENTER_CRITICAL_SAFE(&mux);
    frame_observed[0]=status;frame_observed[1]=token;
    uint32_t fc,ff;time_read(&fc,&ff);frame_observed[2]=fc;frame_observed[3]=ff;
    if(token!=TOKEN || !queue_owned()){atomic_store(&fault,true);goto out;}
    if(status==2u){drain_rx();goto out;}
    if(status>1u){atomic_store(&fault,true);goto out;}
    drain_rx();
    removal=remove_active();
    if(removal || load32(sch_arb_env,8)==(uintptr_t)object)atomic_store(&fault,true);
    atomic_store_explicit(&eof,true,memory_order_release);
out:
    portEXIT_CRITICAL_SAFE(&mux);
}
static bool IRAM_ATTR deadline(gptimer_handle_t t,const gptimer_alarm_event_data_t *d,void *arg)
{
    (void)t;(void)d;(void)arg;
    portENTER_CRITICAL_SAFE(&mux);
    ++deadline_calls;
    c3_acl_bis_transition(7u,anchor_c,anchor_f);
    uint32_t dc,df;time_read(&dc,&df);deadline_observed[0]=dc;deadline_observed[1]=df;
    unsigned qi=Q8(256),qn=Q8(258);
    bool qo=atomic_load(&published) && qi<16u && qn>0u && qn<=16u &&
        Q8(16u*qi+12u) && load32(sch_prog_env+16u*qi,4)==program[0] &&
        load32(sch_prog_env+16u*qi,8)==TOKEN;
    deadline_observed[2]=(qo?1u:0u)|(load32(sch_arb_env,8)==(uintptr_t)object?2u:0u)|
        (atomic_load(&eof)?4u:0u)|(atomic_load(&published)?8u:0u);
    if(!atomic_load(&eof) && head_owned()) {
        volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
        uint32_t before=*mode;
        if(!(before&0x04000000u)){*mode=before|0x04000000u;++deadline_writes;}
    } else if(!atomic_load(&eof)) atomic_store(&fault,true);
    /* A completed event may beat its alarm; never request a foreign end. */
    portEXIT_CRITICAL_SAFE(&mux);return false;
}
static void IRAM_ATTR start(void *arg)
{
    if(arg!=object || load32(sch_arb_env,8)!=(uintptr_t)object){atomic_store(&fault,true);return;}
    uint8_t slot=Q8(257);
    if(slot>=16u){atomic_store(&fault,true);return;}
    c3_acl_bis_transition(5u,anchor_c,anchor_f);
    (void)__real_r_sch_prog_push((uintptr_t)program);
    const volatile uint8_t *p=sch_prog_env+16u*slot;
    if(!p[12] || load32((const uint8_t *)p,4)!=program[0] || load32((const uint8_t *)p,8)!=TOKEN){atomic_store(&fault,true);return;}
    atomic_store_explicit(&published,true,memory_order_release);
    uint32_t c,f,delay;uint64_t count;
    time_read(&c,&f);
    if(!c3_rx_deadline_delay_us(c,f,anchor_c,anchor_f,BUDGET_US,&delay) ||
       gptimer_get_raw_count(timer,&count)!=ESP_OK){atomic_store(&fault,true);return;}
    gptimer_alarm_config_t alarm={.alarm_count=count+delay};
    if(gptimer_set_alarm_action(timer,&alarm)!=ESP_OK)atomic_store(&fault,true);
}
static void IRAM_ATTR canceled(void *arg)
{ (void)arg;atomic_store(&fault,true); }
unsigned IRAM_ATTR c3_acl_bis_single_end_before(void)
{
    acl_retirement_before();
    c3_acl_bis_transition(8u,0,0);
    if(!queue_owned())return 0u;
    queue_slot=Q8(256);queue_count=Q8(258);queue_producer=Q8(257);
    return 1u;
}
void IRAM_ATTR c3_acl_bis_single_end_after(unsigned ticket)
{
    acl_retirement_after();
    c3_acl_bis_transition(9u,ticket,0);
    if(!ticket)return;
    bool ok=atomic_load(&eof) && !removal && !atomic_load(&fault) &&
        !Q8(16u*queue_slot+12u) && Q8(257)==queue_producer &&
        Q8(258)==queue_count-1u && load32(sch_arb_env,8)!=(uintptr_t)object &&
        !(*(volatile uint32_t *)0x60031000u&0x04000000u);
    if(ok)atomic_store_explicit(&retired,true,memory_order_release);
    else atomic_store(&fault,true);
}
bool c3_acl_bis_single_retired(void)
{ return atomic_load_explicit(&retired,memory_order_acquire) && !atomic_load(&fault); }
static int64_t difference(uint64_t a,uint64_t b)
{
    uint64_t d=(a+C3_BT_CLOCK_WRAP_HUS-b)%C3_BT_CLOCK_WRAP_HUS;
    return d>C3_BT_CLOCK_WRAP_HUS/2u?(int64_t)d-(int64_t)C3_BT_CLOCK_WRAP_HUS:(int64_t)d;
}
static bool run(uint16_t handle,const c3_biginfo_t *info,const c3_bis_plan_t *cached,
    unsigned seconds,c3_acl_bis_sink_t sink,void *context)
{
    const bool streaming=seconds!=0u;
    if(!info || !cached || (streaming && (!sink || seconds>120u ||
       info->iso_interval!=8u || info->max_sdu<100u)) || atomic_exchange(&used,true) ||
       !c3_activity_guard_acquire_acl_constructor(handle))return false;
    observed_handle=handle;
    int64_t until=esp_timer_get_time()+(int64_t)seconds*1000000;
    unsigned iterations=0,received=0;bool consumer_ok=true;
    c3_bis_clock_t clock={0};
    unsigned sub_received[3]={0},sub_missing[3]={0},channel_missing[37]={0};
    unsigned unscheduled=0,max_gap=0,polls=0,reason_counts[4]={0},all_rejected=0;
    uint32_t acl_duration_min=UINT32_MAX,acl_duration_max=0;uint16_t last_counter=0;uint64_t last_payload=0;bool have_counter=false;
    unsigned remaining_selected=0;bool alternative_event=false;
    unsigned shadow_checks=0,shadow_rejected_polls=0,shadow_candidate_events=0;
    unsigned shadow_leading=0,shadow_lead_ok=0,shadow_receipt=0,shadow_identity=0,shadow_aligned=0;
    unsigned shadow_next_match=0,shadow_next_bad=0,shadow_newer=0,shadow_displaced=0;
    unsigned native_shadow_checks=0,native_shadow_polls=0,native_shadow_events=0,native_shadow_event_match=0;
    uint64_t native_shadow_last=0;bool native_shadow_have=false;
    int32_t shadow_displacement_min=0,shadow_displacement_max=0;
    typedef struct {int32_t scheduled,next,age,residual;uint32_t anchor;uint16_t event;} anchor_history_sample_t;
    anchor_history_sample_t shadow_samples[6];
    unsigned shadow_sample_count=0;uint32_t shadow_sample_anchor=0;bool shadow_sample_valid=false;
    uint64_t shadow_last_payload=0;bool shadow_have_payload=false;
#if C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE
    bool planning_paused=false;int32_t pause_first_lead=0,pause_last_lead=0;
#endif
again:
    /* Rearm only after the preceding call proved retirement, quiesced its
     * timer alarm and restored our stores. Streaming retains its outer lease
     * and enabled timer; a single-shot call releases both. Failure keeps used. */
    atomic_store(&published,false);atomic_store(&eof,false);
    atomic_store(&retired,false);atomic_store(&fault,false);
    memset(object,0,sizeof object);memset(program,0,sizeof program);
    removal=packets=good=deadline_calls=deadline_writes=0;copied=0;
    static const uint8_t ids[7]={2,3,8,4,5,6,7};
    c3_backing_observation_t observation;
    if(!c3_coex_backing_observe(handle,ids,7u,&observation))return false;
    backing=observation.targets[0].address;
    volatile uint16_t *record=(volatile uint16_t *)backing;
    if(record[14])return false; /* Preserve native TX-shaped/unknown field. */
    for(unsigned i=0;i<45u;++i)saved[i]=expected[i]=record[i];
    c3_bis_plan_t plan;bool selected=false;unsigned selected_sub=0;
    for(unsigned retry=0;retry<200u && !selected;++retry) {
        c3_acl_timing_snapshot_t acl;struct ble_gap_conn_desc desc;
        if(!c3_coex_acl_timing_capture(handle,&acl) || ble_gap_conn_find(handle,&desc))return false;
        uint64_t now=(uint64_t)acl.captured_coarse*625u+acl.captured_fine;
        plan=*cached;
        if(streaming) {
            int32_t correction=(int32_t)clock.correction_hus;
            plan.anchor_hus=(plan.anchor_hus+C3_BT_CLOCK_WRAP_HUS+correction)%C3_BT_CLOCK_WRAP_HUS;
        }
        c3_bis_plan_t first_only=plan;
        if(!c3_bis_plan_advance(&first_only,info,now,streaming?5000u:11000u) ||
           !c3_bis_plan_advance_remaining(&plan,info,now,streaming?5000u:11000u,have_counter,last_payload))return false;
        uint64_t first_distance=(first_only.payload_count+(UINT64_C(1)<<39)-plan.payload_count)&((UINT64_C(1)<<39)-1u);
        alternative_event=first_distance>0 && first_distance<(UINT64_C(1)<<38);
        uint64_t acl_anchor=(uint64_t)acl.scheduled_coarse*625u+acl.scheduled_fine;
        uint32_t interval=(uint32_t)desc.conn_itvl*2500u;
        ++polls;if(acl.duration_hus<acl_duration_min)acl_duration_min=acl.duration_hus;
        if(acl.duration_hus>acl_duration_max)acl_duration_max=acl.duration_hus;
#if C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE
        if(streaming && !planning_paused && first_only.count>1u) {
            unsigned last=first_only.count-1u;
            uint64_t target=(first_only.start_hus[last]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS;
            if(c3_acl_bis_gap_fits(difference(target,acl_anchor),acl.duration_hus,interval)) {
                planning_paused=true;
                for(unsigned wait=0;wait<20u;++wait) {
                    uint32_t c,f;time_read(&c,&f);
                    if(difference(first_only.anchor_hus,(uint64_t)c*625u+f)<=2600)break;
                    vTaskDelay(pdMS_TO_TICKS(1));
                }
                uint32_t c,f;time_read(&c,&f);
                pause_first_lead=(int32_t)difference(first_only.anchor_hus,(uint64_t)c*625u+f);
                pause_last_lead=(int32_t)difference(first_only.start_hus[last],(uint64_t)c*625u+f);
                continue;
            }
        }
#endif
        uint32_t done_anchor,done_anchor_f,done_c,done_f,done_env,done_next_c,done_next_f;
        uint16_t done_event;bool done_valid;
        portENTER_CRITICAL(&mux);
        done_valid=acl_completed.valid;done_anchor=acl_completed.anchor;
        done_anchor_f=acl_completed.anchor_f;
        done_c=acl_completed.c;done_f=acl_completed.f;done_env=acl_completed.env;
        done_next_c=acl_completed.next_c;done_next_f=acl_completed.next_f;done_event=acl_completed.event;
        portEXIT_CRITICAL(&mux);
        /* Observe every planning poll, including phases with no leading
         * conflict. This is independent of candidate selection counters. */
        if(done_valid && done_env==acl.identity.link_env) {
            uint64_t done_base=(uint64_t)done_anchor*625u+done_anchor_f;
            int64_t scheduled=difference(acl_anchor,done_base);
            if(scheduled!=0 && scheduled!=(int64_t)interval &&
               scheduled>=-(int64_t)interval && scheduled<=2*(int64_t)interval) {
                int32_t residual=(int32_t)(scheduled-(int64_t)interval);
                if(!shadow_displaced || residual<shadow_displacement_min)shadow_displacement_min=residual;
                if(!shadow_displaced || residual>shadow_displacement_max)shadow_displacement_max=residual;
                ++shadow_displaced;
                int64_t age=difference(now,(uint64_t)done_c*625u+done_f);
                if(age<0)++shadow_newer;
                if(done_next_c<=0x0fffffffu && done_next_f<625u) {
                    uint64_t native_next=(uint64_t)done_next_c*625u+done_next_f;
                    if(native_next==acl_anchor)++shadow_next_match;
                    int64_t next_delta=difference(native_next,done_base);
                    if(shadow_sample_count<6u && age>=INT32_MIN && age<=INT32_MAX &&
                       next_delta>=INT32_MIN && next_delta<=INT32_MAX &&
                       (!shadow_sample_valid || shadow_sample_anchor!=done_anchor)) {
                        shadow_samples[shadow_sample_count++]=(anchor_history_sample_t){
                            (int32_t)scheduled,(int32_t)next_delta,
                            (int32_t)age,residual,done_anchor,done_event};
                        shadow_sample_anchor=done_anchor;shadow_sample_valid=true;
                    }
                } else ++shadow_next_bad;
            }
        }
        bool shadow_poll=false,native_shadow_poll=false;
        for(unsigned sub=0;sub<plan.count;++sub) {
            uint64_t target=(plan.start_hus[sub]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS;
            int64_t offset=difference(target,acl_anchor);
            unsigned why=c3_acl_bis_gap_reasons(offset,acl.duration_hus,interval);
            bool short_lead=difference(target,now)<(streaming?4000:10000) ||
                difference(plan.start_hus[sub],now)<(streaming?5000:11000);
            for(unsigned bit=0;bit<3u;++bit)if(why&(1u<<bit))++reason_counts[bit];
            if(short_lead)++reason_counts[3];
            if(why==C3_ACL_GAP_LEADING) {
                ++shadow_leading;
                if(!short_lead) {
                    ++shadow_lead_ok;
                    if(done_valid) {
                        ++shadow_receipt;
                        if(done_env==acl.identity.link_env) {
                            ++shadow_identity;
                            uint64_t done_base=(uint64_t)done_anchor*625u+done_anchor_f;
                            int64_t scheduled=difference(acl_anchor,done_base);
                            if(scheduled==0 || scheduled==(int64_t)interval)++shadow_aligned;
                            if(c3_acl_bis_retired_shadow(difference(target,done_base),
                               difference(now,done_base),difference((uint64_t)done_c*625u+done_f,done_base),
                               scheduled,interval)){
                                ++shadow_checks;shadow_poll=true;
                            }
                            if(done_next_c<=0x0fffffffu && done_next_f<625u &&
                               done_event==acl.identity.event_counter &&
                               (uint64_t)done_next_c*625u+done_next_f==acl_anchor) {
                                ++native_shadow_event_match;
                                if(c3_acl_bis_native_next_shadow(difference(target,done_base),
                                   difference(now,done_base),difference((uint64_t)done_c*625u+done_f,done_base),
                                   scheduled,interval)){
                                    ++native_shadow_checks;native_shadow_poll=true;
                                }
                            }
                        }
                    }
                }
            }
            if(why || short_lead)continue;
            anchor_c=target/625u;anchor_f=target%625u;
            ((uint8_t *)program)[24]=ACTIVITY;
            expected[11]=(saved[11]&~63u)|plan.channel[sub];
            selected_sub=sub;selected=true;
            if(alternative_event)++remaining_selected;
            break;
        }
        if(!selected){
            if(native_shadow_poll){
                ++native_shadow_polls;
                if(!native_shadow_have || native_shadow_last!=plan.payload_count){
                    ++native_shadow_events;native_shadow_last=plan.payload_count;native_shadow_have=true;
                }
            }
            if(shadow_poll){
                ++shadow_rejected_polls;
                if(!shadow_have_payload || shadow_last_payload!=plan.payload_count){
                    ++shadow_candidate_events;shadow_last_payload=plan.payload_count;shadow_have_payload=true;
                }
            }
            ++all_rejected;vTaskDelay(pdMS_TO_TICKS(3));
        }
    }
    if(!selected)return false;
    c3_start_values_t values;uint8_t image[90];uint16_t source[45];
    for(unsigned i=0;i<45u;++i)source[i]=((volatile uint16_t *)observation.source)[i];
    if(!c3_start_values_query(&values) || !c3_rx_record_re_dtm_plan((uint8_t *)source,
       expected[11]&63u,values.antenna_bit7,values.antenna_bit6,image))return false;
    for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k) {
        unsigned o=c3_rx_backing_offsets[k];expected[o/2u]=(uint16_t)(image[o]|((uint16_t)image[o+1u]<<8));
    }
    expected[6]=(uint16_t)plan.access_address;expected[7]=(uint16_t)(plan.access_address>>16);
    expected[8]=(uint16_t)plan.crc_init;expected[9]=(expected[9]&0xff00u)|(plan.crc_init>>16);
    expected[12]=(expected[12]&0xff00u)|values.power_index;expected[13]=(1000u+37u)/2u;
    et_base=call1(r_plf_funcs_p[47],0u);
    if(et_base<0x3fc80000u || et_base>0x3fce0000u-256u)return false;
    rx_base=call1(r_plf_funcs_p[47],0x1000u);
    if(rx_base<0x3fc80000u || rx_base>0x3fce0000u-200u)return false;
    if(!timer) {
    gptimer_config_t cfg={.clk_src=GPTIMER_CLK_SRC_DEFAULT,.direction=GPTIMER_COUNT_UP,.resolution_hz=1000000};
    if(gptimer_new_timer(&cfg,&timer)!=ESP_OK)return false;
    const gptimer_event_callbacks_t callbacks={.on_alarm=deadline};
    if(gptimer_register_event_callbacks(timer,&callbacks,NULL)!=ESP_OK ||
       gptimer_enable(timer)!=ESP_OK || gptimer_start(timer)!=ESP_OK)return false;
    }
    memcpy(object+4,&anchor_c,4);memcpy(object+8,&anchor_f,4);
    uint32_t duration=3000,start_word=(uintptr_t)start,cancel_word=(uintptr_t)canceled;
    memcpy(object+16,&duration,4);object[20]=1;object[21]=0x60;object[22]=5;
    memcpy(object+24,&start_word,4);memcpy(object+32,&cancel_word,4);
    program[0]=(uintptr_t)frame;program[1]=anchor_c;program[2]=anchor_f;program[3]=2000u;
    program[4]=TOKEN;((uint8_t *)program)[20]=5;((uint8_t *)program)[23]=15;
    ((uint8_t *)program)[24]=ACTIVITY;((uint8_t *)program)[26]=1;
    /* Configuration and timer setup must not consume the publication lead. */
    uint32_t c,f;time_read(&c,&f);
    if(difference((uint64_t)anchor_c*625u+anchor_f,(uint64_t)c*625u+f)<(streaming?3000:6000) ||
       !c3_activity_guard_acl_radio_ready())return false;
    portENTER_CRITICAL(&mux);
    bool valid=record[1]==observation.targets[0].native_identity;
    for(unsigned i=0;i<45u && valid;++i)valid=record[i]==saved[i];
    if(valid)for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k) {
        unsigned i=c3_rx_backing_offsets[k]/2u;record[i]=expected[i];
    }
    portEXIT_CRITICAL(&mux);
    if(!valid || !c3_activity_guard_claim_acl_single())return false;
    register uintptr_t a0 __asm__("a0")=(uintptr_t)object;
    __asm__ volatile("call r_sch_arb_insert":"+r"(a0)::
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    uint32_t insert=a0;
    if(!streaming)ESP_LOGI("c3_acl_bis_single","anchor=%" PRIu32 ",%" PRIu32 " sub=%u channel=%u AA=%08" PRIx32 " CRC=%06" PRIx32 " control=%04x id=%04x phy=%04x channel_raw=%04x window=%04x mode=%08" PRIx32,
        anchor_c,anchor_f,selected_sub,expected[11]&63u,plan.access_address,plan.crc_init,
        expected[0],expected[1],expected[2],expected[11],expected[13],*(volatile uint32_t *)0x60031000u);
    for(unsigned i=0;i<500u && !atomic_load(&retired) && !atomic_load(&fault);++i)vTaskDelay(pdMS_TO_TICKS(streaming?1:5));
    if(!streaming || atomic_load(&fault))ESP_LOGI("c3_acl_bis_single","insert=%" PRIu32 " published=%u EOF=%u retired=%u fault=%u packets=%" PRIu32 " good=%" PRIu32 " copied=%u deadline=%" PRIu32 "/%" PRIu32,
        insert,atomic_load(&published),atomic_load(&eof),atomic_load(&retired),atomic_load(&fault),packets,good,copied,deadline_calls,deadline_writes);
    if(copied && !streaming)ESP_LOG_BUFFER_HEX("c3_acl_bis_single",payload,copied<16u?copied:16u);
    if(insert || !c3_activity_guard_retire_acl_single())return false;
    if(gptimer_set_alarm_action(timer,NULL)!=ESP_OK)return false;
    portENTER_CRITICAL(&mux);
    /* Qualified EOF observations include both0000->0100 after RX and
     * 0100->0000 later in a stream. Preserve these opaque values without
     * assigning bit semantics or writing them. Reject all other tail changes. */
    uint16_t opaque86=record[43];
    bool tail_ok=opaque86==saved[43] ||
        ((saved[43]==0u || saved[43]==0x0100u) && (opaque86==0u || opaque86==0x0100u));
    valid=tail_ok;for(unsigned i=0;i<45u;++i) {
        /* Native RX counters74/76/78 may advance while hardware owns record. */
        if(i!=37u && i!=38u && i!=39u && i!=43u && record[i]!=expected[i])valid=false;
    }
    if(valid)for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k) {
        unsigned i=c3_rx_backing_offsets[k]/2u;record[i]=saved[i];
    }
    for(unsigned i=0;i<45u && valid;++i)valid=record[i]==(i==43u?opaque86:saved[i]);
    portEXIT_CRITICAL(&mux);
    if(!streaming)ESP_LOGI("c3_acl_bis_single","opaque86 preserved=%04x->%04x accepted=%u",saved[43],opaque86,tail_ok);
    if(!valid) {
        for(unsigned i=0;i<45u;++i)if(record[i]!=expected[i])
            ESP_LOGE("c3_acl_bis_single","backing delta offset=%u expected=%04x observed=%04x saved=%04x",2u*i,expected[i],record[i],saved[i]);
        return false;
    }
    ++iterations;
    if(good){++received;++sub_received[selected_sub];}
    else {++sub_missing[selected_sub];++channel_missing[plan.channel[selected_sub]];}
    if(have_counter) {
        unsigned advance=(uint16_t)(plan.event_counter-last_counter);
        if(advance && advance<0x8000u) {
            unsigned gap=advance-1u;unscheduled+=gap;if(gap>max_gap)max_gap=gap;
        }
    }
    last_counter=plan.event_counter;last_payload=plan.payload_count;have_counter=true;
    if(streaming) {
        if(iterations%100u==0u)progress_publish(iterations,received,clock.accepted,clock.rejected);
        /* Same descriptor timestamp decoding as the qualified player observer.
         * Error is relative to this selected (250us early) receive anchor. */
        if(good && !(packet_words[5]&0xf000u) &&
           (packet_words[6]&1023u)<625u && (packet_words[3]>>14)==1u) {
            uint32_t pc=packet_words[4]|((uint32_t)packet_words[5]<<16);
            int32_t pf=624-(packet_words[6]&1023u)-2*(int32_t)lld_exp_sync_pos_tab[1];
            if(pf<0){pf+=625;pc=(pc-1u)&0x0fffffffu;}
            int64_t error=difference((uint64_t)pc*625u+pf,(uint64_t)anchor_c*625u+anchor_f);
            if(error>=-2000 && error<=2000)
                (void)c3_bis_clock_observe(&clock,plan.event_counter,(int32_t)error,clock.correction_hus);
        }
        consumer_ok=sink(good?payload:NULL,good?copied:0u,plan.event_counter,context);
        if(consumer_ok && esp_timer_get_time()<until && c3_activity_guard_acl_radio_ready())goto again;
    }
    if(gptimer_stop(timer)!=ESP_OK || gptimer_disable(timer)!=ESP_OK ||
       gptimer_del_timer(timer)!=ESP_OK){atomic_store(&fault,true);return false;}
    timer=NULL;
    bool released=c3_activity_guard_abort_acl_unstarted();
    ESP_LOGI("c3_acl_bis_single","backing_restored=%u lease_released=%u",valid,released);
    if(released)atomic_store_explicit(&used,false,memory_order_release);
    if(streaming)ESP_LOGI("c3_acl_bis_single","stream clean=%u opportunities=%u received=%u missing=%u clock=%" PRIu32 "/%" PRIu32 " correction_hus=%" PRId32 " consumer=%u",
        released,iterations,received,iterations-received,clock.accepted,clock.rejected,(int32_t)clock.correction_hus,consumer_ok);
    if(streaming) {
        #if C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE
        ESP_LOGI("c3_acl_admission","planning_pause=%u first/last_lead_hus=%" PRId32 "/%" PRId32,
            planning_paused,pause_first_lead,pause_last_lead);
#endif
        ESP_LOGI("c3_acl_admission","remaining_event_selected=%u",remaining_selected);
        ESP_LOGI("c3_acl_retired_shadow","candidate_checks=%u rejected_polls=%u distinct_candidate_events=%u (observation only)",
            shadow_checks,shadow_rejected_polls,shadow_candidate_events);
        ESP_LOGI("c3_acl_retired_shadow","leading=%u lead_ok=%u receipt=%u identity=%u aligned=%u",
            shadow_leading,shadow_lead_ok,shadow_receipt,shadow_identity,shadow_aligned);
        ESP_LOGI("c3_acl_anchor_history","displaced=%u residual_min/max_hus=%" PRId32 "/%" PRId32 " native_next_match=%u invalid_next=%u receipt_newer=%u",
            shadow_displaced,shadow_displacement_min,shadow_displacement_max,shadow_next_match,shadow_next_bad,shadow_newer);
        ESP_LOGI("c3_acl_native_next_shadow","event_matches=%u candidate_checks=%u rejected_polls=%u distinct_candidate_events=%u (observation only)",
            native_shadow_event_match,native_shadow_checks,native_shadow_polls,native_shadow_events);
        for(unsigned n=0;n<shadow_sample_count;++n)
            ESP_LOGI("c3_acl_anchor_history","sample=%u retired_anchor=%" PRIu32 " event=%u scheduled_delta_hus=%" PRId32 " native_next_delta_hus=%" PRId32 " receipt_age_hus=%" PRId32 " residual_hus=%" PRId32,
                n,shadow_samples[n].anchor,shadow_samples[n].event,shadow_samples[n].scheduled,
                shadow_samples[n].next,shadow_samples[n].age,shadow_samples[n].residual);
        ESP_LOGI("c3_acl_retirement","matched=%" PRIu32 " changed=%" PRIu32 " no_EOF=%" PRIu32 " EOF_to_retire_min/max_hus=%" PRIu32 "/%" PRIu32,
            acl_retirement_ok,acl_retirement_bad,acl_retirement_no_eof,acl_retirement_delay_min,acl_retirement_delay_max);
        ESP_LOGI("c3_acl_admission","polls=%u fully_rejected=%u candidate_reasons invalid/leading/trailing/lead=%u/%u/%u/%u ACL_duration_min/max_hus=%" PRIu32 "/%" PRIu32,
            polls,all_rejected,reason_counts[0],reason_counts[1],reason_counts[2],reason_counts[3],acl_duration_min,acl_duration_max);
        ESP_LOGI("c3_acl_budget","EOF_samples=%" PRIu32 " unmatched=%" PRIu32 " raw_status1=%" PRIu32 " duration_min/max_hus=%" PRIu32 "/%" PRIu32 " span_min/max_hus=%" PRId32 "/%" PRId32 " slack_min/max_hus=%" PRId32 "/%" PRId32,
            budget_count,budget_unmatched,budget_status1,budget_duration_min,budget_duration_max,budget_span_min,budget_span_max,budget_slack_min,budget_slack_max);
        ESP_LOGI("c3_acl_program_budget","samples=%" PRIu32 " unavailable=%" PRIu32 " prepared_changed=%" PRIu32 " anchor_mismatch=%" PRIu32 " duration_min/max_hus=%" PRIu32 "/%" PRIu32 " slack_min/max_hus=%" PRId32 "/%" PRId32,
            budget_program_count,budget_program_unavailable,budget_changed,budget_anchor_bad,budget_program_min,budget_program_max,budget_program_slack_min,budget_program_slack_max);
        ESP_LOGI("c3_acl_bis_single","copies received=%u/%u/%u missing=%u/%u/%u unscheduled=%u max_gap=%u owner_stack_free=%u",
            sub_received[0],sub_received[1],sub_received[2],sub_missing[0],sub_missing[1],sub_missing[2],unscheduled,max_gap,
            (unsigned)uxTaskGetStackHighWaterMark(NULL));
        for(unsigned channel=0;channel<37u;++channel)if(channel_missing[channel])
            ESP_LOGI("c3_acl_bis_single","channel=%u missed=%u",channel,channel_missing[channel]);
    }
    return released && consumer_ok && received>0;
}
bool c3_acl_bis_single_run(uint16_t h,const c3_biginfo_t *i,const c3_bis_plan_t *p)
{ bool ok=run(h,i,p,0u,NULL,NULL);c3_acl_bis_transition_drain();return ok; }
bool c3_acl_bis_stream_run(uint16_t h,const c3_biginfo_t *i,const c3_bis_plan_t *p,
    unsigned seconds,c3_acl_bis_sink_t sink,void *context)
{ bool ok=seconds && run(h,i,p,seconds,sink,context);c3_acl_bis_transition_drain();return ok; }

void IRAM_ATTR c3_acl_bis_fault_observation(volatile uint32_t out[24])
{
    if(!out)return;
    out[0]=0xc3b15001u;out[1]=(uintptr_t)object;out[2]=program[0];out[3]=TOKEN;
    out[4]=(atomic_load(&published)?1u:0u)|(atomic_load(&eof)?2u:0u)|
        (atomic_load(&retired)?4u:0u)|(atomic_load(&fault)?8u:0u)|(atomic_load(&used)?16u:0u);
    out[5]=load32(sch_arb_env,8);
    unsigned q=Q8(256);out[6]=q|((uint32_t)Q8(257)<<8)|((uint32_t)Q8(258)<<16);
    out[7]=out[8]=out[9]=UINT32_MAX;
    if(q<16u){out[7]=load32(sch_prog_env+16u*q,4);out[8]=load32(sch_prog_env+16u*q,8);out[9]=Q8(16u*q+12u);}
    out[10]=deadline_calls;out[11]=deadline_writes;
    for(unsigned i=0;i<3u;++i)out[12u+i]=deadline_observed[i];
    for(unsigned i=0;i<4u;++i)out[15u+i]=frame_observed[i];
    out[19]=anchor_c;out[20]=anchor_f;out[21]=removal;out[22]=packets;out[23]=good;
}

#if !CONFIG_C3_CIS_RE_ACL_TRACE
/* Same register-preserving machine shims as c3_acl_trace.c; no new ABI. */
extern uintptr_t __real_r_lld_con_evt_start_cbk_eco(uintptr_t);
extern uintptr_t __real_r_lld_con_frm_cbk(uintptr_t,uintptr_t,uintptr_t);
uintptr_t IRAM_ATTR __wrap_r_lld_con_evt_start_cbk_eco(uintptr_t env)
{
    c3_acl_bis_budget_start(env);
    c3_acl_bis_transition(1u,env,0);
    uintptr_t result=__real_r_lld_con_evt_start_cbk_eco(env);
    c3_acl_bis_budget_prepared(env);
    c3_acl_bis_transition(2u,env,result);return result;
}
uintptr_t IRAM_ATTR __wrap_r_lld_con_frm_cbk(uintptr_t a,uintptr_t b,uintptr_t c)
{
    c3_acl_bis_transition(3u,b,c);
    uintptr_t result=__real_r_lld_con_frm_cbk(a,b,c);
    c3_acl_bis_budget_frame(a,b,c);
    c3_acl_bis_transition(4u,b,c);return result;
}
#endif
