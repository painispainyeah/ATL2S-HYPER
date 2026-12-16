
#include <stdint.h>
#include <stddef.h>

#include "atl2s/arch.hpp"
#include "../../core/console.hpp"

namespace ATL2S::Arch {

struct __attribute__((packed)) IDTEntry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
};

struct __attribute__((packed)) IDTPointer {
    uint16_t limit;
    uint64_t base;
};

static IDTEntry idt[256] __attribute__((aligned(16)));
static IDTPointer idtr;

extern "C" {
void isr0();  void isr1();  void isr2();  void isr3();
void isr4();  void isr5();  void isr6();  void isr7();
void isr8();  void isr9();  void isr10(); void isr11();
void isr12(); void isr13(); void isr14(); void isr15();
void isr16(); void isr17(); void isr18(); void isr19();
void isr20(); void isr21(); void isr22(); void isr23();
void isr24(); void isr25(); void isr26(); void isr27();
void isr28(); void isr29(); void isr30(); void isr31();

void isr_default();
void isr128();
void isr_timer();
}

using ISR = void (*)();

static ISR exception_handlers[32] = {
    isr0, isr1, isr2, isr3,
    isr4, isr5, isr6, isr7,
    isr8, isr9, isr10, isr11,
    isr12, isr13, isr14, isr15,
    isr16, isr17, isr18, isr19,
    isr20, isr21, isr22, isr23,
    isr24, isr25, isr26, isr27,
    isr28, isr29, isr30, isr31
};

static void set_gate(uint8_t vector, ISR handler, uint8_t attributes = 0x8E) {
    uint64_t address = reinterpret_cast<uint64_t>(handler);
    IDTEntry& entry = idt[vector];

    entry.offset_low = address & 0xFFFF;
    entry.selector = 0x08;
    entry.ist = 0;
    entry.attributes = attributes;
    entry.offset_middle = (address >> 16) & 0xFFFF;
    entry.offset_high = (address >> 32) & 0xFFFFFFFF;
    entry.reserved = 0;
}

static void load_idt() {
    for (unsigned i = 0; i < 256; ++i)
        set_gate(i, isr_default);

    for (unsigned i = 0; i < 32; ++i)
        set_gate(i, exception_handlers[i]);

    // IRQ0 is remapped to vector 32 by the process scheduler.
    set_gate(32, isr_timer);

    // Present, DPL 3, 64-bit interrupt gate.
    set_gate(0x80, isr128, 0xEE);

    idtr.limit = sizeof(idt) - 1;
    idtr.base = reinterpret_cast<uint64_t>(idt);

    __asm__ __volatile__(
        "lidt %0"
        :
        : "m"(idtr)
        : "memory"
    );
}

static void print_hex64(uint64_t value) {
    static const char hex[] = "0123456789ABCDEF";
    char buffer[17];

    for (int i = 15; i >= 0; --i) {
        buffer[i] = hex[value & 0xF];
        value >>= 4;
    }

    buffer[16] = '\0';
    console_write(buffer);
}

extern "C"
[[noreturn]]
void arch_exception_handler(
    uint64_t vector,
    uint64_t error_code,
    uint64_t rip,
    uint64_t cs,
    uint64_t rflags
) {
    console_write("\n\nATL2S HYPER CPU EXCEPTION\n");

    console_write("Vector:     ");
    print_hex64(vector);

    console_write("\nError code: ");
    print_hex64(error_code);

    console_write("\nFault RIP:  ");
    print_hex64(rip);

    console_write("\nCS:         ");
    print_hex64(cs);

    console_write("\nRFLAGS:     ");
    print_hex64(rflags);

    if (vector == 13) {
        console_write("\n\nGENERAL PROTECTION FAULT\n");

        if (error_code == 0) {
            console_write("Error code indicates no selector index.\n");
        } else {
            console_write("Selector index: ");
            print_hex64((error_code >> 3) & 0x1FFF);

            console_write("\nTable indicator: ");
            print_hex64((error_code >> 1) & 1);

            console_write("\nExternal event: ");
            print_hex64(error_code & 1);
        }
    }

    console_write("\nSystem halted.\n");
    halt();
}

void initialize_idt() {
    load_idt();
}

}
