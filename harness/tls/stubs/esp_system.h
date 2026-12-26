#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C"
#endif
void esp_fill_random(void *p, size_t n);
