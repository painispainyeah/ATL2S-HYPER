
.section .text

.global isr128
.type isr128, @function

.extern arch_syscall_handler
.extern ring3_saved_kernel_rsp
.extern process_exit_from_syscall
.extern process_next_cr3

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
    movw %ax, %fs
    movw %ax, %gs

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
    movw %ax, %fs
    movw %ax, %gs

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
     * Process exit is a scheduler transition, not a return to the C++
     * function that happened to launch the process. The scheduler chooses
     * another process (or the saved kernel idle context) and returns its
     * interrupt frame.
     */

    movq %rsp, %rdi
    andq $-16, %rsp
    call process_exit_from_syscall

    testq %rax, %rax
    jz 1f

    movq %rax, %r12
    movq process_next_cr3(%rip), %rdx
    movq %rdx, %cr3
    movq %r12, %rsp

    movw $0x1B, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs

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

    addq $16, %rsp
    iretq

1:
    /* Compatibility for the original synchronous Ring 3 test runner. */
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movq ring3_saved_kernel_rsp(%rip), %rsp
    ret

.size isr128, .-isr128

.section .note.GNU-stack,"",@progbits
