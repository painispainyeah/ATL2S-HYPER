# HYPER process model

HYPER now has a single-core, preemptive Ring 3 process model.

## Runtime model

- The PIT runs at 100 Hz and raises IRQ0 on IDT vector 32.
- The scheduler uses round-robin selection across up to 16 process slots.
- Each process owns a separate PML4, PDPT, page-directory set, sparse ELF image mappings, 256 KiB user stack, and 16 KiB kernel stack.
- A guard page sits below each process kernel stack.
- The TSS RSP0 is updated on every process switch.
- Ring 3 CPU exceptions terminate the faulting process. Kernel exceptions retain the existing kernel-panic path.
- Process exit uses the scheduler rather than returning to the kernel function that originally launched the executable.

The physical page allocator uses UEFI conventional-memory descriptors and currently manages frames below 4 GiB. It reserves the low 128 MiB for the kernel/boot allocations and reserves the virtual-address overlay ranges used by process image, user-stack, and kernel-stack mappings.

## Address layout

| Region | Virtual range | Access |
|---|---:|---|
| ELF image | 0x40000000 to 0x41000000 | User, sparse mappings |
| User stack | 0x41000000 to 0x41040000 | User, private |
| Kernel-stack guard | 0x50000000 to 0x50001000 | Unmapped |
| Process kernel stack | 0x50001000 to 0x50005000 | Supervisor, private |

Kernel code/data and the current low 4 GiB identity map remain supervisor-only in each process page table. Physical frames used for private process memory are allocated outside the virtual overlay ranges.

## Launch and management

The kernel shell launches A2EX applications as independent processes. The A-Shell terminal can use the same command path, so it no longer rejects launching another A2EX application.

Shell commands:

- ./PROGRAM.a2ex launches a file by path.
- APPNAME resolves /src/APPNAME/APPNAME.a2ex.
- ps lists active process IDs and states.
- kill PID requests termination of another process.
- A process can exit itself through syscall 0.

## Process syscalls

| Number | Purpose | Arguments |
|---:|---|---|
| 19 | Spawn an ELF process from the caller's memory | RDI=image, RSI=image_size |
| 20 | Copy process information to user memory | RDI=ProcessInfo[], RSI=capacity |
| 21 | Terminate a process | RDI=PID |
| 22 | Update the kernel mouse-pointer overlay | RDI=x, RSI=y, RDX=scale, RCX=visible |

ProcessInfo is a 40-byte record: 64-bit PID, 32-bit state (1 runnable, 2 running), 24-byte name, and a 32-bit reserved field.

## Shared subsystems and current limits

The A2FS implementation still has global buffers and mount state. On this single-core kernel, A2FS operations are serialized: syscall gates disable interrupts, and the kernel shell disables interrupts while executing a command. This prevents timer preemption inside filesystem transactions.

Graphical syscalls still draw into the shared framebuffer/backbuffer. There is not yet a per-process surface compositor or independent desktop window surface for each process. Processes execute concurrently, but graphical apps currently share the display.

The batched drawing syscall (18) reduces per-primitive Ring 3 transitions. The cursor-overlay syscall (22) updates the pointer independently; cursor movement restores the old pointer rectangle from the backbuffer and redraws only the pointer instead of repainting the entire desktop.

The kernel and A-Shell CI workflows compile make kernel and the HYPER A-Shell ELF respectively. Runtime boot/scheduler testing is still required on the target machine or in a configured emulator.
