#include "c3_radio_jobs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t word(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

int main(void)
{
    c3_radio_jobs_t pool = {0};
    c3_radio_job_spec_t first = {
        .coarse=0x0ffffffeu, .fine=600, .bis_counter=65535,
        .activity=1, .subevent=0, .channel=16
    };
    uint8_t images[2][C3_RADIO_PROGRAM_BYTES];
    memset(images, 0xa5, sizeof(images));
    c3_radio_jobs_t before = pool;
    uint8_t untouched[sizeof(images)];
    memcpy(untouched, images, sizeof(images));
    assert(!c3_radio_jobs_prepare_pair(&pool, &first, 3256, 37,
                                       0x40380000u, 3000, 5, images));
    assert(!c3_radio_jobs_prepare_pair(&pool, &first, 3256, 22,
                                       0x40380000u, 3257, 5, images));
    assert(!c3_radio_jobs_prepare_pair(&pool, &first, 18000, 22,
                                       0x40380000u, 3000, 5, images));
    assert(!c3_radio_jobs_prepare_pair(&pool, &first, 3256, 22,
                                       0, 3000, 5, images));
    assert(memcmp(&pool, &before, sizeof(pool)) == 0);
    assert(memcmp(images, untouched, sizeof(images)) == 0);

    assert(c3_radio_jobs_prepare_pair(&pool, &first, 3256, 22,
                                      0x40380000u, 3000, 5, images));
    assert(pool.jobs[0].state == C3_RADIO_JOB_PREPARED);
    assert(pool.jobs[1].state == C3_RADIO_JOB_PREPARED);
    assert(pool.jobs[1].spec.coarse == 4 && pool.jobs[1].spec.fine == 106);
    assert(pool.jobs[1].spec.bis_counter == 65535);
    assert(pool.jobs[1].spec.subevent == 2 && pool.jobs[1].spec.channel == 22);
    uint32_t first_token = pool.jobs[0].token, third_token = pool.jobs[1].token;
    assert(first_token != third_token && (first_token & 1u) == 0 && (third_token & 1u) == 1);
    assert(word(images[0] + 16) == first_token && word(images[1] + 16) == third_token);
    assert(word(images[1] + 4) == 4 && word(images[1] + 8) == 106);
    assert(images[0][24] == 1 && images[1][24] == 2);
    assert(word(images[0] + 12) == 3000 && word(images[1] + 12) == 3000);
    assert(c3_radio_jobs_queued(&pool, first_token));
    assert(c3_radio_jobs_queued(&pool, third_token));
    c3_radio_job_action_t action;
    assert(c3_radio_jobs_frame(&pool, first_token, 0, &action));
    assert(c3_radio_jobs_released(&pool, first_token, true));
    assert(c3_radio_jobs_native_retired(&pool, first_token, true));
    before = pool;
    memcpy(untouched, images, sizeof(images));
    /* First completion must not overwrite a still-queued third job. */
    assert(!c3_radio_jobs_prepare_pair(&pool, &first, 3256, 22,
                                       0x40380000u, 3000, 5, images));
    assert(memcmp(&pool, &before, sizeof(pool)) == 0);
    assert(memcmp(images, untouched, sizeof(images)) == 0);
    assert(c3_radio_jobs_frame(&pool, third_token, 2, &action));
    assert(action.subevent == 2 && action.activity == 2);
    assert(c3_radio_jobs_rx_claim(&pool, third_token, 9, 2));
    assert(c3_radio_jobs_frame(&pool, third_token, 0, &action));
    assert(!c3_radio_jobs_released(&pool, third_token, true));
    assert(c3_radio_jobs_rx_retired(&pool, third_token, 0));
    assert(c3_radio_jobs_released(&pool, third_token, true));
    assert(c3_radio_jobs_native_retired(&pool, third_token, true));
    first.activity = 2;
    first.bis_counter = 0;
    assert(c3_radio_jobs_prepare_pair(&pool, &first, 3256, 22,
                                      0x40380000u, 3000, 5, images));
    assert(images[0][24] == 2 && images[1][24] == 1);
    assert(!c3_radio_jobs_frame(&pool, first_token, 2, &action));
    assert(!c3_radio_jobs_frame(&pool, third_token, 0, &action));
    puts("radio pair preparation/wrap/ownership tests PASS");
    return 0;
}
