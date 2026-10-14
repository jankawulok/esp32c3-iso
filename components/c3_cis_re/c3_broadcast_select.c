#include "c3_broadcast_select.h"
#include <string.h>
static int hex(char c)
{
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
bool c3_broadcast_source_parse(const char *address, uint8_t type,
    uint8_t sid, c3_broadcast_source_t *out)
{
    if(!address || !out || strlen(address)!=17 || type>1 || sid>15) return false;
    c3_broadcast_source_t candidate={.address_type=type,.sid=sid};
    for(unsigned i=0;i<6;i++) {
        int hi=hex(address[3*i]),lo=hex(address[3*i+1]);
        if(hi<0 || lo<0 || (i<5 && address[3*i+2]!=':')) return false;
        candidate.address[5-i]=(uint8_t)((hi<<4)|lo);
    }
    *out=candidate; return true;
}
bool c3_broadcast_source_match(uint32_t id, const c3_broadcast_source_t *source,
    uint32_t wanted_id, const c3_broadcast_source_t *wanted)
{
    if(id>0xffffff || wanted_id>0xffffff || id!=wanted_id || !source ||
       source->address_type>1 || source->sid>15) return false;
    if(!wanted) return true;
    return source->address_type==wanted->address_type && source->sid==wanted->sid &&
        memcmp(source->address,wanted->address,sizeof source->address)==0;
}
