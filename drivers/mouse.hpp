#pragma once
#include <stdint.h>

bool mouse_init();
bool mouse_poll(int32_t* dx, int32_t* dy, uint8_t* buttons);
