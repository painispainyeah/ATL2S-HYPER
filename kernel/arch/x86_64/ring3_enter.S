.section .text

.global x86_64_enter_user
.global x86_64_ring3_return

.extern ring3_saved_kernel_rsp

.type x86_64_enter_user, @function

/*
 * Arguments:
 *   RDI = user entry address
 *   RSI = user stack pointer
 *
 * This function returns normally after the user process
 * invokes the exit syscall.
 */

x86_64_enter_user:

    movq %rsp, ring3_saved_kernel_rsp(%rip)

    /*
     * Load user data selectors.
     */

    movw $0x1B, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs

    /*
     * Construct the Ring 3 IRETQ frame:
     *
     * SS
     * RSP
     * RFLAGS
     * CS
     * RIP
     */

    pushq $0x1B
    pushq %rsi
    pushq $0x02
    pushq $0x23
    pushq %rdi

    iretq


/*
 * Ring 3 exit syscall changes the IRETQ target to this
 * Ring 0 trampoline.
 */

x86_64_ring3_return:

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs

    /*
     * Restore the kernel stack that was active before
     * entering Ring 3, then return to the C++ caller.
     */

    movq ring3_saved_kernel_rsp(%rip), %rsp
    ret

.size x86_64_enter_user, .-x86_64_enter_user

.section .note.GNU-stack,"",@progbits
