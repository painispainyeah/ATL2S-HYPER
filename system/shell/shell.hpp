#ifndef ATL2S_SHELL_HPP
#define ATL2S_SHELL_HPP

#include <stdint.h>

using ShellCallback = void (*)();

uint64_t shell_execute_from_app(const char* input, char* output, uint64_t capacity);

void shell_run(
    const char* edition,
    const char* about,
    const char* version,
    ShellCallback halt,
    ShellCallback reboot
);

#endif