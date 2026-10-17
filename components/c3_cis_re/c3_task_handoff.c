#include "c3_task_handoff.h"

#include <stdatomic.h>
#include <stdint.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
#include "c3_allocator_observer.h"
#endif

#if CONFIG_C3_CIS_RE_TASK_HANDOFF_PROBE && CONFIG_ESP_COEX_ENABLED
#error "C3 task handoff signal 1 conflicts with controller coexistence ownership"
#endif

#if CONFIG_C3_CIS_RE_TASK_HANDOFF_PROBE

/* These declarations match the ESP-IDF v6.1 C3 controller source in bt.c. */
typedef void (*btdm_vnd_ol_task_func_t)(void *param);
extern int btdm_vnd_offload_task_register(uint32_t signal,
                                          btdm_vnd_ol_task_func_t function);
extern int r_btdm_vnd_offload_post(uint32_t signal, void *param);

enum {
    /* Signal0 is wakeup; signal1 can be coex_schm_process. This legacy
     * diagnostic is excluded with coex and must also verify slot1 unclaimed. */
    C3_PROBE_SIGNAL = 1,
};
#define C3_PROBE_TOKEN UINT32_C(0xc315a701)
#define C3_CANCEL_TOKEN UINT32_C(0xc315a702)

/* task.o register/process index this raw callback table by signal*4.
 * First two pointer words are instruction/relocation-backed; remaining bytes
 * are deliberately not declared or interpreted as a controller structure. */
extern uintptr_t btdm_ol_task_env[];
static portMUX_TYPE s_register_mux=portMUX_INITIALIZER_UNLOCKED;
static bool s_registered;
static const char *TAG = "c3_task_handoff";
static atomic_uint s_callback_count;
static atomic_uint s_callback_token;
static atomic_uint s_callback_task;
static atomic_uint s_callback_isr;
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
static atomic_uint s_cancel_pending;
static atomic_uint s_cancel_index;
static atomic_uint s_abort_requested;
#endif
static atomic_uint s_cancel_generation;
static atomic_uint s_cancel_result;
static StaticTask_t s_logger_tcb;
static StackType_t s_logger_stack[768];

/* Runs in controller vendor-offload context. Normally publishes only; the
 * opt-in fixed-record diagnostic also performs its bounded no-queue test. */
static void controller_task_callback(void *param)
{
#if CONFIG_C3_CIS_RE_FIXED_RECORD_SELFTEST
    if ((uintptr_t)param == C3_PROBE_TOKEN &&
        atomic_load_explicit(&s_callback_count, memory_order_acquire) == 0u) {
        c3_allocator_fixed_record_selftest();
    }
#endif
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
    if ((uintptr_t)param == C3_CANCEL_TOKEN &&
        atomic_load_explicit(&s_cancel_pending, memory_order_acquire) == 1u) {
        uint32_t generation = atomic_load_explicit(&s_cancel_generation, memory_order_acquire);
        uint32_t index = atomic_load_explicit(&s_cancel_index, memory_order_relaxed);
        bool cancelled = atomic_load_explicit(&s_abort_requested, memory_order_relaxed)
            ? c3_allocator_native_abort_acl(index, generation)
            : c3_allocator_native_cancel_pending(index, generation);
        atomic_store_explicit(&s_cancel_result, cancelled ? 1u : 2u, memory_order_release);
        atomic_store_explicit(&s_cancel_pending, 0u, memory_order_release);
    }
#endif
    atomic_store_explicit(&s_callback_task,
                          (uint32_t)(uintptr_t)xTaskGetCurrentTaskHandle(),
                          memory_order_relaxed);
    atomic_store_explicit(&s_callback_isr, (uint32_t)xPortInIsrContext(),
                          memory_order_relaxed);
    atomic_store_explicit(&s_callback_token, (uint32_t)(uintptr_t)param,
                          memory_order_relaxed);
    atomic_fetch_add_explicit(&s_callback_count, 1u, memory_order_release);
}

