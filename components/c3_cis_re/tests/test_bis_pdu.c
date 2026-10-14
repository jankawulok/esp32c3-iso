#include <assert.h>
#include "c3_bis_pdu.h"

int main(void)
{
    c3_bis_pdu_view_t view;
    const uint8_t complete[] = {0x00, 1, 0xab};
    assert(c3_bis_pdu_decode(complete, sizeof complete, &view) == C3_BIS_PDU_OK);
    assert(view.header.llid == 0 && view.header.cssn == 0 && view.header.cstf == 0);
    assert(view.header.length == 1 && view.payload[0] == 0xab);
    c3_bis_header_t header;
    c3_bis_header_decode(0x25ff, &header);
    assert(header.llid == 3 && header.cssn == 7 && header.cstf == 1);
    assert(header.rfu == 3 && header.length == 37);
    const uint8_t framed[] = {0x16, 0};
    assert(c3_bis_pdu_decode(framed, sizeof framed, &view) == C3_BIS_PDU_OK);
    assert(view.header.llid == 2 && view.header.cssn == 5 && view.header.cstf == 0);
    assert(c3_bis_pdu_decode(complete, 2, &view) == C3_BIS_PDU_LENGTH_MISMATCH);
    assert(c3_bis_pdu_decode(complete, 1, &view) == C3_BIS_PDU_SHORT_HEADER);
    assert(c3_bis_pdu_decode(NULL, 0, &view) == C3_BIS_PDU_BAD_ARGUMENT);
    assert(c3_bis_pdu_decode(complete, sizeof complete, NULL) == C3_BIS_PDU_BAD_ARGUMENT);
    assert(!c3_bis_header_is_unframed_audio(NULL));
    for (unsigned cssn=0;cssn<8;cssn++) {
        for (unsigned cstf=0;cstf<2;cstf++) {
            c3_bis_header_decode((uint16_t)((cssn<<2)|(cstf<<5)),&header);
            assert(c3_bis_header_is_unframed_audio(&header));
            for(unsigned llid=1;llid<4;llid++) {
                header.llid=llid;
                assert(!c3_bis_header_is_unframed_audio(&header));
            }
            header.llid=0;
            for(unsigned rfu=1;rfu<4;rfu++) {
                header.rfu=rfu;
                assert(!c3_bis_header_is_unframed_audio(&header));
            }
        }
    }
    return 0;
}
