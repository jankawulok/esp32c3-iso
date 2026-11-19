#pragma once
#include "c3_bis_pcm_tracking.h"
#include <stddef.h>
/* Internal task/ISR observation boundary, enabled only in the audited build. */
void c3_bis_i2s_observer_init(void *channel,uint32_t generation,unsigned descriptors,unsigned block_samples);
void c3_bis_i2s_observer_write(const void *pcm,size_t bytes,const c3_bis_pcm_tag_t *tag);
void c3_bis_i2s_observer_write_end(void);
typedef struct {
    c3_bis_pcm_tag_t frame;
    uint64_t block_first_sample;
    uint32_t generation,samples,local_us;
} c3_bis_i2s_completion_t;
typedef void (*c3_bis_i2s_completion_cb_t)(const c3_bis_i2s_completion_t *,void *);
void c3_bis_i2s_observer_bind(c3_bis_i2s_completion_cb_t,void *);
void c3_bis_i2s_observer_eof(void *buffer,size_t bytes,uint32_t local_us);
uint32_t c3_bis_i2s_observer_drain(void); /* output task only */

bool c3_bis_i2s_observer_faulted(void); /* task-only, sticky until session reset */
