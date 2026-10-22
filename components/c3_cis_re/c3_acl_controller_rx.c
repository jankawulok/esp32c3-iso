#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_rx_param_probe.h"
#include "c3_rx_deadline.h"
#include "c3_queue_retirement.h"
#include "c3_bis_clock.h"
#include "esp_timer.h"
#if C3_CIS_RE_ACL_CONTROLLER_BIS
#include "c3_backing_observation.h"
#endif
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <inttypes.h>
/* Same eight-word descriptor and queue offsets as c3_acl_bis_single.
 * This is not a new native structure declaration. */
extern uint8_t sch_arb_env[],sch_prog_env[];
extern uintptr_t __real_r_sch_prog_push(uintptr_t);
#define TOKEN 0x531101u
#define BUDGET_US (C3_CIS_RE_ACL_CONTROLLER_BIS?1100u:900u)
#define Q8(n) (*(volatile uint8_t *)(sch_prog_env+(n)))
static DRAM_ATTR uint32_t program[8];
static DRAM_ATTR uintptr_t object;
static DRAM_ATTR atomic_bool published,eof,retired,fault;
static gptimer_handle_t timer;
static DRAM_ATTR portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR unsigned pop_slot,pop_count,pop_producer,pop_valid;
static DRAM_ATTR uint32_t removal=UINT32_MAX,frames,alarms,stops,last_status,packet_ends;
static atomic_bool logged;
static uint32_t attempt;
#if C3_CIS_RE_ACL_CONTROLLER_BIS
static c3_biginfo_t source_info;
static c3_bis_plan_t source_plan,owner_plan,controller_plan;
static atomic_bool source_ready;
static int64_t source_us;
static bool have_previous[2];
static uint64_t previous_payload[2];
static uint8_t next_bis;

static DRAM_ATTR uint8_t payload[200];
static DRAM_ATTR uint16_t packet_words[10];
static DRAM_ATTR unsigned copied,packets,bad;
static uint8_t selected_copy,selected_channel;
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
static DRAM_ATTR c3_coex_channel_switch_t pair_channel;
static DRAM_ATTR uint32_t pair_first_packets,pair_first_alarms,pair_first_stops,pair_first_suppressed;
static DRAM_ATTR bool pair_first_retired,pair_skip_tail;
bool IRAM_ATTR c3_acl_controller_rx_pair_skip_tail(void){return pair_skip_tail;}
#endif
extern uintptr_t *r_plf_funcs_p;
extern uint8_t *p_lld_env;
extern uintptr_t __real_r_lld_rxdesc_check_hack(uintptr_t);
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
extern uint16_t lld_exp_sync_pos_tab[];
static c3_bis_clock_t phase_clock;
static uint32_t controller_applied;
static int32_t last_phase_error;
static bool shifted_source(c3_bis_plan_t *plan,uint8_t bis)
{
    *plan=source_plan;
    if(!c3_bis_plan_reselect(&source_info,plan,bis))return false;
    plan->anchor_hus=(plan->anchor_hus+C3_BT_CLOCK_WRAP_HUS+
        (int64_t)(int32_t)phase_clock.correction_hus)%C3_BT_CLOCK_WRAP_HUS;
    for(unsigned i=0;i<plan->count;++i)
        plan->start_hus[i]=(plan->anchor_hus+2u*(uint64_t)i*source_info.sub_interval_us)%C3_BT_CLOCK_WRAP_HUS;
    return true;
}
static bool observe_phase(void)
{
    if(!copied || (packet_words[5]&0xf000u) || (packet_words[6]&1023u)>=625u ||
       (packet_words[3]>>14)!=1u)return false;
    uint32_t c=packet_words[4]|((uint32_t)packet_words[5]<<16);
    int32_t f=624-(packet_words[6]&1023u)-2*(int32_t)lld_exp_sync_pos_tab[1];
    if(f<0){f+=625;c=(c-1u)&0x0fffffffu;}
    uint64_t stamp=(uint64_t)c*625u+(uint32_t)f;
    uint64_t anchor=(uint64_t)program[1]*625u+program[2];
    uint64_t d=(stamp+C3_BT_CLOCK_WRAP_HUS-anchor)%C3_BT_CLOCK_WRAP_HUS;
    int64_t error=d<C3_BT_CLOCK_WRAP_HUS/2u?(int64_t)d:(int64_t)d-(int64_t)C3_BT_CLOCK_WRAP_HUS;
    if(error<INT32_MIN || error>INT32_MAX)return false;
    last_phase_error=(int32_t)error;
    if(!phase_clock.initialized)return c3_bis_clock_acquire(&phase_clock,
        controller_plan.event_counter,last_phase_error,controller_applied,500);
    return c3_bis_clock_observe_sparse(&phase_clock,controller_plan.event_counter,
        last_phase_error,controller_applied);
}
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
static c3_acl_stream_sink_t stream_sink;
static void *stream_context;
static atomic_bool stream_stop,stream_done,stream_clean;
static int64_t stream_until;
static atomic_uint last_good_tick;
static atomic_uint stream_packets[2],stream_missing[2],stream_events,stream_packet_ends;
static atomic_uint stream_copy_good[3],stream_copy_miss[3];
static struct {uint64_t first,last;uint8_t bis,copy;} stream_gaps[32];
static unsigned stream_gap_count,stream_gap_dropped;
static bool stream_gap_logged;

