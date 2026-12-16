
#include <stdint.h>
#include <stddef.h>

#include "atl2s/arch.hpp"

namespace ATL2S::Arch {

struct __attribute__((packed)) TSS {
    uint32_t reserved0;

    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;

    uint64_t reserved1;

    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;

    uint64_t reserved2;

    uint16_t reserved3;
    uint16_t iomap_base;
};

struct __attribute__((packed)) GDTPointer {
    uint16_t limit;
    uint64_t base;
};

static_assert(sizeof(TSS) == 104, "Invalid TSS size");

static uint64_t gdt[7] __attribute__((aligned(16)));
static TSS tss __attribute__((aligned(16)));

static uint8_t ring0_stack[16384]
    __attribute__((aligned(16)));

static GDTPointer gdtr;

static bool initialized = false;

extern "C" void x86_64_load_gdt(const GDTPointer*);

void initialize_idt();

static uint64_t make_tss_descriptor(
    uint64_t base,
    uint32_t limit
) {
    uint64_t low = 0;

    low |= (uint64_t)(limit & 0xFFFF);
    low |= (base & 0xFFFFFF) << 16;
    low |= 0x89ULL << 40;
    low |= (uint64_t)((limit >> 16) & 0xF) << 48;
    low |= ((base >> 24) & 0xFF) << 56;

    return low;
}

static void initialize_gdt() {

    for (unsigned i = 0; i < 7; ++i)
        gdt[i] = 0;

    // Null descriptor.
    gdt[0] = 0;

    // Ring 0 code: selector 0x08.
    gdt[1] = 0x00AF9A000000FFFFULL;

    // Ring 0 data: selector 0x10.
    gdt[2] = 0x00CF92000000FFFFULL;

    // Ring 3 data: selector 0x18.
    gdt[3] = 0x00CFF2000000FFFFULL;

    // Ring 3 code: selector 0x20.
    gdt[4] = 0x00AFFA000000FFFFULL;

    // Dedicated Ring 0 stack.
    tss.rsp0 = reinterpret_cast<uint64_t>(
        ring0_stack + sizeof(ring0_stack)
    );

    tss.iomap_base = sizeof(TSS);

    const uint64_t tss_base =
        reinterpret_cast<uint64_t>(&tss);

    const uint32_t tss_limit = sizeof(TSS) - 1;

    // TSS descriptor occupies GDT entries 5 and 6.
    gdt[5] = make_tss_descriptor(tss_base, tss_limit);
    gdt[6] = tss_base >> 32;

    gdtr.limit = sizeof(gdt) - 1;
    gdtr.base = reinterpret_cast<uint64_t>(gdt);

    x86_64_load_gdt(&gdtr);

    const uint16_t tss_selector = 0x28;

    __asm__ __volatile__(
        "ltr %0"
        :
        : "r"(tss_selector)
        : "memory"
    );
}

void initialize() {

    __asm__ __volatile__("cli");

    initialize_gdt();
    initialize_idt();

    initialized = true;
}

bool is_initialized() {
    return initialized;
}

uint64_t kernel_stack_top()
{
    return reinterpret_cast<uint64_t>(
        ring0_stack + sizeof(ring0_stack)
    );
}

void set_kernel_stack(uint64_t stack_top)
{
    // TSS.RSP0 is consumed by the CPU on every Ring 3 -> Ring 0 transition.
    // All process address spaces map this virtual stack window privately.
    tss.rsp0 = stack_top;
}

[[noreturn]]
void halt() {

    for (;;) {
        __asm__ __volatile__("cli; hlt");
    }
}

}
