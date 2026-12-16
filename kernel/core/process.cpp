#include <stdint.h>
#include <stddef.h>

#include "atl2s/process.hpp"
#include "atl2s/physical_memory.hpp"
#include "atl2s/arch.hpp"
#include "console.hpp"
#include "atl2s/graphics_surface.hpp"

extern "C" void arch_forget_process_input(uint64_t pid);

extern "C" [[noreturn]] void arch_exception_handler(
    uint64_t, uint64_t, uint64_t, uint64_t, uint64_t
);

namespace ATL2S::Arch
{
    uint64_t kernel_stack_top();
    void set_kernel_stack(uint64_t stack_top);
}

namespace ATL2S::Process
{
    enum class State : uint8_t
    {
        FREE,
        RUNNABLE,
        RUNNING,
        ZOMBIE
    };

    struct InterruptFrame
    {
        uint64_t r15, r14, r13, r12;
        uint64_t r11, r10, r9, r8;
        uint64_t rdi, rsi, rbp, rdx;
        uint64_t rcx, rbx, rax;
        uint64_t vector, error;
        uint64_t rip, cs, rflags, rsp, ss;
    };

    struct Process
    {
        uint64_t pid;
        State state;
        uint64_t* saved_frame;
        Arch::AddressSpace address_space;
        char name[24];

        // Terminal ownership is inherited by CLI child processes.
        uint64_t terminal_owner;
        bool terminal_session;
        uint32_t output_read;
        uint32_t output_write;
        uint32_t output_count;
        uint32_t input_read;
        uint32_t input_write;
        uint32_t input_count;
        char terminal_output[8192];
        char terminal_input[1024];
    };

    static constexpr unsigned MAX_PROCESSES = 16;
    static constexpr uint64_t MAX_ELF_SIZE = 16ULL * 1024 * 1024;

    static Process processes[MAX_PROCESSES];
    static Process* current = nullptr;
    static uint64_t next_pid = 1;
    static uint64_t kernel_cr3 = 0;
    static uint64_t* idle_saved_frame = nullptr;
    static bool initialized = false;
    static bool started = false;

    extern "C" { uint64_t process_next_cr3 = 0; }

    static inline uint8_t inb(uint16_t port)
    {
        uint8_t value;
        __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
        return value;
    }

    static inline void outb(uint16_t port, uint8_t value)
    {
        __asm__ __volatile__("outb %0, %1" : : "a"(value), "Nd"(port));
    }

    static inline void io_wait()
    {
        outb(0x80, 0);
    }

    static uint64_t read_cr3()
    {
        uint64_t value;
        __asm__ __volatile__("mov %%cr3, %0" : "=r"(value));
        return value;
    }

    static void remap_pic()
    {
        const uint8_t master_mask = inb(0x21);
        const uint8_t slave_mask = inb(0xA1);

        outb(0x20, 0x11); io_wait();
        outb(0xA0, 0x11); io_wait();
        outb(0x21, 0x20); io_wait();
        outb(0xA1, 0x28); io_wait();
        outb(0x21, 0x04); io_wait();
        outb(0xA1, 0x02); io_wait();
        outb(0x21, 0x01); io_wait();
        outb(0xA1, 0x01); io_wait();

        (void)master_mask;
        (void)slave_mask;
        // HYPER polls keyboard and mouse in software at present. Only the
        // PIT IRQ is enabled until device IRQ handlers are installed.
        outb(0x21, 0xFE);
        outb(0xA1, 0xFF);
    }

    static void initialize_pit(uint32_t frequency)
    {
        if (frequency < 19)
            frequency = 19;
        if (frequency > 1000)
            frequency = 1000;

        const uint32_t divisor = 1193182u / frequency;
        outb(0x43, 0x36);
        outb(0x40, static_cast<uint8_t>(divisor & 0xFF));
        outb(0x40, static_cast<uint8_t>((divisor >> 8) & 0xFF));
    }

    static void send_timer_eoi()
    {
        outb(0x20, 0x20);
    }

    static void copy_name(char* destination, const char* source)
    {
        unsigned i = 0;
        while (source && source[i] && i + 1 < 24)
        {
            destination[i] = source[i];
            ++i;
        }
        destination[i] = 0;
    }

    static Process* find_free_slot()
    {
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
            if (processes[i].state == State::FREE)
                return &processes[i];
        return nullptr;
    }

