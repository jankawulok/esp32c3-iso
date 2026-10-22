#include "c3_acl_controller_rx.h"
#include "c3_acl_epoch.h"
#include "c3_rx_param_probe.h"
#include "c3_rx_deadline.h"
#include "c3_queue_retirement.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <inttypes.h>
/* Same eight-word descriptor and queue offsets as c3_acl_bis_single.
 * This is not a new native structure declaration. */
extern uint8_t sch_arb_env[],sch_prog_env[];
extern uintptr_t __real_r_sch_prog_push(uintptr_t);
#define TOKEN 0x531101u
#define Q8(n) (*(volatile uint8_t *)(sch_prog_env+(n)))
static DRAM_ATTR uint32_t program[8];
static DRAM_ATTR uintptr_t object;
static DRAM_ATTR atomic_bool published,eof,retired,fault;
static gptimer_handle_t timer;
static DRAM_ATTR portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR unsigned pop_slot,pop_count,pop_producer,pop_valid;
static DRAM_ATTR uint32_t removal=UINT32_MAX,frames,alarms,stops,last_status;
static bool logged;
static uint32_t IRAM_ATTR word(const uint8_t *p,unsigned n)
{ return *(volatile const uint32_t *)(p+n); }
static bool IRAM_ATTR owned(void)
{
    unsigned i=Q8(256),n=Q8(258);
    return atomic_load(&published) && i<16u && n && n<=16u && Q8(16u*i+12u) &&
        word(sch_prog_env+16u*i,4)==program[0] && word(sch_prog_env+16u*i,8)==TOKEN;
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
    if(token!=TOKEN || !owned() || word(sch_arb_env,8)!=object || status>1u) {
        /* Unexpected RX/error callbacks are retained for analysis, never freed
         * using an assumed descriptor owner. This unmatched-source test expects EOF. */
        atomic_store(&fault,true);goto out;
    }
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
    program[2]=word((const uint8_t *)node,8);program[3]=2000u;program[4]=TOKEN;
    ((uint8_t *)program)[20]=5;((uint8_t *)program)[23]=15;
    ((uint8_t *)program)[24]=2;((uint8_t *)program)[26]=1;
    c3_acl_epoch_transition_begin();
    (void)__real_r_sch_prog_push((uintptr_t)program);
    c3_acl_epoch_transition_end();
    if(!Q8(slot*16u+12u) || word(sch_prog_env+slot*16u,4)!=program[0] ||
       word(sch_prog_env+slot*16u,8)!=TOKEN){atomic_store(&fault,true);return false;}
    atomic_store_explicit(&published,true,memory_order_release);
    uint32_t c,f,delay;uint64_t count;c3_rx_param_probe_time(&c,&f);
    if(!c3_rx_deadline_delay_us(c,f,program[1],program[2],900u,&delay) ||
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
}
bool c3_acl_controller_rx_cleanup(void)
{
    if(!atomic_load_explicit(&retired,memory_order_acquire) || atomic_load(&fault))return false;
    return gptimer_set_alarm_action(timer,NULL)==ESP_OK && gptimer_stop(timer)==ESP_OK &&
        gptimer_disable(timer)==ESP_OK && gptimer_del_timer(timer)==ESP_OK;
}
void c3_acl_controller_rx_drain(void)
{
    if(logged || (!atomic_load(&retired) && !atomic_load(&fault)))return;
    /* Compact task snapshot: fault paths may still have a later deadline/EOF. */
    portENTER_CRITICAL(&mux);
    unsigned p=atomic_load(&published),e=atomic_load(&eof),r=atomic_load(&retired),f=atomic_load(&fault);
    uint32_t n=frames,status=last_status,rc=removal,a=alarms,s=stops;
    portEXIT_CRITICAL(&mux);
    ESP_LOGI("c3_acl_ctrl_rx","published=%u EOF=%u retired=%u fault=%u frames=%" PRIu32
        " last_status=%" PRIu32 " removal=%" PRIu32 " alarms=%" PRIu32 " stops=%" PRIu32,
        p,e,r,f,n,status,rc,a,s);
    logged=true;
}
