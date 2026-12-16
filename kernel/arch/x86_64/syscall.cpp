
#include <stdint.h>
#include <stddef.h>

#include "../../core/console.hpp"
#include "../../../system/shell/shell.hpp"
#include "../../drivers/storage/a2fs.hpp"
#include "atl2s/keyboard.hpp"
#include "atl2s/address_space.hpp"
#include "atl2s/process.hpp"
#include "atl2s/graphics_surface.hpp"

static constexpr unsigned INPUT_QUEUE_COUNT = 16;
static constexpr unsigned MOUSE_QUEUE_SIZE = 32;
static constexpr unsigned KEY_QUEUE_SIZE = 64;

struct RoutedInputQueue
{
    uint64_t pid;
    uint64_t mouse[MOUSE_QUEUE_SIZE];
    uint8_t keys[KEY_QUEUE_SIZE];
    unsigned mouse_read, mouse_write, mouse_count;
    unsigned key_read, key_write, key_count;
};

static RoutedInputQueue input_queues[INPUT_QUEUE_COUNT]{};
static uint64_t desktop_input_pid = 0;
static uint64_t focused_input_pid = 0;
static int32_t pointer_x = 0;
static int32_t pointer_y = 0;
static uint8_t previous_mouse_buttons = 0;

static RoutedInputQueue* input_queue(uint64_t pid)
{
    if (!pid) return nullptr;
    for (unsigned i = 0; i < INPUT_QUEUE_COUNT; ++i)
        if (input_queues[i].pid == pid) return &input_queues[i];
    for (unsigned i = 0; i < INPUT_QUEUE_COUNT; ++i)
        if (!input_queues[i].pid)
        {
            input_queues[i] = {};
            input_queues[i].pid = pid;
            return &input_queues[i];
        }
    return nullptr;
}

static void route_mouse(uint64_t pid, uint64_t event)
{
    RoutedInputQueue* queue = input_queue(pid);
    if (!queue || queue->mouse_count == MOUSE_QUEUE_SIZE) return;
    queue->mouse[queue->mouse_write] = event;
    queue->mouse_write = (queue->mouse_write + 1) % MOUSE_QUEUE_SIZE;
    ++queue->mouse_count;
}

static void route_key(uint64_t pid, uint8_t key)
{
    RoutedInputQueue* queue = input_queue(pid);
    if (!queue || queue->key_count == KEY_QUEUE_SIZE) return;
    queue->keys[queue->key_write] = key;
    queue->key_write = (queue->key_write + 1) % KEY_QUEUE_SIZE;
    ++queue->key_count;
}

static uint64_t take_mouse(uint64_t pid)
{
    RoutedInputQueue* queue = input_queue(pid);
    if (!queue || !queue->mouse_count) return 0;
    const uint64_t value = queue->mouse[queue->mouse_read];
    queue->mouse_read = (queue->mouse_read + 1) % MOUSE_QUEUE_SIZE;
    --queue->mouse_count;
    return value;
}

static uint8_t take_key(uint64_t pid)
{
    RoutedInputQueue* queue = input_queue(pid);
    if (!queue || !queue->key_count) return 0;
    const uint8_t value = queue->keys[queue->key_read];
    queue->key_read = (queue->key_read + 1) % KEY_QUEUE_SIZE;
    --queue->key_count;
    return value;
}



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

