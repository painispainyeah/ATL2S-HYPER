.section .text
.global x86_64_load_gdt
.type x86_64_load_gdt, @function

x86_64_load_gdt:

    lgdt (%rdi)

    /*
     * Reload CS using a far return.
     */

    pushq $0x08

    leaq 1f(%rip), %rax
    pushq %rax

    lretq

1:

    movw $0x10, %ax

    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs

    ret

.size x86_64_load_gdt, .-x86_64_load_gdt

.section .note.GNU-stack,"",@progbits