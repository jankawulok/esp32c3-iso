#pragma once
void test_reacquire_log(const char *format, ...);
#define ESP_LOGE(tag, ...) ((void)(tag),test_reacquire_log(__VA_ARGS__))
#define ESP_LOGI(tag, ...) ((void)(tag),test_reacquire_log(__VA_ARGS__))
#define ESP_LOGW(tag, ...) ((void)(tag),test_reacquire_log(__VA_ARGS__))
