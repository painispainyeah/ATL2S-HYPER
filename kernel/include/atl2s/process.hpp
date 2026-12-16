#pragma once

#include <stdint.h>
#include "atl2s/address_space.hpp"

namespace ATL2S::Process
{
    struct ProcessInfo
    {
        uint64_t pid;
        uint32_t state;
        char name[24];
        uint32_t reserved;
    };

    bool initialize_scheduler();
    void start_scheduler();

    // Creates a runnable Ring 3 process from an ELF image in the caller's
    // mapped address space. Returns a positive PID or a negative error.
    int64_t spawn_kernel_elf(
        const uint8_t* image, uint64_t image_size, const char* name
    );
    int64_t spawn_user_elf(const uint8_t* image, uint64_t image_size);

    Arch::AddressSpace* current_address_space();
    uint64_t current_pid();
    uint64_t current_terminal_owner();

    // A terminal process owns bounded input/output queues inherited by its
    // CLI children. Graphical processes keep using their own drawing syscalls.
    void register_terminal();
    bool write_terminal_output(const char* data, uint64_t length);
    uint64_t read_terminal_output(uint64_t owner_pid, char* output, uint64_t capacity);
    uint64_t write_terminal_input(uint64_t owner_pid, const char* input, uint64_t length);
    bool read_terminal_input(char* value);
    uint64_t terminal_child_count();
    uint64_t snapshot(ProcessInfo* output, uint64_t capacity);
    int64_t terminate(uint64_t pid);
}

extern "C"
{
    extern uint64_t process_next_cr3;
    uint64_t* process_timer_interrupt(uint64_t* frame);
    uint64_t* process_exception_interrupt(uint64_t* frame);
    uint64_t* process_exit_from_syscall();
}
