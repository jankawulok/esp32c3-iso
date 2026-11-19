#include "c3_acl_epoch.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define EPOCH_IRAM IRAM_ATTR
#else
#define EPOCH_IRAM
#define DRAM_ATTR
#endif
static DRAM_ATTR c3_acl_epoch_t shared=C3_ACL_EPOCH_INITIALIZER;
static DRAM_ATTR c3_acl_epoch_t lifetime=C3_ACL_EPOCH_INITIALIZER;
static void EPOCH_IRAM transition(c3_acl_epoch_t *s,bool enter)
{
    if(!s)return;
    unsigned old=atomic_load_explicit(&s->word,memory_order_acquire),next;
    do {
        if(old==UINT32_MAX)return;
        unsigned depth=old&255u;
        if(old<256u || old>=0xfffffe00u || (enter?depth==255u:depth==0u))next=UINT32_MAX;
        else next=enter?old+257u:old+255u;
    }while(!atomic_compare_exchange_weak_explicit(&s->word,&old,next,
        memory_order_acq_rel,memory_order_acquire));
}
void EPOCH_IRAM c3_acl_epoch_begin(c3_acl_epoch_t *s){transition(s,true);}
void EPOCH_IRAM c3_acl_epoch_end(c3_acl_epoch_t *s){transition(s,false);}
bool EPOCH_IRAM c3_acl_epoch_read(const c3_acl_epoch_t *s,uint32_t *ticket)
{
    if(!s || !ticket)return false;
    unsigned word=atomic_load_explicit(&s->word,memory_order_acquire);
    if(word<256u || word==UINT32_MAX || (word&255u))return false;
    *ticket=word;return true;
}
void EPOCH_IRAM c3_acl_epoch_transition_begin(void){c3_acl_epoch_begin(&shared);}
void EPOCH_IRAM c3_acl_epoch_transition_end(void){c3_acl_epoch_end(&shared);}
bool EPOCH_IRAM c3_acl_epoch_current(uint32_t *ticket){return c3_acl_epoch_read(&shared,ticket);}

void EPOCH_IRAM c3_acl_lifetime_transition_begin(void){c3_acl_epoch_begin(&lifetime);}
void EPOCH_IRAM c3_acl_lifetime_transition_end(void){c3_acl_epoch_end(&lifetime);}
bool EPOCH_IRAM c3_acl_lifetime_current(uint32_t *ticket){return c3_acl_epoch_read(&lifetime,ticket);}
