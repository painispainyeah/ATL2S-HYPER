.section .rodata.user_test,"a",@progbits

.global user_test_start
.global user_test_end

user_test_start:

    /*
     * syscall 1: write
     *
     * RDI = pointer to message
     * RSI = message length
     */

    movq $1, %rax
    movabsq $0x40000100, %rdi
    movq $19, %rsi
    int $0x80

    /*
     * syscall 0: exit
     */

    movq $0, %rax
    int $0x80

1:
    jmp 1b

    /*
     * The message is embedded at virtual address
     * 0x40000100, inside the mapped user code page.
     */

    .org 0x100

user_test_message:
    .ascii "Hello from Ring 3!\n"

user_test_end:

.section .note.GNU-stack,"",@progbits
