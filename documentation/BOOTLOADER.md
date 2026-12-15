# HYPER UEFI bootloader notes

This document describes the current `bootloader/bootx64.cpp` and `bootloader/handoff.S` implementation.

## Firmware and files

HYPER starts as a UEFI application. The build produces `build/BOOTX64.EFI`. The loader opens the filesystem associated with its loaded-image device and looks for:

```text
\\HYPER.KRN
```

The kernel is expected to be a little-endian ELF64 executable for `EM_X86_64`. The loader's current limits include a 16 MiB maximum kernel file size and at most 64 loadable program headers.

## ELF loading

The loader reads the file into a temporary buffer, checks the ELF identification and machine/type fields, and processes loadable program headers. Each loadable segment is allocated as UEFI pages, copied to its load address, and zero-filled through its memory size where required. A kernel stack is allocated separately.

This is a deliberately small kernel loader. It is not a general ELF dynamic loader. Kernel linker assumptions must match the loader's segment placement and the kernel's entry point.

## A2BP handoff

The loader constructs the packed 72-byte `A2BootInfo` structure defined by A2BP 1.0.

HYPER identifies itself with:

| Field | Value |
|---|---:|
| Signature | `0x54423241` (`A2BT`) |
| Version | 1 |
| Platform | 2 (HYPER) |
| Boot mode | 2 (UEFI) |

The structure carries the UEFI memory-map address and size, descriptor metadata, and framebuffer information obtained from GOP. The shared field layout is documented in [A2BP](A2BP-BOOT-PROTOCOL.md).

## ExitBootServices and transfer

The loader obtains the final UEFI memory map and exits boot services before entering the kernel. Once boot services have been exited, the kernel must not call UEFI boot-service functions.

The assembly handoff establishes the kernel entry environment and transfers control to the ELF entry point. The kernel receives the A2BP pointer in `RDI`. The kernel entry validates the protocol identifiers before initializing storage or entering the main kernel routine.

## Build dependencies

The top-level Makefile expects GNU-EFI headers/libraries and the x86-64 GNU toolchain. The UEFI image is linked using the GNU-EFI linker script and converted to the EFI application format with `objcopy`.

Use the root README's package list and build commands. Paths to GNU-EFI and OVMF vary by distribution; the Makefile and run script currently use explicit system paths.

## Troubleshooting checkpoints

- If the firmware cannot start the application, check that the EFI System Partition contains the correctly named EFI executable at the firmware's expected path.
- If the loader cannot open the kernel, check that `HYPER.KRN` is at the expected location on the same filesystem.
- If ELF loading fails, verify ELF64, little-endian encoding, x86-64 machine type, program-header bounds, and the loader's file/header limits.
- If the kernel halts immediately, check the A2BP values and the loader/kernel agreement on the handoff register.
- If display output is missing, verify GOP availability and the framebuffer fields passed in A2BP.

These checkpoints narrow down failures; they are not a substitute for inspecting the loader's reported failure stage and EFI status.
