#include "c3_radio_jobs.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    c3_radio_jobs_t pool = {0};
    const c3_radio_job_spec_t specs[2] = {
        {.coarse=100,.fine=0,.bis_counter=42,.activity=1,.subevent=0,.channel=12},
        {.coarse=105,.fine=131,.bis_counter=42,.activity=2,.subevent=2,.channel=25}
    };
    assert(c3_radio_jobs_reusable(&pool));
    assert(c3_radio_jobs_prepare(&pool, specs));
    uint32_t first=pool.jobs[0].token, third=pool.jobs[1].token;
    assert(c3_radio_jobs_queued(&pool,first));
    assert(c3_radio_jobs_queued(&pool,third));
    assert(!c3_radio_jobs_native_retired(&pool,first,true));
    c3_radio_job_action_t action;
    assert(c3_radio_jobs_frame(&pool,first,0,&action));
    assert(c3_radio_jobs_released(&pool,first,true));
    assert(!c3_radio_jobs_reusable(&pool));
    assert(!c3_radio_jobs_prepare(&pool,specs));
    assert(c3_radio_jobs_frame(&pool,third,4,&action));
    assert(c3_radio_jobs_released(&pool,third,true));
    /* Both callbacks finished, but both native entries still own backing. */
    assert(!c3_radio_jobs_reusable(&pool));
    assert(!c3_radio_jobs_prepare(&pool,specs));
    assert(!c3_radio_jobs_native_retired(&pool,third,false));
    assert(c3_radio_jobs_native_retired(&pool,third,true));
    assert(!c3_radio_jobs_reusable(&pool));
    assert(!c3_radio_jobs_native_retired(&pool,third,true));
    assert(c3_radio_jobs_native_retired(&pool,first,true));
    assert(c3_radio_jobs_reusable(&pool));
    assert(c3_radio_jobs_prepare(&pool,specs));
    assert(!c3_radio_jobs_native_retired(&pool,first,true));
    assert(c3_radio_jobs_discard_prepared(&pool,pool.jobs[0].token));
    assert(c3_radio_jobs_publication_begin(&pool,pool.jobs[1].token));
    assert(!c3_radio_jobs_native_retired(&pool,pool.jobs[1].token,true));
    assert(!c3_radio_jobs_reusable(&pool));
    assert(!c3_radio_jobs_prepare(&pool,specs));
    puts("radio group/native retirement tests PASS");
}
