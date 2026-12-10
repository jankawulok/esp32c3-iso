#pragma once
/* Host-only SDK surface, not a firmware ABI or hardware model. */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_STATE 1
#define ESP_ERR_NO_MEM 2
#define ESP_ERR_TIMEOUT 3
#define IRAM_ATTR
static inline void test_log(const char *tag,const char *fmt,...) {(void)tag;(void)fmt;}
#define ESP_LOGI(...) test_log(__VA_ARGS__)
#define ESP_LOGW(...) test_log(__VA_ARGS__)
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(x) (x)
typedef void *TaskHandle_t;
typedef unsigned StackType_t;
typedef struct {int unused;} StaticTask_t;
void vTaskDelay(unsigned);
void xTaskNotifyGive(TaskHandle_t);
unsigned ulTaskNotifyTake(int,unsigned);
static inline TaskHandle_t xTaskGetCurrentTaskHandle(void) {return (void *)1;}
static inline int xPortInIsrContext(void) {return 0;}
static inline TaskHandle_t xTaskCreateStatic(void (*f)(void *),const char *n,unsigned z,void *a,unsigned p,StackType_t *s,StaticTask_t *t) {(void)f;(void)n;(void)z;(void)a;(void)p;(void)s;(void)t;return (void *)1;}
int64_t esp_timer_get_time(void);
#define GPIO_NUM_4 4
#define GPIO_MODE_OUTPUT 1
typedef struct {uint64_t pin_bit_mask;int mode;} gpio_config_t;
static inline int gpio_set_level(int a,int b) {(void)a;(void)b;return 0;}
static inline int gpio_config(const gpio_config_t *a) {(void)a;return 0;}
typedef void *i2s_chan_handle_t;
typedef struct {void *dma_buf;size_t size;} i2s_event_data_t;
typedef struct {
    bool (*on_sent)(i2s_chan_handle_t,i2s_event_data_t *,void *);
    bool (*on_send_q_ovf)(i2s_chan_handle_t,i2s_event_data_t *,void *);
} i2s_event_callbacks_t;
typedef struct {unsigned dma_desc_num,dma_frame_num;bool auto_clear;} i2s_chan_config_t;
typedef struct {unsigned rate;} i2s_std_clk_config_t;
typedef struct {i2s_std_clk_config_t clk_cfg;int slot_cfg;struct {int mclk,bclk,ws,dout,din;} gpio_cfg;} i2s_std_config_t;
#define I2S_CHANNEL_DEFAULT_CONFIG(a,b) ((i2s_chan_config_t){0})
#define I2S_STD_CLK_DEFAULT_CONFIG(r) ((i2s_std_clk_config_t){r})
#define I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(a,b) 0
#define I2S_GPIO_UNUSED -1
static inline int i2s_new_channel(const i2s_chan_config_t *c,void **o,void *r) {(void)c;(void)r;*o=(void *)1;return 0;}
static inline int i2s_channel_init_std_mode(void *o,const i2s_std_config_t *s) {(void)o;(void)s;return 0;}
static inline int i2s_channel_register_event_callback(void *o,const i2s_event_callbacks_t *c,void *x) {(void)o;(void)c;(void)x;return 0;}
static inline int i2s_channel_reconfig_std_clock(void *o,const i2s_std_clk_config_t *c) {(void)o;(void)c;return 0;}
int i2s_channel_enable(void *);
int i2s_channel_disable(void *);
int i2s_channel_preload_data(void *,const void *,size_t,size_t *);
int i2s_channel_write(void *,const void *,size_t,size_t *,unsigned);
typedef struct {uint32_t sclk_hz,mclk_hz;} i2s_chan_info_t;
typedef enum {I2S_TUNING_MODE_SET} i2s_tuning_mode_t;
typedef struct {i2s_tuning_mode_t tune_mode;uint32_t tune_mclk_val;int32_t max_delta_mclk,min_delta_mclk;} i2s_tuning_config_t;
typedef struct {int32_t curr_mclk_hz,delta_mclk_hz;uint32_t water_mark;} i2s_tuning_info_t;
int i2s_channel_get_info(void *,i2s_chan_info_t *);
int i2s_channel_tune_rate(void *,const i2s_tuning_config_t *,i2s_tuning_info_t *);
static inline unsigned uxTaskGetStackHighWaterMark(void *t){(void)t;return 2048;}
