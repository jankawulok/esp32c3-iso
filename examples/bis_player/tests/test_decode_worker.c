/* Exercise the real worker with a host thread and notification substitute. */
#include "decode_worker.h"
#include "freertos/task.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond=PTHREAD_COND_INITIALIZER;
static unsigned notifications;
static atomic_bool released;
static unsigned decoded;
static bool mono;
static void (*entry)(void *);
int64_t esp_timer_get_time(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;}
void vTaskDelay(TickType_t ticks)
{struct timespec t={.tv_nsec=(long)ticks*1000000};nanosleep(&t,NULL);}
bool xPortInIsrContext(void){return false;}
static void *run(void *unused){(void)unused;entry(NULL);return NULL;}
TaskHandle_t xTaskCreateStatic(void (*fn)(void *),const char *name,unsigned bytes,
    void *arg,unsigned priority,StackType_t *stack,StaticTask_t *storage)
{
    assert(name && bytes==4096u && !arg && priority==SAMPLE_DECODE_TASK_PRIORITY && stack && storage);
    entry=fn;pthread_t thread;assert(!pthread_create(&thread,NULL,run,NULL));
    assert(!pthread_detach(thread));return storage;
}
unsigned ulTaskNotifyTake(int clear,unsigned ticks)
{
    assert(clear==pdTRUE && ticks==portMAX_DELAY);
    pthread_mutex_lock(&mutex);while(!notifications)pthread_cond_wait(&cond,&mutex);
    unsigned n=notifications;notifications=0;pthread_mutex_unlock(&mutex);return n;
}
void xTaskNotifyGive(TaskHandle_t task)
{assert(task);pthread_mutex_lock(&mutex);++notifications;pthread_cond_signal(&cond);pthread_mutex_unlock(&mutex);}
unsigned uxTaskGetStackHighWaterMark(TaskHandle_t task){assert(task);return 1024;}
static void decode(const c3_bis_receiver_frame_t *f,uint8_t channels)
{
    while(!atomic_load_explicit(&released,memory_order_acquire))vTaskDelay(1);
    assert(channels==(mono?1u:2u) && f[0].event_counter==decoded+1u);
    assert(f[0].presentation_hus==1001u+decoded && f[0].selected_subevent==2u);
    assert(f[0].valid && f[0].length==(mono?200u:100u) && f[0].payload[0]==decoded+1u && f[0].payload[f[0].length-1u]==decoded+1u);
    if(!mono)assert(!f[1].valid && !f[1].payload && !f[1].length);
    ++decoded;
}
int main(int argc,char **argv)
{
    assert(argc==2);bool overflow=!strcmp(argv[1],"overflow");mono=!strcmp(argv[1],"mono");
    assert(!sample_decode_finish() && !sample_decode_begin(NULL));
    assert(!sample_decode_can_accept());
    assert(sample_decode_begin(decode));assert(!sample_decode_begin(decode));
    assert(!sample_decode_offer(NULL,2u));
    uint8_t borrowed[200];
    for(unsigned i=1;i<=4u;i++) {
        memset(borrowed,(int)i,sizeof borrowed);
        c3_bis_receiver_frame_t f[2]={
            {.valid=true,.payload=borrowed,.length=mono?200u:100u,.event_counter=(uint16_t)i,
             .presentation_hus=1000u+i,.selected_subevent=2u},
            {.valid=false,.payload=borrowed,.length=100,.event_counter=(uint16_t)i}};
        assert(sample_decode_can_accept());
        assert(sample_decode_offer(f,mono?1u:2u));memset(borrowed,0xee,sizeof borrowed);
    }
    assert(!sample_decode_can_accept());
    if(overflow) {
        c3_bis_receiver_frame_t f={.valid=true,.payload=borrowed,.length=100};
        assert(!sample_decode_offer(&f,1u));
    }
    atomic_store_explicit(&released,true,memory_order_release);
    assert(sample_decode_finish()==!overflow);assert(decoded==4u);
    assert(!sample_decode_offer(NULL,1u));
    if(!overflow){assert(sample_decode_begin(decode));assert(sample_decode_finish());}
    printf("sample_decode %s: PASS\n",argv[1]);
}