bool c3_acl_controller_stream_bind(c3_acl_stream_sink_t sink,void *context)
{
    if(atomic_load(&source_ready) || stream_sink || !sink)return false;
    stream_sink=sink;stream_context=context;return true;
}
bool c3_acl_controller_stream_stopping(void)
{
    if(!stream_until)stream_until=esp_timer_get_time()+20000000;
    return atomic_load(&stream_stop) || esp_timer_get_time()>=stream_until;
}
void c3_acl_controller_stream_finish(bool clean)
{ atomic_store(&stream_clean,clean);atomic_store_explicit(&stream_done,true,memory_order_release); }
bool c3_acl_controller_stream_done(bool *clean)
{
    if(!clean || !atomic_load_explicit(&stream_done,memory_order_acquire))return false;
    *clean=atomic_load(&stream_clean);return true;
}
#endif
static uintptr_t IRAM_ATTR call1(uintptr_t fn,uintptr_t arg)
{
    register uintptr_t a0 __asm__("a0")=arg;
    __asm__ volatile("jalr ra,%1,0":"+r"(a0):"r"(fn):
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    return a0;
}
static bool IRAM_ATTR drain_rx(void)
{
    for(unsigned n=0;n<10u;++n) {
        if(!__real_r_lld_rxdesc_check_hack(2u))return true;
        uintptr_t env=(uintptr_t)p_lld_env;
        if(env<0x3fc80000u || env>0x3fce0000u-217u)return false;
        unsigned cursor=*(volatile uint8_t *)(env+216u);if(cursor>=10u)return false;
        uintptr_t base=call1(r_plf_funcs_p[47],0x1000u);
        if(base<0x3fc80000u || base>0x3fce0000u-200u)return false;
        volatile uint16_t *d=(volatile uint16_t *)(base+20u*cursor);
        if((d[6]>>11)!=2u)return false;
        ++packets;unsigned len=d[2]>>8;
        if(!(d[1]&15u) && len && len<=sizeof payload) {
            uintptr_t p=call1(r_plf_funcs_p[47],d[9]);
            if(p<0x3fc80000u || p>0x3fce0000u-len)return false;
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
            if(selected_copy==0u && C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST) {
                ++pair_first_suppressed; /* Intentional payload loss, radio still runs. */
            } else
#endif
            if(!copied) {
                for(unsigned i=0;i<10u;++i)packet_words[i]=d[i];
                for(unsigned i=0;i<len;++i)payload[i]=((volatile uint8_t *)p)[i];
                copied=len;
            }
        } else ++bad;
        /* Activity tag/range checked above: same qualified zero-argument free
         * boundary as c3_acl_bis_single. Never consume a foreign descriptor. */
        __asm__ volatile("call __real_r_lld_rxdesc_free":::
            "ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    }
    return false;
}
bool c3_acl_controller_rx_source_set(const c3_biginfo_t *info,const c3_bis_plan_t *plan)
{
    if(!info || !plan || atomic_load(&source_ready) || !info->max_pdu ||
       !info->max_sdu || info->max_sdu>251u || info->max_pdu>251u || !plan->count || plan->count>3u)return false;
    /* Native pool272 supports declared PDU capacity251. The compact copy
     * buffer remains200; larger owned packets are counted/dropped, never copied.
     * Transport maxima need not equal the BASE-selected100-byte LC3 frame. */
#if C3_CIS_RE_ACL_CONTROLLER_STEREO
    if(info->num_bis!=2u)return false;
#endif
    source_info=*info;source_plan=*plan;next_bis=plan->bis_index;source_us=esp_timer_get_time();
    atomic_store_explicit(&source_ready,true,memory_order_release);return true;
}
bool c3_acl_controller_rx_source_ready(void)
{
    if(!atomic_load_explicit(&source_ready,memory_order_acquire))return false;
    int64_t now=esp_timer_get_time();
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    unsigned tick=atomic_load_explicit(&last_good_tick,memory_order_acquire);
    if(tick && (uint32_t)(xTaskGetTickCount()-tick)<pdMS_TO_TICKS(1000))return true;
#endif
    return now-source_us<15000000;
}
bool c3_acl_controller_rx_request(uint64_t now,c3_iso_sched_request_t *out)
{
    if(!out || !c3_acl_controller_rx_source_ready())return false;
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
    /* First opportunity is deliberately no-radio; the third is configured
     * before either node is inserted. One batch only, no runtime retarget. */
    if(!shifted_source(&owner_plan,C3_CIS_RE_ACL_STREAM_PAIR_BIS) || owner_plan.count!=3u ||
       !c3_bis_plan_advance(&owner_plan,&source_info,now,5500u))return false;
    *out=(c3_iso_sched_request_t){
        .start_hus=(owner_plan.start_hus[0]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS,
        .duration_hus=C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST?3000u:625u,.token=1,.bis=owner_plan.bis_index,.copy=0,
        .payload_count=owner_plan.payload_count};return true;
#elif C3_CIS_RE_ACL_STREAM_RECOVERY
    c3_bis_plan_t candidates[2];uint8_t copy;
    if(!shifted_source(&candidates[0],next_bis) ||
       !shifted_source(&candidates[1],next_bis==1u?2u:1u) ||
       !c3_bis_plan_select_receive(&source_info,candidates,2u,now,
           C3_CIS_RE_ACL_STREAM_EARLY_END?5000u:6000u,have_previous,previous_payload,
           &owner_plan,&copy))return false;
    *out=(c3_iso_sched_request_t){
        .start_hus=(owner_plan.start_hus[copy]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS,
        .duration_hus=3000u,.token=1,.bis=owner_plan.bis_index,.copy=copy,
        .payload_count=owner_plan.payload_count};
    return true;
#elif C3_CIS_RE_ACL_CONTROLLER_REPEAT
    if(!shifted_source(&owner_plan,next_bis))return false;
#else
    owner_plan=source_plan;
#endif
#if !C3_CIS_RE_ACL_STREAM_RECOVERY
    if(!c3_bis_plan_advance_remaining(&owner_plan,&source_info,now,C3_CIS_RE_ACL_STREAM_EARLY_END?5500u:6500u,have_previous[next_bis-1u],previous_payload[next_bis-1u]))return false;
    for(unsigned i=0;i<owner_plan.count;++i) {
        uint64_t target=(owner_plan.start_hus[i]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS;
        uint64_t lead=(target+C3_BT_CLOCK_WRAP_HUS-now)%C3_BT_CLOCK_WRAP_HUS;
        if(lead<(C3_CIS_RE_ACL_STREAM_EARLY_END?5000u:6000u) || lead>=C3_BT_CLOCK_WRAP_HUS/2u)continue;
        *out=(c3_iso_sched_request_t){.start_hus=target,.duration_hus=3000u,.token=1,
            .bis=owner_plan.bis_index,.copy=i,.payload_count=owner_plan.payload_count};return true;
    }
    return false;
#endif
}
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
bool c3_acl_controller_rx_pair_tail(const c3_iso_sched_request_t *first,c3_iso_sched_request_t *tail)
{
    if(!first || !tail || first->copy || first->token!=1u || owner_plan.count!=3u ||
       first->bis!=owner_plan.bis_index || first->payload_count!=owner_plan.payload_count ||
       (first->start_hus+500u)%C3_BT_CLOCK_WRAP_HUS!=owner_plan.start_hus[0])return false;
    *tail=*first;tail->token=2u;tail->copy=2u;tail->duration_hus=3000u;
    tail->start_hus=(owner_plan.start_hus[2]+C3_BT_CLOCK_WRAP_HUS-500u)%C3_BT_CLOCK_WRAP_HUS;
    return true;
}
#endif
bool c3_acl_controller_rx_bind(uint16_t handle,const c3_iso_sched_request_t *request)
{
    if(!request || !c3_acl_controller_rx_source_ready())return false;
#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
    if(!shifted_source(&controller_plan,request->bis))return false;
    controller_applied=phase_clock.correction_hus;
#else
    controller_plan=source_plan;
#endif
    uint64_t packet=(request->start_hus+500u)%C3_BT_CLOCK_WRAP_HUS;
    if(!c3_bis_plan_advance_remaining(&controller_plan,&source_info,packet,0,false,0) ||
       controller_plan.payload_count!=request->payload_count || request->copy>=controller_plan.count ||
       controller_plan.bis_index!=request->bis || controller_plan.start_hus[request->copy]!=packet)return false;
    bool ok=c3_coex_backing_select(handle,controller_plan.access_address,controller_plan.crc_init,
        controller_plan.channel[request->copy]);
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
    if(ok)ok=request->copy==0u && controller_plan.count==3u &&
        c3_coex_channel_switch_prepare(handle,controller_plan.channel[2],&pair_channel);
#endif
    if(ok){selected_copy=request->copy;selected_channel=controller_plan.channel[request->copy];}
    return ok;
}
#endif
static uint32_t IRAM_ATTR word(const uint8_t *p,unsigned n)
{ return *(volatile const uint32_t *)(p+n); }
static bool IRAM_ATTR owned(void)
{
    unsigned i=Q8(256),n=Q8(258);
    return atomic_load(&published) && i<16u && n && n<=16u && Q8(16u*i+12u) &&
        word(sch_prog_env+16u*i,4)==program[0] && word(sch_prog_env+16u*i,8)==program[4];
}
static bool IRAM_ATTR deadline(gptimer_handle_t t,const gptimer_alarm_event_data_t *d,void *arg)
{
    (void)t;(void)d;(void)arg;portENTER_CRITICAL_SAFE(&mux);++alarms;
    if(atomic_load(&eof))goto out;
    if(!owned() || word(sch_arb_env,8)!=object){atomic_store(&fault,true);goto out;}
    volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
    if(!(*mode&0x04000000u)){*mode|=0x04000000u;++stops;}
out:
    portEXIT_CRITICAL_SAFE(&mux);return false;
}
static void IRAM_ATTR frame(uintptr_t coarse,uintptr_t token,uintptr_t status)
{
    (void)coarse;portENTER_CRITICAL_SAFE(&mux);++frames;last_status=status;
    if(token!=program[4] || !owned() || word(sch_arb_env,8)!=object
#if C3_CIS_RE_ACL_CONTROLLER_BIS
       || status>2u
#else
       || status>1u
#endif
    ) {
        /* Unexpected RX/error callbacks are retained for analysis, never freed
         * using an assumed descriptor owner. This unmatched-source test expects EOF. */
        atomic_store(&fault,true);goto out;
    }
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    if(!drain_rx()){atomic_store(&fault,true);goto out;}
    if(status==2u) {
#if C3_CIS_RE_ACL_STREAM_EARLY_END
        if(copied) {
            /* owned() and active-object identity were checked above. Same
             * qualified bit26 stop as deadline; no descriptor or queue reset. */
            volatile uint32_t *mode=(volatile uint32_t *)0x60031000u;
            if(!(*mode&0x04000000u)){*mode|=0x04000000u;++stops;++packet_ends;}
        }
#endif
        goto out;
    }
#endif
    c3_acl_epoch_transition_begin();
    register uintptr_t a0 __asm__("a0")=object;
    register uintptr_t a1 __asm__("a1")=1u;
    __asm__ volatile("call __real_r_sch_arb_remove":"+r"(a0),"+r"(a1)::
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    removal=a0;c3_acl_epoch_transition_end();
    if(removal || word(sch_arb_env,8)==object)atomic_store(&fault,true);
    atomic_store_explicit(&eof,true,memory_order_release);
out:
    portEXIT_CRITICAL_SAFE(&mux);
}
bool c3_acl_controller_rx_prepare(void)
{
    if(timer || object)return false;
    gptimer_config_t cfg={.clk_src=GPTIMER_CLK_SRC_DEFAULT,.direction=GPTIMER_COUNT_UP,.resolution_hz=1000000};
    if(gptimer_new_timer(&cfg,&timer)!=ESP_OK)return false;
    const gptimer_event_callbacks_t cb={.on_alarm=deadline};
    return gptimer_register_event_callbacks(timer,&cb,NULL)==ESP_OK &&
        gptimer_enable(timer)==ESP_OK && gptimer_start(timer)==ESP_OK;
}
static bool IRAM_ATTR start_locked(uintptr_t node)
{
    if(!timer || object || !node || word(sch_arb_env,8)!=node || Q8(258) || Q8(256)!=Q8(257))return false;
    object=node;unsigned slot=Q8(257);if(slot>=16u)return false;
    program[0]=(uintptr_t)frame;program[1]=word((const uint8_t *)node,4);
    program[2]=word((const uint8_t *)node,8);program[3]=C3_CIS_RE_ACL_CONTROLLER_BIS?2600u:2000u;program[4]=TOKEN+attempt;
    ((uint8_t *)program)[20]=5;((uint8_t *)program)[23]=15;
    ((uint8_t *)program)[24]=2;((uint8_t *)program)[26]=1;
    c3_acl_epoch_transition_begin();
    (void)__real_r_sch_prog_push((uintptr_t)program);
    c3_acl_epoch_transition_end();
    if(!Q8(slot*16u+12u) || word(sch_prog_env+slot*16u,4)!=program[0] ||
       word(sch_prog_env+slot*16u,8)!=program[4]){atomic_store(&fault,true);return false;}
    atomic_store_explicit(&published,true,memory_order_release);
    uint32_t c,f,delay;uint64_t count;c3_rx_param_probe_time(&c,&f);
    if(!c3_rx_deadline_delay_us(c,f,program[1],program[2],BUDGET_US,&delay) ||
       gptimer_get_raw_count(timer,&count)!=ESP_OK){atomic_store(&fault,true);return false;}
    gptimer_alarm_config_t alarm={.alarm_count=count+delay};
    if(gptimer_set_alarm_action(timer,&alarm)!=ESP_OK){atomic_store(&fault,true);return false;}
    return true;
}
bool IRAM_ATTR c3_acl_controller_rx_start(uintptr_t node)
{
    portENTER_CRITICAL_SAFE(&mux);bool ok=start_locked(node);
    portEXIT_CRITICAL_SAFE(&mux);return ok;
}
unsigned IRAM_ATTR c3_acl_controller_rx_end_before(void)
{
    if(!owned())return 0;
    pop_slot=Q8(256);pop_count=Q8(258);pop_producer=Q8(257);
    pop_valid=Q8(pop_slot*16u+12u);return 1;
}
void IRAM_ATTR c3_acl_controller_rx_end_after(unsigned ticket)
{
    if(!ticket)return;
    c3_queue_retirement_t before={pop_slot,pop_producer,pop_count,pop_valid};
    c3_queue_retirement_t after={Q8(256),Q8(257),Q8(258),Q8(pop_slot*16u+12u)};
    bool clean=atomic_load(&eof) && !atomic_load(&fault) && !removal &&
        c3_queue_retirement_matches(before,after) && word(sch_arb_env,8)!=object &&
        !(*(volatile uint32_t *)0x60031000u&0x04000000u);
    atomic_store_explicit(&retired,clean,memory_order_release);
    if(!clean)atomic_store(&fault,true);
    c3_acl_controller_noop_rx_retired(object,clean);
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
    if(clean && selected_copy==0u) {
        /* No task round trip or new insertion: tail node and channel switch
         * were prepared before either event. Exact native pop above is required. */
        bool quiet=Q8(258)==0u && Q8(256)==Q8(257) && word(sch_arb_env,8)==0u;
        bool good=copied==100u && !bad;
        if(!quiet || (!good && (alarms!=1u || copied)) ||
           gptimer_set_alarm_action(timer,NULL)!=ESP_OK) {
            atomic_store(&fault,true);return;
        }
        pair_first_packets=packets;pair_first_alarms=alarms;pair_first_stops=stops;
        pair_first_retired=true;
        if(good) {
            /* Keep the first immutable payload/receipt. Tail's already queued
             * callback will retire its reservation without programming RF. */
            pair_skip_tail=true;return;
        }
        if(!c3_coex_channel_switch_apply(&pair_channel)){atomic_store(&fault,true);return;}
        selected_copy=2u;selected_channel=controller_plan.channel[2];
        ++attempt;object=0;
        for(unsigned i=0;i<8u;++i)program[i]=0;
        removal=UINT32_MAX;frames=alarms=stops=last_status=packet_ends=0;
        copied=packets=bad=0;
        atomic_store(&published,false);atomic_store(&eof,false);atomic_store(&retired,false);
    }
#endif
}
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_acl_controller_stream_cancel_idle(void)
{
    if(!timer || object || atomic_load(&published) || atomic_load(&fault))return false;
    portENTER_CRITICAL(&mux);
    bool absent=true;
    for(unsigned i=0;i<16u && absent;++i)
        if(Q8(16u*i+12u) && word(sch_prog_env+16u*i,4)==(uintptr_t)frame)absent=false;
    portEXIT_CRITICAL(&mux);
    if(!absent)return false;
    bool clean=gptimer_set_alarm_action(timer,NULL)==ESP_OK && gptimer_stop(timer)==ESP_OK &&
        gptimer_disable(timer)==ESP_OK && gptimer_del_timer(timer)==ESP_OK;
    if(clean)timer=NULL;
    return clean;
}
#endif
bool c3_acl_controller_rx_cleanup(void)
{
    if(!atomic_load_explicit(&retired,memory_order_acquire) || atomic_load(&fault))return false;
    return gptimer_set_alarm_action(timer,NULL)==ESP_OK && gptimer_stop(timer)==ESP_OK &&
        gptimer_disable(timer)==ESP_OK && gptimer_del_timer(timer)==ESP_OK;
}
typedef struct {
    unsigned published,eof,retired,fault,packets,bad,copied;
    uint32_t frames,status,removal,alarms,stops,attempt,aa;
    uint64_t payload_count;
    uint16_t event,words[10];
    uint8_t bis,copy,channel,data[200];
} rx_report_t;
#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED && !C3_CIS_RE_ACL_CONTROLLER_STREAM
/* Owner task produces, logger consumes. Seven bounded events; no callback
 * copies or UART work added. Full ring prevents rearm rather than losing data. */
#define RX_REPORTS 8u
static rx_report_t reports[RX_REPORTS];
static atomic_uint report_write,report_read;
#else
static rx_report_t report_scratch;
#endif
static bool snapshot(rx_report_t *v)
{
    if(atomic_load_explicit(&logged,memory_order_acquire) ||
       (!atomic_load_explicit(&retired,memory_order_acquire) && !atomic_load(&fault)))return false;
    portENTER_CRITICAL(&mux);
    v->published=atomic_load(&published);v->eof=atomic_load(&eof);
    v->retired=atomic_load(&retired);v->fault=atomic_load(&fault);
    v->frames=frames;v->status=last_status;v->removal=removal;
    v->alarms=alarms;v->stops=stops;v->attempt=attempt;
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    v->packets=packets;v->bad=bad;v->copied=copied;
    v->event=controller_plan.event_counter;v->payload_count=controller_plan.payload_count;
    v->aa=controller_plan.access_address;v->bis=controller_plan.bis_index;
    v->copy=selected_copy+1u;v->channel=selected_channel;
#endif
    portEXIT_CRITICAL(&mux);
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    /* Clean retirement makes these immutable until the owner acknowledges.
     * Fault evidence never authorizes rearm; do not read a live packet buffer. */
    if(v->retired && !v->fault) {
        for(unsigned i=0;i<v->copied;++i)v->data[i]=payload[i];
        for(unsigned i=0;i<10u;++i)v->words[i]=packet_words[i];
    }
#endif
    return true;
}
static void log_report(const rx_report_t *v)
{
    ESP_LOGI("c3_acl_ctrl_rx","published=%u EOF=%u retired=%u fault=%u frames=%" PRIu32
        " last_status=%" PRIu32 " removal=%" PRIu32 " alarms=%" PRIu32 " stops=%" PRIu32,
        v->published,v->eof,v->retired,v->fault,v->frames,v->status,v->removal,v->alarms,v->stops);
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    ESP_LOGI("c3_acl_ctrl_rx","packets=%u bad=%u copied=%u event=%u payload_count=%" PRIu64 " AA=%08" PRIx32 " copy=%u channel=%u",
        v->packets,v->bad,v->copied,v->event,v->payload_count,v->aa,v->copy,v->channel);
    ESP_LOGI("c3_acl_ctrl_rx","identity bis=%u attempt=%" PRIu32,v->bis,v->attempt);
    if(v->retired && !v->fault && v->copied) {
        ESP_LOG_BUFFER_HEX("c3_acl_ctrl_rx",v->data,v->copied);
        ESP_LOG_BUFFER_HEX("c3_acl_ctrl_rx",v->words,sizeof v->words);
    }
#endif
}
void c3_acl_controller_rx_drain(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    bool done_clean;
    if(!stream_gap_logged && c3_acl_controller_stream_done(&done_clean)) {
        stream_gap_logged=true;
        ESP_LOGI("c3_acl_ctrl_gap","records=%u dropped=%u",stream_gap_count,stream_gap_dropped);
        for(unsigned n=0;n<stream_gap_count;++n)
            ESP_LOGI("c3_acl_ctrl_gap","bis=%u first=%" PRIu64 " last=%" PRIu64 " resumed_copy=%u",
                stream_gaps[n].bis,stream_gaps[n].first,stream_gaps[n].last,stream_gaps[n].copy);
    }
    ESP_LOGI("c3_acl_ctrl_stream","events=%u good=%u/%u missing=%u/%u stopped=%u",
        atomic_load(&stream_events),atomic_load(&stream_packets[0]),atomic_load(&stream_packets[1]),
        atomic_load(&stream_missing[0]),atomic_load(&stream_missing[1]),atomic_load(&stream_done));
    ESP_LOGI("c3_acl_ctrl_stream","packet_end_requests=%u",atomic_load(&stream_packet_ends));
    ESP_LOGI("c3_acl_ctrl_stream","copies good=%u/%u/%u missing=%u/%u/%u",
        atomic_load(&stream_copy_good[0]),atomic_load(&stream_copy_good[1]),atomic_load(&stream_copy_good[2]),
        atomic_load(&stream_copy_miss[0]),atomic_load(&stream_copy_miss[1]),atomic_load(&stream_copy_miss[2]));
#elif C3_CIS_RE_ACL_CONTROLLER_BUFFERED
    unsigned r=atomic_load_explicit(&report_read,memory_order_relaxed);
    unsigned w=atomic_load_explicit(&report_write,memory_order_acquire);
    while(r!=w) {
        log_report(&reports[r%RX_REPORTS]);
        atomic_store_explicit(&report_read,++r,memory_order_release);
    }
#else
    if(!snapshot(&report_scratch))return;
    log_report(&report_scratch);
    atomic_store_explicit(&logged,true,memory_order_release);
#endif
}

#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
bool c3_acl_controller_rx_reported(void)
{
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    if(!atomic_load_explicit(&logged,memory_order_acquire)) {
        if(!snapshot(&report_scratch))return false;
        const rx_report_t *v=&report_scratch;
        if(!v->retired || v->fault || v->bis<1u || v->bis>2u)return false;
        bool good=v->copied==100u && !v->bad;
        if(good) {
            unsigned b=v->bis-1u;
            uint64_t distance=(v->payload_count+(UINT64_C(1)<<39)-previous_payload[b])&((UINT64_C(1)<<39)-1u);
            if(C3_CIS_RE_ACL_STREAM_RECOVERY && have_previous[b] && distance>1u && distance<(UINT64_C(1)<<38)) {
                if(stream_gap_count<32u) {
                    unsigned n=stream_gap_count++;
                    stream_gaps[n].first=(previous_payload[b]+1u)&((UINT64_C(1)<<39)-1u);
                    stream_gaps[n].last=(v->payload_count-1u)&((UINT64_C(1)<<39)-1u);
                    stream_gaps[n].bis=v->bis;stream_gaps[n].copy=v->copy;
                } else ++stream_gap_dropped;
            }
            atomic_store_explicit(&last_good_tick,(unsigned)xTaskGetTickCount(),memory_order_release);
            atomic_fetch_add(&stream_packets[b],1u);
        }
        else atomic_fetch_add(&stream_missing[v->bis-1u],1u);
        atomic_fetch_add(good?&stream_copy_good[v->copy-1u]:&stream_copy_miss[v->copy-1u],1u);
#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
        ESP_LOGI("c3_acl_ctrl_pair","first_RX retired=%u packets=%" PRIu32 " suppressed=%" PRIu32
            " alarms=%" PRIu32 " stops=%" PRIu32 " switched=%u",
            pair_first_retired,pair_first_packets,pair_first_suppressed,pair_first_alarms,pair_first_stops,!pair_channel.ready);
#endif
        ESP_LOGI("c3_acl_ctrl_pair","RX bis=%u copy=%u payload=%" PRIu64 " good=%u bytes=%u",
            v->bis,v->copy,v->payload_count,good,v->copied);
        if(good)ESP_LOG_BUFFER_HEX("c3_acl_ctrl_pair",v->data,v->copied);
#endif
        atomic_fetch_add(&stream_events,1u);
        atomic_fetch_add(&stream_packet_ends,packet_ends);
        if(stream_sink && !stream_sink(v->bis,v->payload_count,good?v->data:NULL,good?100u:0u,stream_context))
            atomic_store(&stream_stop,true);
        atomic_store_explicit(&logged,true,memory_order_release);
    }
#elif C3_CIS_RE_ACL_CONTROLLER_BUFFERED
    if(!atomic_load_explicit(&logged,memory_order_acquire)) {
        unsigned w=atomic_load_explicit(&report_write,memory_order_relaxed);
        unsigned r=atomic_load_explicit(&report_read,memory_order_acquire);
        if(w-r==RX_REPORTS || !snapshot(&reports[w%RX_REPORTS]))return false;
        atomic_store_explicit(&report_write,w+1u,memory_order_release);
        atomic_store_explicit(&logged,true,memory_order_release);
    }
#endif
    return atomic_load_explicit(&logged,memory_order_acquire);
}
#if C3_CIS_RE_ACL_CONTROLLER_RECYCLE
bool c3_acl_controller_rx_node_absent(uintptr_t candidate)
{
    if(!candidate || !atomic_load_explicit(&retired,memory_order_acquire) || atomic_load(&fault))return false;
    portENTER_CRITICAL(&mux);
    bool absent=word(sch_arb_env,0)!=candidate && word(sch_arb_env,8)!=candidate &&
        word(sch_arb_env,12)!=candidate;
    for(unsigned i=0;i<16u && absent;++i)
        if(Q8(16u*i+12u) && word(sch_prog_env+16u*i,4)==program[0])absent=false;
    portEXIT_CRITICAL(&mux);return absent;
}
#endif
bool c3_acl_controller_rx_rearm(void)
{
    if(!c3_acl_controller_rx_reported() || !atomic_load_explicit(&retired,memory_order_acquire) ||
       atomic_load(&fault) || !timer || gptimer_set_alarm_action(timer,NULL)!=ESP_OK)return false;
    portENTER_CRITICAL(&mux);
    bool absent=object && word(sch_arb_env,0)!=object && word(sch_arb_env,8)!=object &&
        word(sch_arb_env,12)!=object && (alarms==1u || (C3_CIS_RE_ACL_STREAM_EARLY_END && packet_ends==1u));
    for(unsigned i=0;i<16u && absent;++i)
        if(Q8(16u*i+12u) && word(sch_prog_env+16u*i,4)==program[0])absent=false;
    bool observed=false;
    if(absent) {
        observed=observe_phase();
        unsigned bis=controller_plan.bis_index-1u;
        /* A miss leaves later copies eligible; successful delivery suppresses
         * every remaining copy for this BIS/payload counter. */
#if C3_CIS_RE_ACL_STREAM_RECOVERY
        if(copied==100u && !bad)
#endif
        {previous_payload[bis]=controller_plan.payload_count;have_previous[bis]=true;}
#if C3_CIS_RE_ACL_CONTROLLER_STEREO
        next_bis=controller_plan.bis_index==1u?2u:1u;
#endif
        ++attempt;object=0;
        for(unsigned i=0;i<8u;++i)program[i]=0;
        removal=UINT32_MAX;frames=alarms=stops=last_status=packet_ends=0;
        copied=packets=bad=0;
        atomic_store(&published,false);atomic_store(&eof,false);atomic_store(&retired,false);
        atomic_store_explicit(&logged,false,memory_order_release);
    } else atomic_store(&fault,true);
    portEXIT_CRITICAL(&mux);
#if !C3_CIS_RE_ACL_CONTROLLER_STREAM
    ESP_LOGI("c3_acl_ctrl_clock","observed=%u error_hus=%" PRId32 " correction_hus=%" PRId32
        " accepted=%" PRIu32 " rejected=%" PRIu32,
        observed,last_phase_error,(int32_t)phase_clock.correction_hus,phase_clock.accepted,phase_clock.rejected);
#else
    (void)observed;
#endif
    return absent;
}
#endif
