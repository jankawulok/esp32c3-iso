#pragma once
#include <stdio.h>
#define ESP_LOGI(tag,format,...) do {printf("%s: " format "\n",tag,__VA_ARGS__);} while(0)
