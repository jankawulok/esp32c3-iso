#pragma once
void poll_test_log(const char *,...);
void poll_test_hex(const void *,unsigned);
#define ESP_LOGI(tag,...) ((void)(tag),poll_test_log(__VA_ARGS__))
#define ESP_LOG_BUFFER_HEX(tag,data,len) ((void)(tag),poll_test_hex(data,len))