static void logger_task(void *arg)
{
    uint32_t reported = 0u;
    (void)arg;

    for (;;) {
        uint32_t count = atomic_load_explicit(&s_callback_count,
                                              memory_order_acquire);
        if (count != reported) {
            uint32_t token = atomic_load_explicit(&s_callback_token,
                                                  memory_order_relaxed);
            ESP_LOGI(TAG, "controller-task callback count=%u token=0x%08x task=0x%08x isr=%u",
                     (unsigned)count, (unsigned)token,
                     (unsigned)atomic_load_explicit(&s_callback_task, memory_order_relaxed),
                     (unsigned)atomic_load_explicit(&s_callback_isr, memory_order_relaxed));
            reported = count;
            if (token == C3_CANCEL_TOKEN) {
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
                ESP_LOGI(TAG, "record command abort_acl=%u",
                         (unsigned)atomic_load_explicit(&s_abort_requested, memory_order_relaxed));
#endif
                ESP_LOGI(TAG, "pending cancellation result=%u generation=%u",
                         (unsigned)atomic_load_explicit(&s_cancel_result, memory_order_acquire),
                         (unsigned)atomic_load_explicit(&s_cancel_generation, memory_order_relaxed));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void c3_task_handoff_probe_start(void)
{
    int register_status;
    int post_status = -1;

    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return;
    /* The recovered register body is one bounded pointer store, no OS wait.
     * Single-core critical section prevents a concurrent register between our
     * read and that store. Never replace an existing callback, including ours. */
    portENTER_CRITICAL(&s_register_mux);
    if(s_registered || ((volatile uintptr_t *)btdm_ol_task_env)[C3_PROBE_SIGNAL]) {
        portEXIT_CRITICAL(&s_register_mux);
        ESP_LOGW(TAG,"signal1 already owned; diagnostic registration refused");
        return;
    }
    register_status = btdm_vnd_offload_task_register(C3_PROBE_SIGNAL,controller_task_callback);
    s_registered=register_status==0;
    portEXIT_CRITICAL(&s_register_mux);
    if (register_status == 0) {
        (void)xTaskCreateStatic(logger_task, "c3_handoff_log", 768, NULL,
                                tskIDLE_PRIORITY + 1, s_logger_stack, &s_logger_tcb);
        post_status = r_btdm_vnd_offload_post(
            C3_PROBE_SIGNAL, (void *)(uintptr_t)C3_PROBE_TOKEN);
    }
    ESP_LOGI(TAG, "signal=%u register_status=%d post_status=%d",
             C3_PROBE_SIGNAL, register_status, post_status);
}

uintptr_t c3_task_handoff_probe_task_handle(void)
{
    if (atomic_load_explicit(&s_callback_count, memory_order_acquire) == 0u) {
        return 0u;
    }
    return atomic_load_explicit(&s_callback_task, memory_order_relaxed);
}

static bool post_record_command(uint32_t index, uint32_t generation, bool abort_acl)
{
#if CONFIG_C3_CIS_RE_NATIVE_REJECT
    unsigned expected = 0u;
    if (xPortInIsrContext() || index >= 10u || generation == 0u ||
        c3_task_handoff_probe_task_handle() == 0u ||
        !atomic_compare_exchange_strong_explicit(&s_cancel_pending, &expected, 1u,
                                                memory_order_acq_rel, memory_order_relaxed)) return false;
    atomic_store_explicit(&s_cancel_index, index, memory_order_relaxed);
    atomic_store_explicit(&s_abort_requested, abort_acl, memory_order_relaxed);
    atomic_store_explicit(&s_cancel_generation, generation, memory_order_release);
    if (r_btdm_vnd_offload_post(C3_PROBE_SIGNAL,
                               (void *)(uintptr_t)C3_CANCEL_TOKEN) != 0) {
        atomic_store_explicit(&s_cancel_pending, 0u, memory_order_release);
        return false;
    }
    return true;
#else
    (void)index; (void)generation; (void)abort_acl;
    return false;
#endif
}

bool c3_task_handoff_cancel_pending(uint32_t index, uint32_t generation)
{
    return post_record_command(index, generation, false);
}

bool c3_task_handoff_abort_acl(uint32_t index, uint32_t generation)
{
    return post_record_command(index, generation, true);
}

#else

void c3_task_handoff_probe_start(void)
{
}

uintptr_t c3_task_handoff_probe_task_handle(void)
{
    return 0u;
}

bool c3_task_handoff_cancel_pending(uint32_t index, uint32_t generation)
{
    (void)index; (void)generation;
    return false;
}

bool c3_task_handoff_abort_acl(uint32_t index, uint32_t generation)
{
    (void)index; (void)generation;
    return false;
}

#endif
