# HYPER Architecture and Boot Sequence

## System overview

HYPER is a freestanding x86-64 operating system launched as a UEFI application. The UEFI loader prepares the kernel environment and passes platform information through A2BP. The kernel then establishes its own CPU structures, initializes the console and devices, and starts the shell.

## Boot path

1. UEFI firmware loads `BOOTX64.EFI` from the EFI System Partition.
2. The HYPER bootloader locates and loads `HYPER.KRN`.
3. The loader gathers the UEFI memory map and Graphics Output Protocol framebuffer information.
4. The loader prepares the A2BP boot-information structure.
5. The loader exits UEFI boot services and transfers control to the kernel entry point.
6. The kernel establishes its x86-64 execution environment and initializes core subsystems.
7. The shell starts after the required console, input, and storage initialization paths.

The exact handoff fields are specified in [A2BP](../documentation/A2BP-BOOT-PROTOCOL.md).

## Boot contract

A2BP version 1 uses a packed 72-byte `A2BootInfo` structure. Relevant HYPER fields include:

- Platform identifier: 2.
- Boot mode: 2 (UEFI).
- UEFI memory-map physical address, size, descriptor size, and descriptor version.
- Framebuffer physical address, width, height, pitch, and pixel format.

The boot protocol is shared with SQUARE, but the values supplied by each loader differ. HYPER supplies UEFI memory-map and GOP information; SQUARE currently supplies VGA text-memory information and no memory map.

## Kernel architecture

The kernel is freestanding C++ with x86-64 assembly support. The current architecture code includes:

- Global Descriptor Table (GDT).
- Task State Segment (TSS).
- Interrupt Descriptor Table (IDT).
- Interrupt and exception handling.
- Ring 3 transition and syscall infrastructure.
- Framebuffer console.
- PS/2 keyboard input.
- ATA PIO storage path.

The syscall gate currently uses interrupt vector `0x80`.

## Memory and privilege model

HYPER has an initial user-mode execution path. It establishes a user address space and transfers control to supported static ELF64 programs packaged as A2EX files.

This is not yet a complete process model. Do not assume mature process scheduling, dynamic linking, shared libraries, a general-purpose heap API, or a stable application ABI unless the source explicitly implements them in the revision being used.

## Important limits

- UEFI and QEMU/OVMF are the primary documented boot environment.
- Physical hardware compatibility is limited and should not be inferred from QEMU success.
- The A2BP contract and kernel initialization sequence remain development interfaces.
- A successful boot does not establish that storage writes, application execution, or recovery behavior are fully reliable.
