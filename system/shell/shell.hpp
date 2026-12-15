#ifndef ATL2S_SHELL_HPP
#define ATL2S_SHELL_HPP

using ShellCallback = void (*)();

void shell_run(
    const char* edition,
    const char* about,
    const char* version,
    ShellCallback halt,
    ShellCallback reboot
);

#endif