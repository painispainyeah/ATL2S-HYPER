#pragma once

#include <stdint.h>

struct A2BootInfo;

namespace ATL2S::Arch {

void initialize();
bool is_initialized();
uint64_t kernel_stack_top();
void set_kernel_stack(uint64_t stack_top);
bool run_ring3_test(const A2BootInfo* boot);

[[noreturn]] void halt();

}
