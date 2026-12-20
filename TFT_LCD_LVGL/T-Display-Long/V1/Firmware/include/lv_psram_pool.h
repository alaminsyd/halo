#pragma once
#include <stddef.h>

// PSRAM-backed allocator for LVGL (see LV_MEM_CUSTOM in lv_conf.h).
// Implemented in display_port.cpp.
void* lv_psram_alloc(size_t size);
void lv_psram_free(void* p);
void* lv_psram_realloc(void* p, size_t new_size);
