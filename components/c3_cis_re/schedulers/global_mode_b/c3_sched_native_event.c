#include "c3_sched_rt.h"
#include "c3_sched_native_event.h"
#include <stdint.h>
#include <string.h>
static C3_SCHED_RT uint32_t  le32(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool  c3_sched_native_event_decode(const void *raw,size_t n,c3_sched_native_event_t *out)
{
 if(!raw||!out||n<C3_SCHED_NATIVE_PREFIX_BYTES||overlap(raw,n,out,sizeof *out))return false;
 const uint8_t *p=raw;
 uint32_t coarse=le32(p+4),fine=le32(p+8),duration=le32(p+16);
 if(coarse>0x0fffffff||fine>=625||duration<625||duration>400000)return false;
 memset(out,0,sizeof *out);
 out->timing.start_hus=(uint64_t)coarse*625+fine;
 out->timing.duration_hus=duration;out->timing.priority=p[22];
 out->next_raw=le32(p);out->latest_coarse_raw=le32(p+12);
 out->options_raw=(uint16_t)p[20]|((uint16_t)p[21]<<8);out->opaque23_raw=p[23];
 out->start_callback_raw=le32(p+24);out->opaque28_raw=le32(p+28);out->cancel_callback_raw=le32(p+32);
 /* Token/BIS/copy/payload identity cannot be recovered from this prefix. */
 return true;
}
