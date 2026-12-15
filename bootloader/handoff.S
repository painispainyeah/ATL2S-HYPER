
.section .text
.global hyper_handoff
.type hyper_handoff, @function

/*
 * System V x86-64 arguments:
 *
 * RDI = kernel entry address
 * RSI = A2BootInfo pointer
 * RDX = kernel stack top
 *
 * The kernel is entered with:
 * RDI = A2BootInfo pointer
 * RSP % 16 = 8
 *
 * This function never returns.
 */

hyper_handoff:
    cli
    cld

    /* Preserve kernel entry address. */
    movq %rdi, %rax

    /* Install the dedicated kernel stack. */
    movq %rdx, %rsp
    andq $-16, %rsp

    /*
     * Simulate the stack layout of a normal
     * System V function entry.
     */
    subq $8, %rsp
    movq $0, (%rsp)

    /* Clear the frame pointer. */
    xorq %rbp, %rbp

    /* Pass A2BootInfo in RDI. */
    movq %rsi, %rdi

    /* Jump, not call. The kernel owns execution now. */
    jmp *%rax

.size hyper_handoff, .-hyper_handoff

.section .note.GNU-stack,"",@progbits
