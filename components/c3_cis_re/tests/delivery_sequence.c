#include <assert.h>
#include "c3_bis_sequence.h"
int main(void) {
 c3_bis_delivery_sequence_t s={0};uint16_t missing;
 assert(c3_bis_delivery_sequence_accept(&s,65535,&missing)==C3_BIS_SEQUENCE_FORWARD);
 assert(missing==0 && s.previous==65535);
 assert(c3_bis_delivery_sequence_accept(&s,65535,&missing)==C3_BIS_SEQUENCE_DUPLICATE);
 assert(s.previous==65535);
 assert(c3_bis_delivery_sequence_accept(&s,0,&missing)==C3_BIS_SEQUENCE_FORWARD);
 assert(missing==0);
 assert(c3_bis_delivery_sequence_accept(&s,65535,&missing)==C3_BIS_SEQUENCE_STALE);
 assert(s.previous==0);
 assert(c3_bis_delivery_sequence_accept(&s,3,&missing)==C3_BIS_SEQUENCE_FORWARD);
 assert(missing==2);
 assert(c3_bis_delivery_sequence_accept(&s,32771,&missing)==C3_BIS_SEQUENCE_STALE);
 assert(s.previous==3);
 assert(c3_bis_delivery_sequence_accept(0,4,&missing)==C3_BIS_SEQUENCE_STALE);
 assert(missing==0);
 return 0;
}
