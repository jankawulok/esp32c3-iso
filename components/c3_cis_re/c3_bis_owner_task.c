#include "c3_bis_owner_task.h"
#include "c3_bis_receiver.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
static StaticTask_t tcb;
static StackType_t stack[4096/sizeof(StackType_t)];
static atomic_uint state;
static bool (*run_entry)(void *);
static void *run_context;
static void run(void *unused)
{
    (void)unused;
    atomic_store_explicit(&state,C3_BIS_OWNER_TASK_RUNNING,memory_order_release);
    bool clean=run_entry(run_context);
    atomic_store_explicit(&state,clean ? C3_BIS_OWNER_TASK_CLEAN :
        C3_BIS_OWNER_TASK_FAILED,memory_order_release);
    /* Keep static state/stack available for failure inspection. Never resume
     * a returned entry or implicitly reset controller ownership. */
    for (;;) vTaskSuspend(NULL);
}
bool c3_bis_owner_task_start(bool (*entry)(void *),void *context,uint32_t priority)
{
    if(!entry || priority>=configMAX_PRIORITIES || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_IDLE) return false;
    unsigned expected=C3_BIS_OWNER_TASK_IDLE;
    if(!atomic_compare_exchange_strong_explicit(&state,&expected,
        C3_BIS_OWNER_TASK_STARTING,memory_order_acq_rel,memory_order_acquire)) return false;
    run_entry=entry;run_context=context;
    if(!xTaskCreateStatic(run,"c3_bis_owner",sizeof(stack),NULL,priority,stack,&tcb)) {
        atomic_store_explicit(&state,C3_BIS_OWNER_TASK_FAILED,memory_order_release);
        return false;
    }
    return true;
}
c3_bis_owner_task_state_t c3_bis_owner_task_state(void)
{
    return (c3_bis_owner_task_state_t)atomic_load_explicit(&state,memory_order_acquire);
}
