
.section .text

.extern process_exception_interrupt
.extern process_next_cr3

/*
 * PIT IRQ0 scheduler entry. The normalized frame matches SyscallFrame's
 * register-save order, followed by vector/error and the hardware IRET frame.
 */
.global isr_timer
.type isr_timer, @function
.extern process_timer_interrupt
.extern process_next_cr3

isr_timer:
    cli
    cld
    pushq $0
    pushq $32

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

    movq %rsp, %r12
    movq %rsp, %rdi
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    andq $-16, %rsp
    call process_timer_interrupt

    /* The scheduler returns the next saved frame in RAX. */
    movq %rax, %r12
    movq process_next_cr3(%rip), %rdx
    testq %rdx, %rdx
    jz 1f
    movq %rdx, %cr3
1:
    testq %r12, %r12
    jz 2f
    movq %r12, %rsp
2:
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

/* Exceptions without CPU-pushed error codes. */

.global isr0
isr0:
    pushq $0
    pushq $0
    jmp isr_common

.global isr1
isr1:
    pushq $0
    pushq $1
    jmp isr_common

.global isr2
isr2:
    pushq $0
    pushq $2
    jmp isr_common

.global isr3
isr3:
    pushq $0
    pushq $3
    jmp isr_common

.global isr4
isr4:
    pushq $0
    pushq $4
    jmp isr_common

.global isr5
isr5:
    pushq $0
    pushq $5
    jmp isr_common

.global isr6
isr6:
    pushq $0
    pushq $6
    jmp isr_common

.global isr7
isr7:
    pushq $0
    pushq $7
    jmp isr_common

/* Exceptions with CPU-pushed error codes. */

.global isr8
isr8:
    pushq $8
    jmp isr_common

.global isr9
isr9:
    pushq $0
    pushq $9
    jmp isr_common

.global isr10
isr10:
    pushq $10
    jmp isr_common

.global isr11
isr11:
    pushq $11
    jmp isr_common

.global isr12
isr12:
    pushq $12
    jmp isr_common

.global isr13
isr13:
    pushq $13
    jmp isr_common

.global isr14
isr14:
    pushq $14
    jmp isr_common

.global isr15
isr15:
    pushq $0
    pushq $15
    jmp isr_common

.global isr16
isr16:
    pushq $0
    pushq $16
    jmp isr_common

.global isr17
isr17:
    pushq $17
    jmp isr_common

.global isr18
isr18:
    pushq $0
    pushq $18
    jmp isr_common

.global isr19
isr19:
    pushq $0
    pushq $19
    jmp isr_common

.global isr20
isr20:
    pushq $0
    pushq $20
    jmp isr_common

.global isr21
isr21:
    pushq $21
    jmp isr_common

.global isr22
isr22:
    pushq $0
    pushq $22
    jmp isr_common

.global isr23
isr23:
    pushq $0
    pushq $23
    jmp isr_common

.global isr24
isr24:
    pushq $0
    pushq $24
    jmp isr_common

.global isr25
isr25:
    pushq $0
    pushq $25
    jmp isr_common

.global isr26
isr26:
    pushq $0
    pushq $26
    jmp isr_common

.global isr27
isr27:
    pushq $0
    pushq $27
    jmp isr_common

.global isr28
isr28:
    pushq $0
    pushq $28
    jmp isr_common

.global isr29
isr29:
    pushq $29
    jmp isr_common

.global isr30
isr30:
    pushq $30
    jmp isr_common

.global isr31
isr31:
    pushq $0
    pushq $31
    jmp isr_common

/* Unknown interrupt/exception. */

.global isr_default
isr_default:
    pushq $0
    pushq $255
    jmp isr_common

/*
 * Normalized stack:
 *
 *  0  vector
 *  8  error code
 * 16  RIP
 * 24  CS
 * 32  RFLAGS
 * 40  old RSP (only on privilege transition)
 * 48  old SS  (only on privilege transition)
 */

.type isr_common, @function

isr_common:
    cli
    cld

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

    movq %rsp, %r12
    movq %rsp, %rdi
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    andq $-16, %rsp
    call process_exception_interrupt

    testq %rax, %rax
    jz 3f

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

3:
    cli
4:
    hlt
    jmp 4b

.section .note.GNU-stack,"",@progbits
