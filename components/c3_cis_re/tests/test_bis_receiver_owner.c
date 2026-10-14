#include "c3_bis_receiver_owner.h"
#include <assert.h>
static unsigned runs,failed;
static bool prepared,completed;
static c3_bis_receiver_frame_cb_t bound;
static void *bound_context;
void c3_bis_receiver_bind(c3_bis_receiver_frame_cb_t cb,void *ctx)
{ bound=cb;bound_context=ctx; }
void c3_bis_receiver_finish(bool clean) { assert(!clean);++failed; }
static bool prepare(uint32_t n,void *ctx) { assert(n==1 && ctx==&runs);return prepared; }
static bool run(void *ctx) { assert(ctx==&runs);++runs;return true; }
static bool rearm(void *ctx) { assert(ctx==&runs);return true; }
static bool complete(uint32_t n,bool clean,void *ctx)
{ assert(n==1 && clean && ctx==&runs);assert(!bound);return completed; }
static void disable(void *ctx) { assert(ctx==&runs); }
static void frame(const c3_bis_receiver_frame_t *f,void *ctx) { (void)f;(void)ctx; }
int main(void)
{
 c3_bis_receiver_owner_t owner;
 c3_bis_receiver_owner_ops_t ops={prepare,run,rearm,complete,disable};
 assert(!c3_bis_receiver_owner_init(NULL,&ops,frame,&runs));
 assert(c3_bis_receiver_owner_init(&owner,&ops,frame,&runs));
 ops.run=NULL; /* The adapter copied the callback vector. */
 owner.backend.prepare(1,&owner);
 assert(!bound && !owner.backend.run(&owner) && !runs);
 prepared=true;owner.backend.prepare(1,&owner);
 assert(bound==frame && bound_context==&runs && owner.backend.run(&owner) && runs==1);
 owner.backend.complete(1,true,&owner);
 assert(!bound && !owner.ready && failed==1);
 completed=true;owner.backend.prepare(1,&owner);owner.backend.complete(1,true,&owner);
 assert(failed==1 && !owner.ready && owner.backend.rearm(&owner));
 owner.backend.disable(&owner);
}
