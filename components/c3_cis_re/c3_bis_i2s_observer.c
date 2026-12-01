#include "c3_bis_i2s_observer.h"
#include "c3_bis_playout_model.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_attr.h"
#include <stdatomic.h>
#include <stdint.h>
#ifndef C3_CIS_RE_LEAN_BUILD
#define C3_CIS_RE_LEAN_BUILD 0
#endif
#define EVENTS (C3_CIS_RE_LEAN_BUILD ? 16u : 32u)
/* Multi-producer record publication is serialized briefly. The ISR only
 * publishes EOF; all ownership/model processing runs in the output task. */
typedef struct {
    c3_bis_pcm_tag_t frame;
    uintptr_t buffer;
    uint64_t sample;
    uint32_t ticket,generation,offset,count,local_us;
    uint8_t type;
    bool timed;
} observation_t;
static observation_t events[EVENTS];
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static unsigned head,tail;
static bool overflow;
static c3_playout_dma_model_t model;
static uintptr_t buffers[C3_PLAYOUT_DMA_MAX];
static unsigned used;
static c3_bis_pcm_tag_t frames[C3_PLAYOUT_DMA_MAX];
static c3_bis_i2s_completion_cb_t completion_cb;
static void *completion_context;
void c3_bis_i2s_observer_bind(c3_bis_i2s_completion_cb_t cb,void *context)
{ completion_cb=cb;completion_context=context; }
static void *channel;
static const void *source;
static size_t source_bytes;
static c3_bis_pcm_tag_t source_tag;
static TaskHandle_t owner;
static uint32_t serial,matched;
static struct { uint32_t ticket,epoch,generation;unsigned slot,offset,count;uint64_t sample; } pending;
static void IRAM_ATTR record(observation_t r,bool isr)
{
    if(isr) { portENTER_CRITICAL_ISR(&mux); } else { portENTER_CRITICAL(&mux); }
    if(head-tail<EVENTS)events[head++%EVENTS]=r;else overflow=true;
    if(isr) { portEXIT_CRITICAL_ISR(&mux); } else { portEXIT_CRITICAL(&mux); }
}
static unsigned slot_for(uintptr_t buffer)
{
    unsigned i=0;while(i<used && buffers[i]!=buffer)++i;
    if(i==used && used<model.slots)buffers[used++]=buffer;
    return i;
}
void c3_bis_i2s_observer_init(void *c,uint32_t gen,unsigned count,unsigned block)
{
    /* Disabled channel and parked writer: no event producer is active. */
    channel=c;used=0;source=NULL;owner=NULL;pending.ticket=0;
    head=tail=0;overflow=false;matched=0;completion_cb=NULL;completion_context=NULL;
    (void)c3_playout_dma_init(&model,gen,count,block);
}
void c3_bis_i2s_observer_write(const void *pcm,size_t bytes,const c3_bis_pcm_tag_t *tag)
{ source=pcm;source_bytes=bytes;source_tag=*tag;owner=xTaskGetCurrentTaskHandle(); }
void c3_bis_i2s_observer_write_end(void) { source=NULL;owner=NULL; }
uint32_t c3_i2s_copy_begin(void *c,void *buffer,size_t off,const void *src,size_t count)
{
    if(c!=channel)return 0;
    uintptr_t start=(uintptr_t)source,ptr=(uintptr_t)src;
    observation_t r={.type=1,.buffer=(uintptr_t)buffer,.generation=model.generation};
    if(source && owner==xTaskGetCurrentTaskHandle() && ptr>=start && ptr-start<=source_bytes &&
       count<=source_bytes-(ptr-start) && !((off|count|(ptr-start))%4) && count &&
       serial!=UINT32_MAX && source_tag.first_sample<=UINT64_MAX-(ptr-start)/4u) {
        r.ticket=++serial;r.generation=source_tag.generation;
        r.offset=off/4;r.count=count/4;r.sample=source_tag.first_sample+(ptr-start)/4;
        r.timed=source_tag.timed;r.frame=source_tag;
    }
    record(r,false);return r.ticket;
}
void c3_i2s_copy_end(uint32_t ticket)
{ if(ticket)record((observation_t){.type=2,.ticket=ticket},false); }
void IRAM_ATTR c3_bis_i2s_observer_eof(void *buffer,size_t bytes,uint32_t local_us)
{ record((observation_t){.type=3,.buffer=(uintptr_t)buffer,.count=bytes/4,
    .generation=model.generation,.local_us=local_us,.timed=bytes%4==0},true); }
uint32_t c3_bis_i2s_observer_drain(void)
{
    for(;;) {
        observation_t r;
        portENTER_CRITICAL(&mux);
        bool fault=overflow,available=head!=tail;
        if(available)r=events[tail++%EVENTS];
        portEXIT_CRITICAL(&mux);
        if(!available)break;
        if(fault) { pending.ticket=0;continue; } /* fail closed until session reset */
        if(r.type==2) {
            if(r.ticket==pending.ticket) {
                (void)c3_playout_dma_commit(&model,pending.slot,pending.generation,pending.epoch,
                    pending.offset,pending.count,pending.sample);
                pending.ticket=0;
            }
            continue;
        }
        unsigned i=slot_for(r.buffer);
        if(i>=model.slots || !r.buffer)continue;
        if(r.type==3) {
            uint64_t first;
            if(c3_playout_dma_eof(&model,r.generation,i,&first) && r.timed && r.count==model.block_samples) {
                ++matched;
                if(completion_cb) {
                    const c3_bis_i2s_completion_t result={.frame=frames[i],.block_first_sample=first,
                        .generation=r.generation,.samples=r.count,.local_us=r.local_us};
                    completion_cb(&result,completion_context);
                }
            }
        } else {
            uint32_t epoch;
            pending.ticket=0;
            if(!r.timed || !r.ticket || r.generation!=model.generation ||
               model.slot[i].filled!=r.offset || !c3_playout_dma_lease(&model,i,&epoch)) {
                model.slot[i].known=false;model.slot[i].leased=false;
            } else {
                if(!r.offset)frames[i]=r.frame;
                else frames[i].plc=frames[i].plc || r.frame.plc;
                pending.ticket=r.ticket;pending.epoch=epoch;pending.generation=r.generation;
                pending.slot=i;pending.offset=r.offset;pending.count=r.count;pending.sample=r.sample;
            }
        }
    }
    return matched;
}

bool c3_bis_i2s_observer_faulted(void)
{
    portENTER_CRITICAL(&mux);bool fault=overflow;portEXIT_CRITICAL(&mux);return fault;
}
