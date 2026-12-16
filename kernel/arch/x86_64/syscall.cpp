
#include <stdint.h>

#include "../../core/console.hpp"
#include "../../../system/shell/shell.hpp"
#include "../../drivers/storage/a2fs.hpp"
#include "atl2s/keyboard.hpp"
#include "atl2s/address_space.hpp"
#include "atl2s/process.hpp"
#include "atl2s/compositor.hpp"
#include "../../../drivers/mouse.hpp"

static constexpr uint64_t USER_BASE = 0x40000000ULL;

// Batched A-Shell drawing ABI. Keep in sync with ashell.cpp.
struct UserDrawCommand
{
    uint32_t type;   // 1 = rectangle, 2 = text
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t color;
    char text[96];
};

static constexpr uint64_t MAX_DRAW_COMMANDS = 2048;


/*
 * User image: 0x40000000 - 0x41000000 (16 MiB)
 * User stack: 0x41000000 - 0x41040000 (256 KiB)
 *
 * USER_END is exclusive and matches USER_STACK_TOP in ring3.cpp.
 */
static constexpr uint64_t USER_END = 0x41040000ULL;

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
    if (auto* space = ATL2S::Process::current_address_space())
        return ATL2S::Arch::address_space_user_range(
            space, pointer, length
        );

    // Compatibility path for the legacy single-process Ring 3 test runner.
    if (pointer < USER_BASE || pointer > USER_END)
        return false;
    return length <= USER_END - pointer;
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

        // ------------------------------------------------
        // 9: Fill a clipped framebuffer rectangle
        // RDI=x, RSI=y, RDX=width, RCX=height, R8=color (0x00RRGGBB)
        // ------------------------------------------------
        case 9:
        {
            console_fill_rect(
                static_cast<uint32_t>(frame->rdi),
                static_cast<uint32_t>(frame->rsi),
                static_cast<uint32_t>(frame->rdx),
                static_cast<uint32_t>(frame->rcx),
                static_cast<uint32_t>(frame->r8)
            );
            frame->rax = 0;
            return;
        }

        // ------------------------------------------------
        // 10: Draw bounded NUL-terminated text
        // RDI=text, RSI=x, RDX=y, R8=color
        // ------------------------------------------------
        case 10:
        {
            char text[256];
            bool terminated = false;

            if (!valid_user_range(frame->rdi, 1))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            const char* source = reinterpret_cast<const char*>(frame->rdi);
            for (uint64_t i = 0; i < sizeof(text) - 1; ++i)
            {
                if (!valid_user_range(frame->rdi + i, 1))
                    break;

                text[i] = source[i];
                if (!text[i])
                {
                    terminated = true;
                    break;
                }
            }

            if (!terminated)
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            console_draw_text(
                text,
                static_cast<uint32_t>(frame->rsi),
                static_cast<uint32_t>(frame->rdx),
                static_cast<uint32_t>(frame->r8)
            );
            frame->rax = 0;
            return;
        }

        // 11: Poll PS/2 mouse. Bit 0 indicates an event;
        // buttons occupy bits 8..15, signed dx bits 16..31,
        // signed dy bits 32..47.
        case 11:
        {
            int32_t dx = 0;
            int32_t dy = 0;
            uint8_t buttons = 0;

            if (!mouse_poll(&dx, &dy, &buttons))
            {
                frame->rax = 0;
                return;
            }

            frame->rax = 1ULL |
                (static_cast<uint64_t>(buttons) << 8) |
                (static_cast<uint64_t>(static_cast<uint16_t>(dx)) << 16) |
                (static_cast<uint64_t>(static_cast<uint16_t>(dy)) << 32);
            return;
        }

        // 12: Poll keyboard without blocking.
        case 12:
        {
            const uint8_t key = static_cast<uint8_t>(keyboard_pollchar());
            if (key == 3)
            {
                ring3_exit_code = EXIT_CODE_ABORTED;
                frame->rax = SYSCALL_EXIT_MAGIC;
                return;
            }
            frame->rax = key;
            return;
        }

        // 13/14: Framebuffer dimensions.
        case 13:
            frame->rax = console_get_width();
            return;

        case 14:
            frame->rax = console_get_height();
            return;

        // 15: List an A2FS directory into a user buffer.
        case 15:
        {
            char path[MAX_PATH_LENGTH + 1];

            if (!copy_user_path(frame->rdi, path) ||
                !frame->rdx ||
                !valid_user_range(frame->rsi, frame->rdx))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            uint64_t bytes_written = 0;
            const auto status = ATL2S::A2FS::list(
                path,
                reinterpret_cast<char*>(frame->rsi),
                frame->rdx,
                &bytes_written
            );

            if (status != ATL2S::A2FS::Status::OK)
            {
                frame->rax = static_cast<uint64_t>(
                    -static_cast<int64_t>(status)
                );
                return;
            }

            frame->rax = bytes_written;
            return;
        }

        // 16: Present the completed graphical backbuffer.
        case 16:
        {
            console_present();
            frame->rax = 0;
            return;
        }

        // 17: Execute a line through the native ATL2S shell parser.
        // RDI=command, RSI=output buffer, RDX=output capacity.
        case 17:
        {
            if (!valid_user_range(frame->rdi, 1) ||
                !frame->rdx || !valid_user_range(frame->rsi, frame->rdx))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            char command[256];
            const char* source = reinterpret_cast<const char*>(frame->rdi);
            bool terminated = false;
            for (uint64_t i = 0; i < sizeof(command) - 1; ++i)
            {
                if (!valid_user_range(frame->rdi + i, 1)) break;
                command[i] = source[i];
                if (!command[i]) { terminated = true; break; }
            }
            if (!terminated)
            {
                frame->rax = static_cast<uint64_t>(-7);
                return;
            }

            frame->rax = shell_execute_from_app(
                command,
                reinterpret_cast<char*>(frame->rsi),
                frame->rdx
            );
            return;
        }

        // 18: Execute a batch of A-Shell drawing commands.
        // RDI=UserDrawCommand[], RSI=count. Commands are validated before use.
        case 18:
        {
            const uint64_t count = frame->rsi;
            if (count == 0 || count > MAX_DRAW_COMMANDS ||
                count > UINT64_MAX / sizeof(UserDrawCommand))
            {
                frame->rax = static_cast<uint64_t>(-22);
                return;
            }

            const uint64_t bytes = count * sizeof(UserDrawCommand);
            if (!valid_user_range(frame->rdi, bytes))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            const auto* commands =
                reinterpret_cast<const UserDrawCommand*>(frame->rdi);

            for (uint64_t i = 0; i < count; ++i)
            {
                const UserDrawCommand& command = commands[i];

                if (command.type == 1)
                {
                    console_fill_rect(
                        command.x, command.y,
                        command.width, command.height,
                        command.color
                    );
                }
                else if (command.type == 2)
                {
                    char label[96];
                    bool terminated = false;
                    for (uint64_t j = 0; j < sizeof(label); ++j)
                    {
                        label[j] = command.text[j];
                        if (label[j] == 0)
                        {
                            terminated = true;
                            break;
                        }
                    }

                    if (!terminated)
                    {
                        frame->rax = static_cast<uint64_t>(-14);
                        return;
                    }

                    console_draw_text(
                        label, command.x, command.y, command.color
                    );
                }
                else
                {
                    frame->rax = static_cast<uint64_t>(-22);
                    return;
                }
            }

            frame->rax = count;
            return;
        }

        // 19: Spawn an independent process from an ELF image in user memory.
        // RDI=image, RSI=image_size. The image is copied into private pages.
        case 19:
        {
            if (!frame->rsi || !valid_user_range(frame->rdi, frame->rsi))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            frame->rax = static_cast<uint64_t>(
                ATL2S::Process::spawn_user_elf(
                    reinterpret_cast<const uint8_t*>(frame->rdi),
                    frame->rsi
                )
            );
            return;
        }

        // 20: Copy a bounded process snapshot to user memory.
        // RDI=ProcessInfo array, RSI=capacity. State 1=runnable, 2=running.
        case 20:
        {
            const uint64_t capacity = frame->rsi;
            if (!capacity || capacity > 16 ||
                !valid_user_range(
                    frame->rdi,
                    capacity * sizeof(ATL2S::Process::ProcessInfo)))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            ATL2S::Process::ProcessInfo snapshot[16] = {};
            const uint64_t count =
                ATL2S::Process::snapshot(snapshot, capacity);
            auto* output =
                reinterpret_cast<ATL2S::Process::ProcessInfo*>(frame->rdi);

            for (uint64_t i = 0; i < count; ++i)
            {
                output[i].pid = snapshot[i].pid;
                output[i].state = snapshot[i].state;
                for (unsigned j = 0; j < sizeof(output[i].name); ++j)
                    output[i].name[j] = snapshot[i].name[j];
                output[i].reserved = 0;
            }

            frame->rax = count;
            return;
        }

        // 21: Terminate a process by PID. A process may terminate itself.
        case 21:
        {
            const int64_t result =
                ATL2S::Process::terminate(frame->rdi);

            if (result == 1)
            {
                ring3_exit_code = EXIT_CODE_ABORTED;
                frame->rax = SYSCALL_EXIT_MAGIC;
                return;
            }

            frame->rax = static_cast<uint64_t>(result);
            return;
        }

        // 22: Update the kernel-composited mouse pointer overlay.
        // RDI=x, RSI=y, RDX=scale (1 or 2), RCX=visible.
        case 22:
        {
            console_set_mouse_cursor(
                static_cast<uint32_t>(frame->rdi),
                static_cast<uint32_t>(frame->rsi),
                static_cast<uint32_t>(frame->rdx),
                frame->rcx != 0
            );
            frame->rax = 0;
            return;
        }

        // 23: Draw into the calling process's private graphics surface.
        // RDI=DrawCommand[], RSI=count. This never writes to the scanout buffer.
        case 23:
        {
            const uint64_t count = frame->rsi;
            if (!count || count > ATL2S::Compositor::MAX_DRAW_COMMANDS ||
                count > UINT64_MAX / sizeof(ATL2S::Compositor::DrawCommand))
            {
                frame->rax = static_cast<uint64_t>(-22);
                return;
            }

            const uint64_t bytes =
                count * sizeof(ATL2S::Compositor::DrawCommand);
            if (!valid_user_range(frame->rdi, bytes) ||
                !ATL2S::Process::current_pid())
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            frame->rax = static_cast<uint64_t>(
                ATL2S::Compositor::draw_batch(
                    ATL2S::Process::current_pid(),
                    reinterpret_cast<const ATL2S::Compositor::DrawCommand*>(frame->rdi),
                    count
                )
            );
            return;
        }

        // 24: Composite all visible process surfaces to the physical display.
        // Only A-Shell is allowed to request a desktop composition.
        case 24:
        {
            if (!ATL2S::Process::is_desktop_shell())
            {
                frame->rax = static_cast<uint64_t>(-1);
                return;
            }
            ATL2S::Compositor::present();
            frame->rax = 0;
            return;
        }

        // 25: Snapshot compositor windows.
        // RDI=WindowInfo[], RSI=capacity. A-Shell is the window manager.
        case 25:
        {
            const uint64_t capacity = frame->rsi;
            if (!ATL2S::Process::is_desktop_shell() ||
                !capacity || capacity > ATL2S::Compositor::MAX_WINDOWS ||
                !valid_user_range(
                    frame->rdi,
                    capacity * sizeof(ATL2S::Compositor::WindowInfo)))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }

            ATL2S::Compositor::WindowInfo items[ATL2S::Compositor::MAX_WINDOWS] = {};
            const uint64_t count =
                ATL2S::Compositor::snapshot(items, capacity);
            auto* output =
                reinterpret_cast<ATL2S::Compositor::WindowInfo*>(frame->rdi);
            for (uint64_t i = 0; i < count; ++i)
            {
                output[i].pid = items[i].pid;
                output[i].x = items[i].x;
                output[i].y = items[i].y;
                output[i].width = items[i].width;
                output[i].height = items[i].height;
                output[i].flags = items[i].flags;
                output[i].reserved = 0;
                for (unsigned j = 0; j < sizeof(output[i].title); ++j)
                    output[i].title[j] = items[i].title[j];
            }
            frame->rax = count;
            return;
        }

        // 26: Move, show/hide, or focus a process window.
        // RDI=PID, RSI=x, RDX=y, RCX=flags (bit0 visible, bit1 focus).
        case 26:
        {
            if (!ATL2S::Process::is_desktop_shell())
            {
                frame->rax = static_cast<uint64_t>(-1);
                return;
            }
            frame->rax = static_cast<uint64_t>(
                ATL2S::Compositor::update_window(
                    frame->rdi,
                    static_cast<uint32_t>(frame->rsi),
                    static_cast<uint32_t>(frame->rdx),
                    static_cast<uint32_t>(frame->rcx)
                )
            );
            return;
        }

        default:
        {
            frame->rax = static_cast<uint64_t>(-38);
            return;
        }
    }
}
