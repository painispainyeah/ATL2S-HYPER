
.section .text

.global isr128
.type isr128, @function

.extern arch_syscall_handler
.extern ring3_saved_kernel_rsp

.set SYSCALL_EXIT_MAGIC, 0xA2E0000000000001

isr128:
    cld

    /* Save all general-purpose registers. */

    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rbp
    pushq %rsi
    pushq %rdi

    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    /* Preserve the original frame pointer. */

    movq %rsp, %r12
    movq %rsp, %rdi

    /* Enter kernel data segments. */

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es

    andq $-16, %rsp
    call arch_syscall_handler

    /* Restore the original syscall frame pointer. */

    movq %r12, %rsp

    /*
     * Check for the special exit marker.
     * Saved RAX is at offset 112 in SyscallFrame.
     */

    movabsq $SYSCALL_EXIT_MAGIC, %rax
    cmpq %rax, 112(%rsp)
    je syscall_exit

    /* Normal syscall: return to Ring 3. */

    movw $0x1B, %ax
    movw %ax, %ds
    movw %ax, %es

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8

    popq %rdi
    popq %rsi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax

    iretq

syscall_exit:

    /*
     * We are already executing in Ring 0.
     * Do not attempt an artificial IRETQ transition.
     */

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs

    /* Restore the kernel stack from before entering Ring 3. */

    movq ring3_saved_kernel_rsp(%rip), %rsp

    /* Return to the original C++ caller. */

    ret

.size isr128, .-isr128

.section .note.GNU-stack,"",@progbits
