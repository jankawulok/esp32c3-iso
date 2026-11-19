/* Bounded boot-task diagnostic, no controller/RF changes. */
#include "sdkconfig.h"
#if CONFIG_C3_CIS_RE_LC3_SMOKE_TEST
#include "c3_lc3_stereo.h"
#include "encoder/esp_audio_enc.h"
#include "encoder/impl/esp_lc3_enc.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <inttypes.h>
static c3_lc3_stereo_t stereo;
static c3_lc3_decoder_t reference;
static int16_t input_pcm[480];
static uint8_t frames[2][12][155];
static void profile(unsigned frame_bytes)
{
    bool pass=true;
    int64_t max_us=0;
    esp_audio_err_t rc;
    for (unsigned c=0;c<2;c++) {
        void *encoder=NULL;
        esp_lc3_enc_config_t cfg=ESP_LC3_ENC_CONFIG_DEFAULT();
        cfg.nbyte=frame_bytes;
        rc=esp_lc3_enc_open(&cfg,sizeof cfg,&encoder);
        if (rc!=ESP_AUDIO_ERR_OK) { pass=false; goto report; }
        for (unsigned f=0;f<12;f++) {
            /* Distinct periodic inputs, continuous phase over frame boundaries. */
            for(unsigned i=0;i<480;i++) {
                unsigned period=c?48:64;
                input_pcm[i]=(c==0 && f>=4 && f<8)?0:(int16_t)(((int)((f*480+i)%period)-(int)period/2)*200);
            }
            esp_audio_enc_in_frame_t in={.buffer=(uint8_t *)input_pcm,.len=sizeof input_pcm};
            esp_audio_enc_out_frame_t out={.buffer=frames[c][f],.len=frame_bytes};
            rc=esp_lc3_enc_process(encoder,&in,&out);
            if(rc!=ESP_AUDIO_ERR_OK || out.encoded_bytes!=frame_bytes) { pass=false; break; }
        }
        esp_lc3_enc_close(encoder);
        if(!pass) goto report;
    }
    rc=c3_lc3_stereo_open(&stereo,48000,frame_bytes);
    if(rc!=ESP_AUDIO_ERR_OK) {pass=false;goto report;}
    rc=c3_lc3_decoder_open_profile(&reference,48000,frame_bytes);
    if(rc!=ESP_AUDIO_ERR_OK) {pass=false;goto close;}
    for(unsigned f=0;f<12;f++) {
        bool lost=f==5;
        int64_t start=esp_timer_get_time();
        uint8_t mask=c3_lc3_stereo_decode(&stereo,lost?NULL:frames[0][f],lost?0:frame_bytes,
                                         frames[1][f],frame_bytes);
        int64_t elapsed=esp_timer_get_time()-start;
        if(elapsed>max_us) max_us=elapsed;
        const int16_t *pcm=NULL; size_t bytes=0;
        if(mask!=3 || c3_lc3_decoder_decode(&reference,frames[1][f],frame_bytes,false,&pcm,&bytes)
            !=C3_LC3_DECODE_OK || bytes!=960) {pass=false;break;}
        bool different=false;
        for(unsigned i=0;i<480;i++) {
            if(stereo.pcm[2*i+1]!=pcm[i]) pass=false;
            if(stereo.pcm[2*i]!=stereo.pcm[2*i+1]) different=true;
        }
        if(!different) pass=false;
        if(f==4) {
            uint32_t before=stereo.channel[0].decoded_frames;
            if(c3_lc3_stereo_decode(&stereo,frames[0][f],frame_bytes-1u,frames[1][f],frame_bytes)!=0xff ||
               stereo.channel[0].decoded_frames!=before) pass=false;
        }
    }
    if(stereo.channel[0].concealed_frames!=1 || stereo.channel[1].concealed_frames!=0)
        pass=false;
    if(c3_lc3_decoder_close(&reference)!=ESP_AUDIO_ERR_OK) pass=false;
close:
    if(c3_lc3_stereo_close(&stereo)!=ESP_AUDIO_ERR_OK) pass=false;
report:
    ESP_LOGI("c3_stereo_probe","48k%u stereo task test: pass=%u frames=12 left_PLC=1 right_reference=bit_exact max_pair_us=%" PRId64,
             frame_bytes,pass,max_us);
}
void c3_lc3_stereo_probe_run(void) { profile(100);profile(120);profile(155); }
#endif
