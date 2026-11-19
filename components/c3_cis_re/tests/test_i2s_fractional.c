#include "c3_bis_i2s_fractional.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
 c3_i2s_fractional_observation_t o={.source_select=2,.integer=13,.control=123,.format=456,.fraction=0xa0bc0001,.tx_clock_active=true,.tx_running=true};
 c3_i2s_fractional_t s;assert(c3_i2s_fractional_init(&s,160000000,12288000,&o));
 for(int ppm=-100;ppm<=100;ppm++) {
  assert(c3_i2s_fractional_target(&s,ppm));
  for(unsigned n=0;n<1000;n++) {
   uint32_t word=999;bool write=false;
   assert(c3_i2s_fractional_step(&s,&o,&word,&write));
   assert((word&0xf0000000u)==0xa0000000u);o.fraction=word;
   assert(s.integer==13 && !s.fault);
  }
 }
 uint32_t word=999;bool write=true;o.control++;
 assert(!c3_i2s_fractional_step(&s,&o,&word,&write) && s.fault && word==999);
 assert(!c3_i2s_fractional_target(&s,1));
 o.control--;o.rx_running=true;assert(!c3_i2s_fractional_init(&s,160000000,12288000,&o));
 o.rx_running=false;o.rx_mclk=true;assert(!c3_i2s_fractional_init(&s,160000000,12288000,&o));
 o.rx_mclk=false;o.integer=14;assert(!c3_i2s_fractional_init(&s,160000000,12288000,&o));
 for(unsigned bad=0;bad<7u;bad++) {
  c3_i2s_fractional_observation_t clean={.source_select=2,.integer=13,.control=123,.format=456,
    .fraction=0xa0bc0001,.tx_clock_active=true,.tx_running=true};
  assert(c3_i2s_fractional_init(&s,160000000,12288000,&clean));
  switch(bad){case 0:clean.format++;break;case 1:clean.fraction^=1;break;
   case 2:clean.source_select=0;break;case 3:clean.integer=14;break;
   case 4:clean.tx_clock_active=false;break;case 5:clean.tx_running=false;break;
   default:clean.rx_running=true;break;}
  word=999;assert(!c3_i2s_fractional_step(&s,&clean,&word,&write) && s.fault && word==999);
 }
 puts("fractional I2S policy: PASS (ownership, fixed integer, reserved bits, sweep, no MMIO)");
}
