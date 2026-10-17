#include "c3_task_handoff.h"
#include "task_handoff_host.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
uintptr_t btdm_ol_task_env[3];
static unsigned registers,posts,loggers;
static bool isr;
static int task;
int xPortInIsrContext(void){return isr;}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return &task;}
void vTaskDelay(TickType_t ticks){(void)ticks;assert(0);}
void test_reacquire_log(const char *format,...){(void)format;}
TaskHandle_t xTaskCreateStatic(void (*fn)(void *),const char *name,uint32_t depth,
    void *arg,unsigned priority,StackType_t *stack,StaticTask_t *tcb)
{assert(fn && name && depth==768 && !arg && priority==1 && stack && tcb);loggers++;return tcb;}
int btdm_vnd_offload_task_register(uint32_t signal,void (*fn)(void *))
{assert(signal==1 && fn && !btdm_ol_task_env[1]);registers++;btdm_ol_task_env[1]=(uintptr_t)fn;return 0;}
int r_btdm_vnd_offload_post(uint32_t signal,void *param)
{assert(signal==1 && btdm_ol_task_env[1]);posts++;((void (*)(void *))btdm_ol_task_env[1])(param);return 0;}
int main(int argc,char **argv)
{
    assert(argc==2);btdm_ol_task_env[0]=0x11223344;
    btdm_ol_task_env[2]=0x55667788;
    if(!strcmp(argv[1],"occupied"))btdm_ol_task_env[1]=0x12345678;
    if(!strcmp(argv[1],"isr"))isr=true;
    c3_task_handoff_probe_start();
    if(isr || !strcmp(argv[1],"occupied")) {
        assert(!registers && !posts && !loggers && !c3_task_handoff_probe_task_handle());
        assert(btdm_ol_task_env[1]==(isr?0:0x12345678));
    } else {
        assert(registers==1 && posts==1 && loggers==1);
        assert(c3_task_handoff_probe_task_handle()==(uint32_t)(uintptr_t)&task);
        uintptr_t installed=btdm_ol_task_env[1];
        c3_task_handoff_probe_start();
        assert(registers==1 && posts==1 && loggers==1 && btdm_ol_task_env[1]==installed);
    }
    assert(btdm_ol_task_env[0]==0x11223344 && btdm_ol_task_env[2]==0x55667788);
    puts("task handoff owner guard: PASS (no controller)");
}
