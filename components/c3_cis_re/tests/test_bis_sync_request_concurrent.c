#include "c3_bis_sync_request.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#define REQUESTS 100000u
static c3_bis_sync_request_t mailbox;
static c3_broadcast_source_t request(unsigned n)
{
    c3_broadcast_source_t s={.address_type=n&1u,.sid=n&15u};
    for (unsigned i=0;i<4;++i) s.address[i]=(uint8_t)(n>>(8u*i));
    s.address[4]=(uint8_t)(n^0xa5u);s.address[5]=(uint8_t)((n>>8)^0x5au);
    return s;
}
static void *producer(void *unused)
{
    (void)unused;
    for(unsigned n=0;n<REQUESTS;++n) {
        c3_broadcast_source_t s=request(n);
        while(!c3_bis_sync_request_publish(&mailbox,&s)) sched_yield();
    }
    return NULL;
}
static void *consumer(void *unused)
{
    (void)unused;
    for(unsigned n=0;n<REQUESTS;++n) {
        c3_broadcast_source_t got,wanted=request(n);
        while(!c3_bis_sync_request_take(&mailbox,&got)) sched_yield();
        assert(got.sid==wanted.sid && got.address_type==wanted.address_type);
        for(unsigned i=0;i<6;++i) assert(got.address[i]==wanted.address[i]);
    }
    return NULL;
}
int main(void)
{
    pthread_t p,c;
    assert(!pthread_create(&p,NULL,producer,NULL));
    assert(!pthread_create(&c,NULL,consumer,NULL));
    assert(!pthread_join(p,NULL));assert(!pthread_join(c,NULL));
    c3_broadcast_source_t out;
    assert(!c3_bis_sync_request_take(&mailbox,&out));
    puts("100000 concurrent sync requests delivered in order without torn payloads");
}
