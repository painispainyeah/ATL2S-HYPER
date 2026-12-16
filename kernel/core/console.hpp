#pragma once

#include <stdint.h>

struct A2BootInfo;

void console_init(const A2BootInfo* boot_info);
void console_clear();
void console_put(char c);
void console_write(const char* text);
void console_capture_begin(char* buffer, uint32_t capacity);
uint32_t console_capture_end();
void console_present();
void console_set_mouse_cursor(uint32_t x, uint32_t y, uint32_t scale, bool visible);

void console_set_cursor(uint32_t x, uint32_t y);
uint32_t console_get_columns();
uint32_t console_get_rows();

/* Basic drawing primitives for Ring 3 graphical applications. */
void console_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color);
void console_draw_text(const char* text, uint32_t x, uint32_t y, uint32_t color);
uint32_t console_get_width();
uint32_t console_get_height();

/* Per-process surfaces. Pixel pages are kernel-owned physical frames. */
void console_surface_fill_rect(
    const uint64_t* pages, uint32_t page_count,
    uint32_t surface_width, uint32_t surface_height,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    uint32_t color
);
void console_surface_draw_text(
    const uint64_t* pages, uint32_t page_count,
    uint32_t surface_width, uint32_t surface_height,
    const char* text, uint32_t x, uint32_t y, uint32_t color
);
void console_blit_surface(
    const uint64_t* pages, uint32_t page_count,
    uint32_t surface_width, uint32_t surface_height,
    uint32_t x, uint32_t y
);