    static Process* next_runnable(Process* after)
    {
        unsigned start = 0;
        if (after)
        {
            const ptrdiff_t index = after - processes;
            if (index >= 0 && index < MAX_PROCESSES)
                start = (static_cast<unsigned>(index) + 1) % MAX_PROCESSES;
        }

        for (unsigned offset = 0; offset < MAX_PROCESSES; ++offset)
        {
            Process& candidate = processes[(start + offset) % MAX_PROCESSES];
            if (candidate.state == State::RUNNABLE)
                return &candidate;
        }
        return nullptr;
    }

    static void reap_zombies()
    {
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
        {
            Process& process = processes[i];
            if (process.state != State::ZOMBIE || &process == current)
                continue;

            Arch::address_space_destroy(&process.address_space);
            ATL2S::Graphics::destroy(process.pid);
            arch_forget_process_input(process.pid);
            process.pid = 0;
            process.saved_frame = nullptr;
            process.name[0] = 0;
            process.terminal_owner = 0;
            process.terminal_session = false;
            process.output_read = process.output_write = 0;
            process.output_count = 0;
            process.input_read = process.input_write = 0;
            process.input_count = 0;
            process.state = State::FREE;
        }
    }

    static uint64_t* prepare_idle_frame()
    {
        // The kernel's original boot stack is the idle context. Its first
        // timer interrupt records the real frame; no synthetic return frame
        // is needed or fabricated here.
        return idle_saved_frame;
    }

    static void activate_process(Process* process)
    {
        current = process;
        if (process)
        {
            process->state = State::RUNNING;
            process_next_cr3 =
                Arch::address_space_cr3(&process->address_space);
            Arch::set_kernel_stack(Arch::PROCESS_KERNEL_STACK_TOP);
        }
        else
        {
            process_next_cr3 = kernel_cr3;
            Arch::set_kernel_stack(Arch::kernel_stack_top());
        }
    }

    bool initialize_scheduler()
    {
        if (initialized)
            return true;

        kernel_cr3 = read_cr3();
        process_next_cr3 = kernel_cr3;

        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
        {
            processes[i].pid = 0;
            processes[i].state = State::FREE;
            processes[i].saved_frame = nullptr;
            processes[i].name[0] = 0;
            processes[i].terminal_owner = 0;
            processes[i].terminal_session = false;
            processes[i].output_read = processes[i].output_write = 0;
            processes[i].output_count = 0;
            processes[i].input_read = processes[i].input_write = 0;
            processes[i].input_count = 0;
        }

        remap_pic();
        initialize_pit(100);
        initialized = true;
        return true;
    }

    void start_scheduler()
    {
        if (!initialized || started)
            return;
        started = true;
        __asm__ __volatile__("sti" ::: "memory");
    }

    Arch::AddressSpace* current_address_space()
    {
        return current ? &current->address_space : nullptr;
    }

    uint64_t current_pid()
    {
        return current ? current->pid : 0;
    }

    uint64_t current_terminal_owner()
    {
        return current ? current->terminal_owner : 0;
    }

    static Process* find_process(uint64_t pid)
    {
        if (!pid) return nullptr;
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
        {
            Process& process = processes[i];
            if (process.pid == pid &&
                process.state != State::FREE &&
                process.state != State::ZOMBIE)
                return &process;
        }
        return nullptr;
    }

    void register_terminal()
    {
        if (!current) return;
        current->terminal_session = true;
        current->terminal_owner = current->pid;
        current->output_read = current->output_write = 0;
        current->output_count = 0;
        current->input_read = current->input_write = 0;
        current->input_count = 0;
    }

    bool write_terminal_output(const char* data, uint64_t length)
    {
        if (!current || !current->terminal_owner || !data)
            return false;

        Process* owner = find_process(current->terminal_owner);
        if (!owner || !owner->terminal_session)
            return false;

        for (uint64_t i = 0; i < length; ++i)
        {
            if (owner->output_count == sizeof(owner->terminal_output))
            {
                owner->output_read =
                    (owner->output_read + 1) % sizeof(owner->terminal_output);
                --owner->output_count;
            }
            owner->terminal_output[owner->output_write] = data[i];
            owner->output_write =
                (owner->output_write + 1) % sizeof(owner->terminal_output);
            ++owner->output_count;
        }
        return true;
    }

