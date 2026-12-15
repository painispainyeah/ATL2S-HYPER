#pragma once

#include <stdint.h>

struct A2BootInfo;

void console_init(const A2BootInfo* boot_info);
void console_clear();
void console_put(char c);
void console_write(const char* text);

void console_set_cursor(uint32_t x, uint32_t y);
uint32_t console_get_columns();
uint32_t console_get_rows();