extern "C" void arch_forget_process_input(uint64_t pid)
{
    if (!pid) return;
    for (unsigned i = 0; i < INPUT_QUEUE_COUNT; ++i)
        if (input_queues[i].pid == pid) input_queues[i] = {};
    if (focused_input_pid == pid) focused_input_pid = desktop_input_pid;
    if (desktop_input_pid == pid) desktop_input_pid = focused_input_pid = 0;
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

            // CLI child output is routed into its owning GUI terminal.
            // Processes without a terminal keep the legacy kernel console.
            if (ATL2S::Process::write_terminal_output(text, length))
            {
                frame->rax = length;
                return;
            }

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
            uint8_t key = 0;
            if (ATL2S::Process::current_terminal_owner())
            {
                char terminal_key = 0;
                if (ATL2S::Process::read_terminal_input(&terminal_key))
                    key = static_cast<uint8_t>(terminal_key);
                // Terminal-attached CLI applications poll with syscall 2.
                // Returning zero leaves the process runnable so the terminal
                // UI can continue feeding its input queue.
            }
            else
            {
                key = static_cast<uint8_t>(keyboard_getchar());
            }

            if (key == 3)
            {
                const char interrupted[] = "\n[ATL2S] Program interrupted.\n";
                if (!ATL2S::Process::write_terminal_output(
                        interrupted, sizeof(interrupted) - 1))
                    console_write(interrupted);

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
            // Form-feed is a terminal control byte understood by the GUI
            // Terminal. Keep the kernel console clear for non-terminal apps.
            if (ATL2S::Process::current_terminal_owner())
            {
                const char clear_control = '\f';
                ATL2S::Process::write_terminal_output(&clear_control, 1);
            }
            else
            {
                console_clear();
            }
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
            const uint64_t pid = ATL2S::Process::current_pid();
            if (!pid)
                console_fill_rect(static_cast<uint32_t>(frame->rdi),
                    static_cast<uint32_t>(frame->rsi),
                    static_cast<uint32_t>(frame->rdx),
                    static_cast<uint32_t>(frame->rcx),
                    static_cast<uint32_t>(frame->r8));
            else
                ATL2S::Graphics::fill_rect(pid,
                    static_cast<uint32_t>(frame->rdi),
                    static_cast<uint32_t>(frame->rsi),
                    static_cast<uint32_t>(frame->rdx),
                    static_cast<uint32_t>(frame->rcx),
                    static_cast<uint32_t>(frame->r8));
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

            const uint64_t pid = ATL2S::Process::current_pid();
            if (!pid)
                console_draw_text(text, static_cast<uint32_t>(frame->rsi),
                    static_cast<uint32_t>(frame->rdx),
                    static_cast<uint32_t>(frame->r8));
            else
                ATL2S::Graphics::draw_text(pid, text,
                    static_cast<uint32_t>(frame->rsi),
                    static_cast<uint32_t>(frame->rdx),
                    static_cast<uint32_t>(frame->r8));
            frame->rax = 0;
            return;
        }

        // 11: Poll PS/2 mouse. Bit 0 indicates an event;
        // buttons occupy bits 8..15, signed dx bits 16..31,
        // signed dy bits 32..47.
        case 11:
        {
            const uint64_t pid = ATL2S::Process::current_pid();
            if (pid && !desktop_input_pid)
            {
                desktop_input_pid = pid;
                focused_input_pid = pid;
            }

            if (pid && pid != desktop_input_pid)
            {
                frame->rax = take_mouse(pid);
                return;
            }

            int32_t dx = 0;
            int32_t dy = 0;
            uint8_t buttons = 0;
            if (!mouse_poll(&dx, &dy, &buttons))
            {
                frame->rax = 0;
                return;
            }

            const int16_t move_x = static_cast<int16_t>(dx);
            const int16_t move_y = static_cast<int16_t>(dy);
            pointer_x += move_x;
            pointer_y += move_y;
            if (pointer_x < 0) pointer_x = 0;
            if (pointer_y < 0) pointer_y = 0;
            if (pointer_x >= static_cast<int32_t>(console_get_width())) pointer_x = static_cast<int32_t>(console_get_width()) - 1;
            if (pointer_y >= static_cast<int32_t>(console_get_height())) pointer_y = static_cast<int32_t>(console_get_height()) - 1;
            const uint64_t event = 1ULL |
                (static_cast<uint64_t>(buttons) << 8) |
                (static_cast<uint64_t>(static_cast<uint16_t>(dx)) << 16) |
                (static_cast<uint64_t>(static_cast<uint16_t>(dy)) << 32);

            const uint64_t hit_pid = ATL2S::Graphics::pointer_event(
                static_cast<uint32_t>(pointer_x), static_cast<uint32_t>(pointer_y),
                buttons, previous_mouse_buttons, move_x, move_y);
            if (hit_pid) focused_input_pid = hit_pid;
            previous_mouse_buttons = buttons;
            if (focused_input_pid && focused_input_pid != pid)
                route_mouse(focused_input_pid, event);

            frame->rax = event;
            return;
        }

        // 12: Poll keyboard without blocking.
        case 12:
        {
            const uint64_t pid = ATL2S::Process::current_pid();
            uint8_t key = 0;
            if (pid && pid != desktop_input_pid)
                key = take_key(pid);
            else
            {
                key = static_cast<uint8_t>(keyboard_pollchar());
                if (key && focused_input_pid && focused_input_pid != pid)
                {
                    route_key(focused_input_pid, key);
                    key = 0; // Do not leak focused-app keystrokes to the desktop.
                }
            }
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
            frame->rax = ATL2S::Process::current_pid()
                ? ATL2S::Graphics::width(ATL2S::Process::current_pid())
                : console_get_width();
            return;

        case 14:
            frame->rax = ATL2S::Process::current_pid()
                ? ATL2S::Graphics::height(ATL2S::Process::current_pid())
                : console_get_height();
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
            const uint64_t pid = ATL2S::Process::current_pid();
            if (pid) ATL2S::Graphics::present(pid);
            else console_present();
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
                    if (ATL2S::Process::current_pid())
                        ATL2S::Graphics::fill_rect(ATL2S::Process::current_pid(),
                            command.x, command.y, command.width, command.height,
                            command.color);
                    else
                        console_fill_rect(command.x, command.y,
                            command.width, command.height, command.color);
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

                    if (ATL2S::Process::current_pid())
                        ATL2S::Graphics::draw_text(ATL2S::Process::current_pid(),
                            label, command.x, command.y, command.color);
                    else
                        console_draw_text(label, command.x, command.y, command.color);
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
            // Keep the compositor's hit-test pointer synchronized with the
            // desktop's visible pointer. Without this, the cursor could be
            // drawn at the center of the screen while window hit-testing
            // still used the kernel pointer's initial (0, 0) position.
            pointer_x = static_cast<int32_t>(frame->rdi);
            pointer_y = static_cast<int32_t>(frame->rsi);
            if (pointer_x < 0) pointer_x = 0;
            if (pointer_y < 0) pointer_y = 0;
            const int32_t max_x = static_cast<int32_t>(console_get_width());
            const int32_t max_y = static_cast<int32_t>(console_get_height());
            if (max_x > 0 && pointer_x >= max_x) pointer_x = max_x - 1;
            if (max_y > 0 && pointer_y >= max_y) pointer_y = max_y - 1;

            console_set_mouse_cursor(
                static_cast<uint32_t>(pointer_x),
                static_cast<uint32_t>(pointer_y),
                static_cast<uint32_t>(frame->rdx),
                frame->rcx != 0
            );
            frame->rax = 0;
            return;
        }

        // 23: Register the current process as a GUI terminal.
        case 23:
        {
            ATL2S::Process::register_terminal();
            frame->rax = ATL2S::Process::current_pid();
            return;
        }

        // 24: Read bytes written by CLI child processes.
        // RDI=output buffer, RSI=capacity. Returns available byte count.
        case 24:
        {
            if (!frame->rsi || !valid_user_range(frame->rdi, frame->rsi))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }
            frame->rax = ATL2S::Process::read_terminal_output(
                ATL2S::Process::current_pid(),
                reinterpret_cast<char*>(frame->rdi),
                frame->rsi
            );
            return;
        }

        // 25: Queue keyboard input for the terminal's foreground CLI process.
        // RDI=input bytes, RSI=length.
        case 25:
        {
            if (!frame->rsi || !valid_user_range(frame->rdi, frame->rsi))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }
            frame->rax = ATL2S::Process::write_terminal_input(
                ATL2S::Process::current_pid(),
                reinterpret_cast<const char*>(frame->rdi),
                frame->rsi
            );
            return;
        }

        // 26: Number of active CLI processes attached to this terminal.
        case 26:
        {
            frame->rax = ATL2S::Process::terminal_child_count();
            return;
        }

                // 31: Explicitly register this process as the desktop compositor.
        case 31:
        {
            const uint64_t pid = ATL2S::Process::current_pid();
            if (!ATL2S::Graphics::register_desktop(pid))
            {
                frame->rax = static_cast<uint64_t>(-1);
                return;
            }
            desktop_input_pid = pid;
            focused_input_pid = pid;
            // A-Shell initializes its pointer at the display center. Start
            // kernel hit-testing at the same coordinates so title-bar buttons
            // and window dragging work before the first mouse movement.
            pointer_x = static_cast<int32_t>(console_get_width() / 2);
            pointer_y = static_cast<int32_t>(console_get_height() / 2);
            previous_mouse_buttons = 0;
            frame->rax = 0;
            return;
        }

        case 32:
        {
            if (!valid_user_range(frame->rsi, sizeof(ATL2S::Graphics::WindowConfig)))
            {
                frame->rax = static_cast<uint64_t>(-14);
                return;
            }
            const auto* user = reinterpret_cast<const ATL2S::Graphics::WindowConfig*>(frame->rsi);
            ATL2S::Graphics::WindowConfig config{};
            config.x = user->x; config.y = user->y;
            config.width = user->width; config.height = user->height;
            config.frame_x = user->frame_x; config.frame_y = user->frame_y;
            config.frame_width = user->frame_width;
            config.frame_height = user->frame_height;
            config.z = user->z; config.visible = user->visible;
            bool terminated = false;
            for (unsigned i = 0; i < sizeof(config.title); ++i)
            {
                if (!valid_user_range(frame->rsi + offsetof(ATL2S::Graphics::WindowConfig, title) + i, 1))
                    break;
                config.title[i] = user->title[i];
                if (!config.title[i]) { terminated = true; break; }
            }
            if (!terminated)
            {
                frame->rax = static_cast<uint64_t>(-22);
                return;
            }
            frame->rax = ATL2S::Graphics::configure_window(
                ATL2S::Process::current_pid(), frame->rdi, config) ? 0
                : static_cast<uint64_t>(-1);
            return;
        }

        case 35:
        {
            const uint64_t caller = ATL2S::Process::current_pid();
            const uint64_t target = frame->rdi;
            if (!caller || caller != desktop_input_pid || !target)
            {
                frame->rax = static_cast<uint64_t>(-1);
                return;
            }

            ATL2S::Process::ProcessInfo items[16]{};
            const uint64_t count = ATL2S::Process::snapshot(items, 16);
            bool found = target == desktop_input_pid;
            for (uint64_t i = 0; i < count; ++i)
                if (items[i].pid == target) found = true;

            if (!found)
            {
                frame->rax = static_cast<uint64_t>(-3);
                return;
            }

            focused_input_pid = target;
            frame->rax = 0;
            return;
        }

        case 33:
            frame->rax = ATL2S::Graphics::set_layer(
                ATL2S::Process::current_pid(),
                static_cast<uint32_t>(frame->rdi)) ? 0
                : static_cast<uint64_t>(-22);
            return;

        // 30: Clear a graphics layer to transparent pixels.
    }
}
