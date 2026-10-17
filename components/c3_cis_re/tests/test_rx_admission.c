#include "freertos/task.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
TaskHandle_t xTaskGetHandle(const char *);
TickType_t xTaskGetTickCount(void);
#include "../c3_rx_admission.c"
const uint8_t f_hci_le_enh_rx_test_cmd_handler[32]={[16]=0x83,0xa7,0xc7,0x50,
    0x06,0xce,0xae,0x84,0x2a,0x84,0x82,0x97,0xb1,0x45};
static bool cache=true,idle=true,isr;
static TaskHandle_t current=(TaskHandle_t)1;
static TickType_t ticks=10;
static unsigned native_calls;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
TaskHandle_t xTaskGetHandle(const char *s){assert(!strcmp(s,"btController"));return (TaskHandle_t)2;}
TickType_t xTaskGetTickCount(void){return ticks;}
int xPortInIsrContext(void){return isr;}
bool spi_flash_cache_enabled(void){return cache;}
bool c3_sync_probe_retained_scan_idle(void){return idle;}
unsigned __real_r_llm_no_activity(void){native_calls++;return 0;}
static uintptr_t caller(void){return (uintptr_t)f_hci_le_enh_rx_test_cmd_handler+28;}
static void arm(void){current=(TaskHandle_t)1;idle=cache=true;isr=false;assert(c3_rx_admission_arm());current=(TaskHandle_t)2;}
int main(void)
{
    assert(callsite_valid());
    assert(filter(0,caller())==0); /* no request */
    arm();assert(!c3_rx_admission_arm());
    assert(filter(0,caller()+2)==0); /* unrelated caller cannot consume */
    assert(filter(0,caller())==1);assert(filter(0,caller())==0);
    arm();idle=false;assert(filter(0,caller())==0);idle=true;assert(filter(0,caller())==0);
    arm();current=(TaskHandle_t)3;assert(filter(0,caller())==0);
    arm();ticks+=101;assert(filter(0,caller())==0);
    arm();assert(filter(1,caller())==1);assert(filter(0,caller())==0);
    arm();c3_rx_admission_disarm();assert(filter(0,caller())==0);
    arm();cache=false;assert(__wrap_r_llm_no_activity()==0);assert(native_calls==1);
    cache=true;isr=true;assert(__wrap_r_llm_no_activity()==0);assert(native_calls==2);
    isr=false;c3_rx_admission_disarm();
    current=(TaskHandle_t)1;idle=false;assert(!c3_rx_admission_arm());
    puts("scoped RX admission: PASS (no radio)");
}
