#pragma once

#include <stdint.h>

struct A2BootInfo;

namespace ATL2S::Arch {

void initialize();
bool is_initialized();
bool run_ring3_test(const A2BootInfo* boot);

[[noreturn]] void halt();

}
