
#include <stdint.h>

#include "../../core/console.hpp"
#include "../../drivers/storage/a2fs.hpp"
#include "atl2s/keyboard.hpp"

static constexpr uint64_t USER_BASE = 0x40000000ULL;

/*
 * User image: 0x40000000 - 0x40200000 (2 MiB)
 * User stack: 0x40200000 - 0x40210000 (64 KiB)
 *
 * USER_END is exclusive.
 */
static constexpr uint64_t USER_END = 0x40210000ULL;

static constexpr uint64_t SYSCALL_EXIT_MAGIC =
    0xA2E0000000000001ULL;

static constexpr uint64_t MAX_PATH_LENGTH = 255;

static constexpr uint64_t EXIT_CODE_NORMAL = 0;
static constexpr uint64_t EXIT_CODE_ABORTED = 130;

struct SyscallFrame
{
    uint64_t r15, r14, r13, r12;
    uint64_t r11, r10, r9, r8;

    uint64_t rdi, rsi, rbp, rdx;
    uint64_t rcx, rbx, rax;

    uint64_t rip, cs, rflags, rsp, ss;
};

extern "C"
{
    uint64_t ring3_saved_kernel_rsp = 0;
    uint64_t ring3_exit_code = 0;
}

static bool valid_user_range(
    uint64_t pointer,
    uint64_t length
)
{
    if (pointer < USER_BASE || pointer > USER_END)
        return false;

    if (length > USER_END - pointer)
        return false;

    return true;
}

static bool copy_user_path(
    uint64_t pointer,
    char* output
)
{
    if (!output || !valid_user_range(pointer, 1))
        return false;

    const char* source =
        reinterpret_cast<const char*>(pointer);

    for (uint64_t i = 0; i <= MAX_PATH_LENGTH; ++i)
    {
        if (!valid_user_range(pointer + i, 1))
            return false;

        output[i] = source[i];

        if (output[i] == 0)
            return i != 0;
    }

    output[MAX_PATH_LENGTH] = 0;
    return false;
}

extern "C"
void arch_syscall_handler(SyscallFrame* frame)
{
    if (!frame)
        return;

    switch (frame->rax)
    {
        // ------------------------------------------------
        // 0: Normal process exit
        // ------------------------------------------------
        case 0:
        {
            ring3_exit_code = frame->rdi;
            frame->rax = SYSCALL_EXIT_MAGIC;
            return;
        }

        // ------------------------------------------------
        // 1: Write to terminal
        // ------------------------------------------------
        case 1:
        {
            const uint64_t pointer = frame->rdi;
            const uint64_t length = frame->rsi;

            if (!valid_user_range(pointer, length))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            const char* text =
                reinterpret_cast<const char*>(pointer);

            for (uint64_t i = 0; i < length; ++i)
                console_put(text[i]);

            frame->rax = length;
            return;
        }

        // ------------------------------------------------
        // 2: Read keyboard
        // Ctrl+C aborts the current Ring 3 program.
        // ------------------------------------------------
        case 2:
        {
            const uint8_t key =
                static_cast<uint8_t>(keyboard_getchar());

            if (key == 3)
            {
                console_write("\n[ATL2S] Program interrupted.\n");

                ring3_exit_code = EXIT_CODE_ABORTED;
                frame->rax = SYSCALL_EXIT_MAGIC;
                return;
            }

            frame->rax = key;
            return;
        }

        // ------------------------------------------------
        // 3: Read A2FS file
        // ------------------------------------------------
        case 3:
        {
            char path[MAX_PATH_LENGTH + 1];

            if (!copy_user_path(frame->rdi, path))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            const uint64_t buffer = frame->rsi;
            const uint64_t capacity = frame->rdx;

            if (!capacity ||
                !valid_user_range(buffer, capacity))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            uint64_t bytes_read = 0;

            const auto status = ATL2S::A2FS::read(
                path,
                reinterpret_cast<void*>(buffer),
                capacity,
                &bytes_read
            );

            if (status != ATL2S::A2FS::Status::OK)
            {
                frame->rax = static_cast<uint64_t>(
                    -static_cast<int64_t>(status)
                );
                return;
            }

            frame->rax = bytes_read;
            return;
        }

        // ------------------------------------------------
        // 4: Write A2FS file
        // ------------------------------------------------
        case 4:
        {
            char path[MAX_PATH_LENGTH + 1];

            if (!copy_user_path(frame->rdi, path))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            const uint64_t buffer = frame->rsi;
            const uint64_t length = frame->rdx;

            if (!valid_user_range(buffer, length))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            const auto status = ATL2S::A2FS::write(
                path,
                reinterpret_cast<const void*>(buffer),
                length
            );

            if (status != ATL2S::A2FS::Status::OK)
            {
                frame->rax = static_cast<uint64_t>(
                    -static_cast<int64_t>(status)
                );
                return;
            }

            frame->rax = 0;
            return;
        }

        // ------------------------------------------------
        // 5: Set terminal cursor
        // ------------------------------------------------
        case 5:
        {
            console_set_cursor(
                static_cast<uint32_t>(frame->rdi),
                static_cast<uint32_t>(frame->rsi)
            );

            frame->rax = 0;
            return;
        }

        // ------------------------------------------------
        // 6: Clear terminal
        // ------------------------------------------------
        case 6:
        {
            console_clear();
            frame->rax = 0;
            return;
        }

        // ------------------------------------------------
        // 7: Get terminal columns
        // ------------------------------------------------
        case 7:
        {
            frame->rax = console_get_columns();
            return;
        }

        // ------------------------------------------------
        // 8: Get terminal rows
        // ------------------------------------------------
        case 8:
        {
            frame->rax = console_get_rows();
            return;
        }

        default:
        {
            frame->rax = static_cast<uint64_t>(-38);
            return;
        }
    }
}
