# HYPER architecture overview

ATL2S HYPER is the x86-64 UEFI edition of ATL2S. It is a freestanding operating system, not a hosted application or Linux distribution.

This page describes the current source organization and boot-to-shell path. It is an implementation guide, not a promise that internal interfaces are stable.

## Platform contract

| Property | Current HYPER target |
|---|---|
| CPU | x86-64 |
| Firmware | UEFI |
| Boot application | `BOOTX64.EFI` |
| Kernel image | `HYPER.KRN` |
| Kernel format | Little-endian ELF64, x86-64 |
| Display handoff | UEFI Graphics Output Protocol framebuffer |
| Memory handoff | UEFI memory map through A2BP |
| Userspace | Initial Ring 3 execution path |

HYPER and SQUARE share ATL2S formats and design conventions, but not their bootloaders or architecture-specific kernel code.

## Boot-to-kernel path

1. UEFI starts `BOOTX64.EFI`.
2. The loader obtains the loaded-image and simple-filesystem protocols.
3. It opens `\\HYPER.KRN` from the EFI System Partition and reads the kernel image.
4. The loader validates and loads the supported ELF64 kernel segments.
5. It obtains the framebuffer and memory-map information needed for handoff.
6. It exits UEFI boot services and transfers control through the assembly handoff routine.
7. The kernel entry receives an `A2BootInfo*` in `RDI`.
8. `kernel/entry.cpp` validates the A2BP signature, version, platform, and boot-mode identifiers, initializes storage, and calls `kernel_main`.

The exact loader implementation is in `bootloader/bootx64.cpp`; the register/stack transition is in `bootloader/handoff.S`.

## Kernel layers

| Source area | Responsibility |
|---|---|
| `kernel/entry.cpp` | Validate the boot handoff and enter kernel initialization |
| `kernel/core/` | Main kernel flow and console |
| `kernel/arch/x86_64/` | GDT, IDT, interrupt stubs, Ring 3, and syscall support |
| `kernel/drivers/storage/` | Block-device abstraction, ATA PIO, storage initialization, and A2FS driver |
| `drivers/` | Keyboard input |
| `system/shell/` | Interactive command interpreter and program-launch path |
| `formats/A2FS/` | On-disk format definitions and implementation |

The Makefile is the authoritative list of translation units included in the current kernel image. A source file existing in the tree does not automatically mean it is linked into the build.

## CPU privilege and userspace

HYPER contains GDT/TSS and IDT setup, Ring 3 transition code, and an `int 0x80` syscall path. The current userspace environment is deliberately small.

A2EX packages a supported static ELF64 payload. It does not provide dynamic linking, a hosted C++ runtime, or a complete process model. See the [A2EX format notes](A2EX-1.0.md) and [Shared Tools HYPER SDK guide](https://github.com/painispainyeah/ATL2S-Shared-Tools/blob/main/documentation/HYPER-SDK.md).

## Storage path

The storage code is layered around a block-device interface and ATA PIO support. The A2FS kernel driver consumes that block-device interface. The shell exposes A2FS status and mount operations, plus filesystem commands when a usable volume is mounted.

A2FS is an evolving on-disk format. Its current design and unresolved areas are described in [A2FS 1.0](A2FS-1.0.md). Do not assume every feature described in the draft is fully implemented by the current driver.

## Build configuration

The top-level Makefile builds:

- `build/BOOTX64.EFI`: UEFI boot application.
- `build/HYPER.KRN`: freestanding x86-64 kernel.
- A2FS host-side tools through the `formats/A2FS` sub-build.

The kernel uses a freestanding configuration, disables exceptions and RTTI, disables the red zone and SIMD code generation, and links without a hosted runtime. Keep those assumptions in mind when adding kernel code.

See the root [README](../README.md) for the current build prerequisites and QEMU/OVMF workflow.

## Known boundaries

- HYPER is experimental and not production-ready.
- Hardware support is limited; QEMU/OVMF is the documented development target.
- ATA PIO is not broad storage-controller support.
- The userspace ABI and A2EX loader restrictions may change.
- A driver, interface, or command being present does not imply complete compatibility or robust error recovery.