    uint64_t read_terminal_output(
        uint64_t owner_pid, char* output, uint64_t capacity)
    {
        if (!current || current->pid != owner_pid ||
            !current->terminal_session || !output || !capacity)
            return 0;

        uint64_t count = 0;
        while (count < capacity && current->output_count)
        {
            output[count++] = current->terminal_output[current->output_read];
            current->output_read =
                (current->output_read + 1) % sizeof(current->terminal_output);
            --current->output_count;
        }
        return count;
    }

    uint64_t write_terminal_input(
        uint64_t owner_pid, const char* input, uint64_t length)
    {
        if (!current || current->pid != owner_pid ||
            !current->terminal_session || !input)
            return 0;

        uint64_t count = 0;
        for (uint64_t i = 0; i < length; ++i)
        {
            if (current->input_count == sizeof(current->terminal_input))
                break;
            current->terminal_input[current->input_write] = input[i];
            current->input_write =
                (current->input_write + 1) % sizeof(current->terminal_input);
            ++current->input_count;
            ++count;
        }
        return count;
    }

    bool read_terminal_input(char* value)
    {
        if (!current || !current->terminal_owner || !value)
            return false;

        Process* owner = find_process(current->terminal_owner);
        if (!owner || !owner->input_count)
            return false;

        *value = owner->terminal_input[owner->input_read];
        owner->input_read =
            (owner->input_read + 1) % sizeof(owner->terminal_input);
        --owner->input_count;
        return true;
    }

    uint64_t terminal_child_count()
    {
        if (!current)
            return 0;

        uint64_t count = 0;
        if (current->terminal_session)
        {
            for (unsigned i = 0; i < MAX_PROCESSES; ++i)
            {
                const Process& process = processes[i];
                if (process.state != State::FREE &&
                    process.state != State::ZOMBIE &&
                    process.pid != current->pid &&
                    process.terminal_owner == current->pid)
                    ++count;
            }
            return count;
        }

        // Desktop shells use this query to stop consuming keyboard input
        // while any GUI terminal owns the foreground input stream.
        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
        {
            const Process& process = processes[i];
            if (process.state != State::FREE &&
                process.state != State::ZOMBIE &&
                process.terminal_session)
                ++count;
        }
        return count;
    }

    uint64_t snapshot(ProcessInfo* output, uint64_t capacity)
    {
        if (!output || !capacity)
            return 0;

        uint64_t count = 0;
        for (unsigned i = 0; i < MAX_PROCESSES && count < capacity; ++i)
        {
            const Process& process = processes[i];
            if (process.state == State::FREE || process.state == State::ZOMBIE)
                continue;

            ProcessInfo& item = output[count++];
            item.pid = process.pid;
            item.state = process.state == State::RUNNING ? 2u : 1u;
            copy_name(item.name, process.name);
            item.reserved = 0;
        }
        return count;
    }

    int64_t terminate(uint64_t pid)
    {
        if (!pid)
            return -22;

        for (unsigned i = 0; i < MAX_PROCESSES; ++i)
        {
            Process& process = processes[i];
            if (process.state == State::FREE || process.state == State::ZOMBIE ||
                process.pid != pid)
                continue;

            if (&process == current)
                return 1; // The syscall layer converts this into self-exit.
            process.state = State::ZOMBIE;
            return 0;
        }
        return -3;
    }

