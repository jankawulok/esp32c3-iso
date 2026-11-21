#include "c3_radio_jobs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const uint8_t maps[3][7]={{1,2,3,4,5,6,7},{2,3,8,4,5,6,7},{1,3,4,5,6,7,8}};
    for(unsigned m=0;m<3;m++) {
        for(unsigned j=0;j<7;j++)assert(c3_radio_jobs_dual_activity(m+1,j)==maps[m][j]);
        assert(c3_radio_jobs_dual_activity(m+1,7)==0);
    }
    assert(c3_radio_jobs_dual_activity(0,0)==0);
    assert(c3_radio_jobs_dual_activity(4,0)==0);

    const c3_radio_job_spec_t group[] = {
        {.activity = 1}, {.activity = 2}, {.activity = 3}, {.activity = 4},
        {.activity = 5}, {.activity = 6}, {.activity = 7},
    };
    uint32_t busy[8] = {0};
    assert(c3_radio_jobs_backing_available(group, 7, busy));
    for (unsigned i = 0; i < 7u; ++i) {
        uint32_t held = UINT32_C(1) << group[i].activity;
        busy[0] = held;
        assert(!c3_radio_jobs_backing_available(group, 7, busy));
        assert(busy[0] == held);
    }
    busy[0] = UINT32_C(1) << 8;
    assert(c3_radio_jobs_backing_available(group, 7, busy));
    const c3_radio_job_spec_t final_selector = {.activity = UINT8_MAX};
    busy[7] = UINT32_C(1) << 31;
    assert(!c3_radio_jobs_backing_available(&final_selector, 1, busy));
    busy[7] = 0;
    assert(c3_radio_jobs_backing_available(&final_selector, 1, busy));

    c3_radio_jobs_t pool = {0};
    c3_radio_job_spec_t specs[2] = {
        {.coarse=100, .fine=100, .bis_counter=7, .payload_count=UINT64_C(0x12340007), .payload_count_valid=true, .activity=1, .subevent=0, .channel=31},
        {.coarse=105, .fine=231, .bis_counter=7, .payload_count=UINT64_C(0x12340007), .payload_count_valid=true, .activity=2, .subevent=2, .channel=25}
    };
    c3_radio_job_action_t action;
    /* Invalid second identity must not leave the first slot half-prepared. */
    c3_radio_jobs_t before = pool;
    specs[1].channel = 37;
    assert(!c3_radio_jobs_prepare(&pool, specs));
    assert(memcmp(&pool, &before, sizeof(pool)) == 0);
    specs[1].channel = 25;
    specs[0].bis_index=1u;specs[1].bis_index=32u;
    assert(!c3_radio_jobs_prepare(&pool,specs));
    assert(memcmp(&pool,&before,sizeof pool)==0);
    specs[1].bis_index=2u;
    specs[1].payload_count++;
    assert(!c3_radio_jobs_prepare(&pool,specs));
    assert(memcmp(&pool,&before,sizeof pool)==0);
    specs[1].payload_count=UINT64_C(0x12340007);
    specs[1].payload_count_valid=false;
    assert(!c3_radio_jobs_prepare(&pool,specs));
    specs[1].payload_count_valid=true;

    assert(c3_radio_jobs_prepare(&pool, specs));
    uint32_t first = pool.jobs[0].token, third = pool.jobs[1].token;
    assert(pool.jobs[0].spec.bis_index==1u && pool.jobs[1].spec.bis_index==2u);
    assert(pool.jobs[0].spec.payload_count==UINT64_C(0x12340007));
    assert(pool.jobs[1].spec.payload_count==pool.jobs[0].spec.payload_count);

    uint8_t image[C3_RADIO_PROGRAM_BYTES];
    memset(image, 0xa5, sizeof(image));
    assert(!c3_radio_jobs_program_image(&pool, first, 0, 625, 5, image));
    for (unsigned i = 0; i < sizeof(image); ++i) assert(image[i] == 0xa5);
    assert(c3_radio_jobs_program_image(&pool, third, 0x40380000u, 625, 5, image));
    assert(image[0] == 0 && image[2] == 0x38 && image[3] == 0x40);
    assert(image[4] == 105 && image[8] == 231);
    assert(image[12] == 0x71 && image[13] == 2);
    assert(image[16] == (uint8_t)third && image[20] == 5);
    assert(image[23] == 15 && image[24] == 2 && image[26] == 1);
    assert(image[25] == 0 && image[27] == 0 && image[28] == 0 && image[31] == 0);
    /* No callback may consume an unpublished job. */
    assert(!c3_radio_jobs_frame(&pool, first, 2, &action));
    assert(c3_radio_jobs_queued(&pool, first));
    assert(!c3_radio_jobs_discard_prepared(&pool, first));
    assert(!c3_radio_jobs_program_image(&pool, first, 0x40380000u, 625, 5, image));
    assert(c3_radio_jobs_queued(&pool, third));
    assert(!c3_radio_jobs_rx_claim(&pool, first, 9, 2));
    assert(c3_radio_jobs_rx_claim(&pool, first, 9, 1));
    assert(!c3_radio_jobs_rx_claim(&pool, third, 9, 2));
    c3_radio_jobs_t claimed=pool;
    assert(c3_radio_jobs_rx_free_owned(&pool,first,first,true,9));
    assert(!c3_radio_jobs_rx_free_owned(&pool,first,first,false,9));
    assert(!c3_radio_jobs_rx_free_owned(&pool,first,third,true,9));
    assert(!c3_radio_jobs_rx_free_owned(&pool,first,first,true,8));
    assert(!c3_radio_jobs_rx_free_owned(&pool,third,third,true,9));
    assert(!c3_radio_jobs_rx_free_owned(NULL,first,first,true,9));
    assert(memcmp(&pool,&claimed,sizeof pool)==0);

    assert(!c3_radio_jobs_rx_retired(&pool, third, 0));
    assert(!c3_radio_jobs_rx_retired(&pool, first, 9));
    assert(!c3_radio_jobs_prepare(&pool, specs));
    assert(c3_radio_jobs_frame(&pool, third, 2, &action));
    assert(action.activity == 2 && action.subevent == 2 && action.poll_rx && !action.finish);
    assert(action.bis_index==2u);
    assert(c3_radio_jobs_frame(&pool, first, 0, &action));
    assert(action.activity == 1 && action.finish && action.poll_rx);
    assert(!c3_radio_jobs_released(&pool, first, true));
    assert(c3_radio_jobs_rx_retired(&pool, first, 0));
    assert(!c3_radio_jobs_rx_retired(&pool, first, 0));
    /* A descriptor becoming ready at EOF must be drainable in FINISHING,
     * and must still prevent backing release until native cursor retirement. */
    assert(c3_radio_jobs_rx_claim(&pool, first, 0, 1));
    assert(c3_radio_jobs_rx_free_owned(&pool,first,first,true,0));
    assert(!c3_radio_jobs_released(&pool, first, true));
    assert(c3_radio_jobs_rx_retired(&pool, first, 1));
    assert(!c3_radio_jobs_released(&pool, first, false));
    assert(!c3_radio_jobs_frame(&pool, first, 0, &action));
    assert(!c3_radio_jobs_prepare(&pool, specs));
    assert(c3_radio_jobs_released(&pool, first, true));
    assert(c3_radio_jobs_native_retired(&pool, first, true));
    assert(!c3_radio_jobs_released(&pool, first, true));
    assert(!c3_radio_jobs_prepare(&pool, specs));
    assert(c3_radio_jobs_frame(&pool, third, 4, &action));
    assert(action.finish && !action.poll_rx);
    assert(c3_radio_jobs_released(&pool, third, true));
    assert(c3_radio_jobs_native_retired(&pool, third, true));
    /* Reused slots reject prior event tokens, including late EOF/RX. */
    assert(c3_radio_jobs_prepare(&pool, specs));
    uint32_t fresh = pool.jobs[0].token;
    assert(fresh != first && c3_radio_jobs_queued(&pool, fresh));
    assert(!c3_radio_jobs_frame(&pool, first, 2, &action));
    assert(!c3_radio_jobs_frame(&pool, third, 0, &action));
    assert(!c3_radio_jobs_frame(&pool, fresh, 3, &action));
    assert(c3_radio_jobs_frame(&pool, fresh, 1, &action));
    assert(action.finish && action.raw_status == 1);
    assert(c3_radio_jobs_released(&pool, fresh, true));
    assert(c3_radio_jobs_native_retired(&pool, fresh, true));
    assert(!c3_radio_jobs_prepare(&pool, specs));
    assert(c3_radio_jobs_discard_prepared(&pool, pool.jobs[1].token));
    assert(!c3_radio_jobs_discard_prepared(&pool, pool.jobs[1].token));
    assert(c3_radio_jobs_prepare(&pool, specs));
    /* The real queue-head predicate refuses unrelated ACL dispatch, stale
     * valid queue bytes after outstanding reaches zero, and finishing jobs. */
    uint32_t head_token=pool.jobs[0].token;
    assert(c3_radio_jobs_queued(&pool,head_token));
    c3_radio_head_observation_t head={.owner=0x1000,.environment=0x1000,
        .active=0x1000,.callback=0x2000,.expected_callback=0x2000,
        .token=head_token,.event=91,.consumer=15,.outstanding=1,.valid=1};
    c3_radio_head_observation_t original_head=head;
    assert(c3_radio_jobs_head_owned(&pool,&head,91,0));
    assert(c3_radio_jobs_head_owned(&pool,&head,91,head_token));
    assert(!c3_radio_jobs_head_owned(&pool,&head,90,head_token));
    assert(!c3_radio_jobs_head_owned(&pool,&head,91,head_token+1));
    assert(!c3_radio_jobs_head_owned(NULL,&head,91,head_token));
    assert(!c3_radio_jobs_head_owned(&pool,NULL,91,head_token));
#define REFUSE_HEAD(field,value) do { head=original_head;head.field=(value); \
    assert(!c3_radio_jobs_head_owned(&pool,&head,91,0)); } while(0)
    REFUSE_HEAD(owner,0); REFUSE_HEAD(environment,0x3000);
    REFUSE_HEAD(active,0); REFUSE_HEAD(active,0x3000); /* Another native owner. */
    REFUSE_HEAD(callback,0x3000); REFUSE_HEAD(expected_callback,0);
    REFUSE_HEAD(consumer,16); REFUSE_HEAD(outstanding,0);
    REFUSE_HEAD(outstanding,17); REFUSE_HEAD(valid,0);
    REFUSE_HEAD(token,0); REFUSE_HEAD(token,first); /* Old generation. */
    REFUSE_HEAD(event,0);
#undef REFUSE_HEAD
    head=original_head;
    assert(c3_radio_jobs_frame(&pool,head_token,0,&action));
    assert(!c3_radio_jobs_head_owned(&pool,&head,91,head_token));
    assert(c3_radio_jobs_released(&pool,head_token,true));
    assert(!c3_radio_jobs_head_owned(&pool,&head,91,head_token));
    puts("radio job ownership/stale callback tests PASS");
    return 0;
}
