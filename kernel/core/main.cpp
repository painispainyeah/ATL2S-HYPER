
#include <stdint.h>

#include "../include/atl2s/boot_info.hpp"
#include "../include/atl2s/arch.hpp"

#include "console.hpp"
#include "../include/atl2s/physical_memory.hpp"
#include "../include/atl2s/process.hpp"
#include "../../drivers/mouse.hpp"

#include "../../system/shell/shell.hpp"

namespace ATL2S::Arch
{
    bool initialize_userspace(const A2BootInfo* boot);
}

static void hyper_halt()
{
    console_write("System halted.\n");

    for (;;)
    {
        __asm__ __volatile__("cli; hlt");
    }
}

static void hyper_reboot()
{
    console_write(
        "HYPER: Hardware reboot is not implemented yet.\n"
        "System halted.\n"
    );

    hyper_halt();
}

extern "C"
void kernel_main(A2BootInfo* boot)
{
    console_init(boot);
    if (!mouse_init())
        console_write("[INPUT] PS/2 mouse unavailable; keyboard remains active.");

    console_write("ATL2S HYPER kernel 0.2.0-dev\n");
    console_write("A2BP boot handoff received.\n\n");

    console_write("[ARCH] Initializing GDT...\n");

    ATL2S::Arch::initialize();

    console_write("[ARCH] GDT initialized.\n");
    console_write("[ARCH] TSS initialized.\n");
    console_write("[ARCH] IDT initialized.\n");
    console_write("[ARCH] Syscall gate installed at 0x80.\n\n");

    console_write("[MEMORY] Initializing physical page allocator...\\n");
    if (ATL2S::Memory::initialize(boot))
    {
        console_write("[MEMORY] Free pages: ");
        // Keep early boot logging simple; the allocator is available to
        // address-space and process creation code from this point onward.
        console_write("ready.\\n");
    }
    else
    {
        console_write("[MEMORY] Physical page allocator unavailable.\\n");
    }

    console_write("[RING3] Initializing userspace...\n");

    if (!ATL2S::Arch::initialize_userspace(boot))
    {
        console_write("[RING3] Userspace initialization failed.\n");
        console_write("[RING3] Program execution will be unavailable.\n\n");
    }

    if (ATL2S::Process::initialize_scheduler())
    {
        console_write("[SCHED] PIT round-robin scheduler initialized.\\n");
        ATL2S::Process::start_scheduler();
    }
    else
    {
        console_write("[SCHED] Scheduler initialization failed.\\n");
    }

    console_write("\n[ARCH] Starting HYPER shell.\n\n");

    shell_run(
        "HYPER",
        "ATL2S HYPER: HYPERCUBE / power-of-four modern x86-64 edition.",
        "ATL2S HYPER 0.2.0-dev | A2BP 1",
        hyper_halt,
        hyper_reboot
    );
}