    static int64_t create_process(
        const uint8_t* image,
        uint64_t image_size,
        const char* name
    )
    {
        if (!initialized || !image || !image_size ||
            image_size > MAX_ELF_SIZE)
            return -22;

        Process* process = find_free_slot();
        if (!process)
            return -11;

        process->state = State::ZOMBIE;
        process->pid = next_pid++;
        process->saved_frame = nullptr;
        process->name[0] = 0;
        process->terminal_session = false;
        process->terminal_owner = current
            ? (current->terminal_session ? current->pid : current->terminal_owner)
            : 0;
        process->output_read = process->output_write = 0;
        process->output_count = 0;
        process->input_read = process->input_write = 0;
        process->input_count = 0;

        if (!Arch::address_space_create(&process->address_space))
        {
            process->state = State::FREE;
            process->pid = 0;
            return -12;
        }

        if (!Arch::address_space_load_elf(
                &process->address_space, image, image_size))
        {
            Arch::address_space_destroy(&process->address_space);
            process->state = State::FREE;
            process->pid = 0;
            return -8;
        }

        const uint64_t frame_physical =
            process->address_space.kernel_stack_frames[
                Arch::PROCESS_KERNEL_STACK_PAGE_COUNT - 1
            ] + 4096 - sizeof(InterruptFrame);

        auto* initial = reinterpret_cast<InterruptFrame*>(frame_physical);
        uint64_t* words = reinterpret_cast<uint64_t*>(initial);
        for (unsigned i = 0; i < sizeof(InterruptFrame) / sizeof(uint64_t); ++i)
            words[i] = 0;

        initial->vector = 32;
        initial->error = 0;
        initial->rip = process->address_space.entry;
        initial->cs = 0x23;
        initial->rflags = 0x202;
        initial->rsp = Arch::USER_STACK_TOP;
        initial->ss = 0x1B;

        process->saved_frame = reinterpret_cast<uint64_t*>(
            Arch::PROCESS_KERNEL_STACK_TOP - sizeof(InterruptFrame)
        );
        copy_name(process->name, name ? name : "application");
        process->state = State::RUNNABLE;

        return static_cast<int64_t>(process->pid);
    }

    int64_t spawn_kernel_elf(
        const uint8_t* image,
        uint64_t image_size,
        const char* name
    )
    {
        return create_process(image, image_size, name);
    }

    int64_t spawn_user_elf(const uint8_t* image, uint64_t image_size)
    {
        if (!current || !image ||
            !Arch::address_space_user_range(
                &current->address_space,
                reinterpret_cast<uint64_t>(image),
                image_size))
            return -14;

        return create_process(image, image_size, "application");
    }
}

extern "C"
uint64_t* process_timer_interrupt(uint64_t* raw_frame)
{
    using namespace ATL2S::Process;
    auto* frame = reinterpret_cast<InterruptFrame*>(raw_frame);

    send_timer_eoi();

    if (!frame)
        return raw_frame;

    // A timer interrupt from Ring 0 is the idle/kernel context. Preserve it
    // so the scheduler can return to it after the final process exits.
    if ((frame->cs & 3ULL) == 0 && !current)
        idle_saved_frame = raw_frame;
    else if ((frame->cs & 3ULL) == 3 && current)
    {
        current->saved_frame = raw_frame;
        if (current->state == State::RUNNING)
            current->state = State::RUNNABLE;
    }

    reap_zombies();

    Process* next = next_runnable(current);
    if (next)
    {
        activate_process(next);
        return next->saved_frame;
    }

    if (current && current->state == State::RUNNABLE)
    {
        activate_process(current);
        return current->saved_frame;
    }

    activate_process(nullptr);
    uint64_t* idle = prepare_idle_frame();
    return idle ? idle : raw_frame;
}

extern "C"
uint64_t* process_exit_from_syscall()
{
    using namespace ATL2S::Process;

    // A null current process means the legacy synchronous Ring 3 runner
    // owns this transition; its assembly trampoline restores the old stack.
    if (!current)
        return nullptr;

    current->state = State::ZOMBIE;
    current = nullptr;

    // The exiting process is still executing on its kernel stack. Reap it
    // only after the scheduler has switched to a different stack.
    Process* next = next_runnable(nullptr);
    if (next)
    {
        activate_process(next);
        return next->saved_frame;
    }

    activate_process(nullptr);
    uint64_t* idle = prepare_idle_frame();
    return idle;
}

extern "C"
uint64_t* process_exception_interrupt(uint64_t* raw_frame)
{
    using namespace ATL2S::Process;
    auto* frame = reinterpret_cast<InterruptFrame*>(raw_frame);

    if (!frame || (frame->cs & 3ULL) != 3ULL || !current)
    {
        if (frame)
            arch_exception_handler(
                frame->vector, frame->error, frame->rip,
                frame->cs, frame->rflags
            );
        for (;;)
            __asm__ __volatile__("cli; hlt");
    }

    console_write("[PROCESS] User application faulted; terminating it.\n");
    current->state = State::ZOMBIE;
    current = nullptr;

    Process* next = next_runnable(nullptr);
    if (next)
    {
        activate_process(next);
        return next->saved_frame;
    }

    activate_process(nullptr);
    uint64_t* idle = prepare_idle_frame();
    if (idle)
        return idle;

    for (;;)
        __asm__ __volatile__("cli; hlt");
}
