
#include "include/atl2s/boot_info.hpp"

extern "C" void initialize_storage();
extern "C" void kernel_main(A2BootInfo* boot);

extern "C"
__attribute__((used, noreturn))
void _start(A2BootInfo* boot)
{
    /*
     * Interrupts are disabled by the assembly handoff.
     * Validate the boot protocol before touching subsystems.
     */
    if (boot == nullptr ||
        boot->signature != A2BT_SIGNATURE ||
        boot->version != A2BP_VERSION ||
        boot->platform != A2_PLATFORM_HYPER ||
        boot->boot_mode != A2_BOOT_UEFI)
    {
        for (;;)
        {
            __asm__ __volatile__("cli; hlt");
        }
    }

    initialize_storage();

    kernel_main(boot);

    for (;;)
    {
        __asm__ __volatile__("cli; hlt");
    }
}
