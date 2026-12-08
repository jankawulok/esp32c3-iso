#include "c3_sched_finish_native.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_PROGRAM_FINISH
#include "esp_memory_utils.h"
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool c3_sched_finish_native_ready(const c3_sched_finish_native_io_t *io,const c3_sched_engine_t *e)
{
 if(!range(io,sizeof *io)||!range(e,sizeof *e)||!range(io->capture,sizeof *io->capture)||!range(io->callback,sizeof *io->callback)||
    overlap(io,sizeof *io,e,sizeof *e)||overlap(io,sizeof *io,io->capture,sizeof *io->capture)||
    overlap(io,sizeof *io,io->callback,sizeof *io->callback)||
    overlap(e,sizeof *e,io->capture,sizeof *io->capture)||overlap(e,sizeof *e,io->callback,sizeof *io->callback)||
    overlap(io->capture,sizeof *io->capture,io->callback,sizeof *io->callback)||
    !io->capture->bound||io->capture->busy||io->capture->uncertain||io->callback->in_call||io->callback->uncertain||
    io->capture->binding.engine!=e||io->callback->engine!=e||
    !c3_sched_rt_clock_irq_ready(&io->capture->binding.clock)||!c3_sched_rt_clock_irq_ready(io->callback->clock))return false;
 const c3_sched_rt_clock_t *a=&io->capture->binding.clock,*b=io->callback->clock;
 return a->hs_owner==b->hs_owner&&a->hus_owner==b->hus_owner&&a->hs_epoch==b->hs_epoch&&a->hus_epoch==b->hus_epoch&&
  a->modules==b->modules&&a->osi==b->osi&&a->routes.getter==b->routes.getter&&
  a->routes.disable==b->routes.disable&&a->routes.restore==b->routes.restore;
}
static C3_SCHED_RT bool capture(void *context,c3_sched_program_capture_image_t *out)
{const c3_sched_finish_native_io_t *io=context;return c3_sched_program_capture_native_read(io->capture,out);}
static C3_SCHED_RT bool capture_software(void *context,c3_sched_program_snapshot_t *out)
{const c3_sched_finish_native_io_t *io=context;return c3_sched_program_capture_native_read_software(io->capture,out);}
static C3_SCHED_RT c3_sched_frame_result_t invoke(void *context,const c3_sched_frame_request_t *r)
{const c3_sched_finish_native_io_t *io=context;return c3_sched_frame_native_invoke(io->callback,r);}
static C3_SCHED_RT bool commit(void *context,const c3_sched_finish_plan_t *p)
{const c3_sched_finish_native_io_t *io=context;return c3_sched_program_capture_native_commit(io->capture,p);}
static C3_SCHED_RT bool idle(void *context)
{const c3_sched_finish_native_io_t *io=context;return c3_sched_program_capture_native_idle(io->capture);}
C3_SCHED_RT c3_sched_finish_result_t c3_sched_finish_native_run(c3_sched_finish_t *s,c3_sched_engine_t *e,
 c3_sched_finish_kind_t kind,const c3_sched_finish_native_io_t *io)
{
 if(!range(s,sizeof *s)||!c3_sched_finish_native_ready(io,e)||
    overlap(s,sizeof *s,io,sizeof *io)||overlap(s,sizeof *s,io->capture,sizeof *io->capture)||
    overlap(s,sizeof *s,io->callback,sizeof *io->callback)||
    overlap(s,sizeof *s,io->callback->clock,sizeof *io->callback->clock))return C3_FINISH_REFUSED;
 c3_sched_finish_driver_t d={(void *)io,capture,invoke,commit,idle,capture_software};
 return c3_sched_finish_run(s,e,kind,&d);
}
#else
C3_SCHED_RT bool c3_sched_finish_native_ready(const c3_sched_finish_native_io_t *io,const c3_sched_engine_t *e)
{(void)io;(void)e;return false;}
C3_SCHED_RT c3_sched_finish_result_t c3_sched_finish_native_run(c3_sched_finish_t *s,c3_sched_engine_t *e,
 c3_sched_finish_kind_t kind,const c3_sched_finish_native_io_t *io)
{(void)s;(void)e;(void)kind;(void)io;return C3_FINISH_REFUSED;}
#endif
